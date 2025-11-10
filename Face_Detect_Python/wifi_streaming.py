"""
mjpeg_socket_stream_to_tft.py
- Raw-socket MJPEG parser for ESP32-CAM
- Preview with OpenCV, convert to 320x240 RGB565, send to TFT ESP32 over serial

Config these at top of file.
"""

import socket
import cv2
import numpy as np
import serial
import struct
import time
import sys

# ===================== CONFIG =====================
CAM_HOST = "192.168.31.234"      # camera IP
CAM_PORT = 81                    # camera port (81 in your case)
CAM_PATH = "/stream"             # stream path
STREAM_TIMEOUT = 10              # socket timeout seconds to detect failure
SERIAL_PORT = "COM5"             # serial port to TFT-ESP32
SERIAL_BAUD = 115200             # serial baud (match your Arduino)
WIDTH, HEIGHT = 320, 240         # target size for TFT
SEND_TO_SERIAL = True
RECONNECT_DELAY = 2.0
# ===================================================

def debug(*args, **kwargs):
    print("[{}]".format(time.strftime("%H:%M:%S")), *args, **kwargs)
    sys.stdout.flush()

# ----------------- RGB888 -> RGB565 -----------------
def rgb888_to_rgb565_bytes(bgr_frame):
    # bgr_frame is OpenCV BGR format (H,W,3), dtype=uint8
    # Convert to RGB565 (high byte then low byte)
    # We'll compute on uint16 for correctness
    # Convert BGR -> RGB channels
    b = bgr_frame[:, :, 0].astype(np.uint16)
    g = bgr_frame[:, :, 1].astype(np.uint16)
    r = bgr_frame[:, :, 2].astype(np.uint16)
    # pack into 5-6-5
    rgb565 = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
    # convert to bytes big-endian (high byte, low byte)
    high = (rgb565 >> 8).astype(np.uint8)
    low  = (rgb565 & 0xFF).astype(np.uint8)
    interleaved = np.empty(rgb565.size * 2, dtype=np.uint8)
    interleaved[0::2] = high.ravel()
    interleaved[1::2] = low.ravel()
    return interleaved.tobytes()

# ----------------- Serial connect helper -----------------
def open_serial(port, baud):
    while True:
        try:
            ser = serial.Serial(port, baud, timeout=2)
            debug(f"Opened serial {port} @ {baud}")
            # small delay to allow device to init
            time.sleep(0.2)
            return ser
        except Exception as e:
            debug(f"Serial open failed: {e}. Retrying in 2s...")
            time.sleep(RECONNECT_DELAY)

# ----------------- Raw socket MJPEG stream reader -----------------
class MJPEGSocketReader:
    def __init__(self, host, port, path, timeout=STREAM_TIMEOUT):
        self.host = host
        self.port = port
        self.path = path
        self.timeout = timeout
        self.sock = None
        self.buf = b""

    def connect(self):
        debug(f"Connecting to camera http://{self.host}:{self.port}{self.path}")
        # Create TCP socket
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(self.timeout)
        s.connect((self.host, self.port))
        # send HTTP GET for MJPEG stream
        get = (f"GET {self.path} HTTP/1.1\r\n"
               f"Host: {self.host}:{self.port}\r\n"
               "User-Agent: mjpeg-socket-client\r\n"
               "Accept: */*\r\n"
               "Connection: keep-alive\r\n"
               "\r\n")
        s.sendall(get.encode('utf-8'))
        # read response headers
        headers = b""
        while True:
            chunk = s.recv(1)
            if not chunk:
                raise IOError("No response from camera")
            headers += chunk
            if b"\r\n\r\n" in headers:
                break
        # Optionally parse headers if you need content-type/boundary
        self.sock = s
        self.buf = b""
        debug("Socket connected and HTTP headers received.")

    def close(self):
        try:
            if self.sock:
                self.sock.close()
        finally:
            self.sock = None
            self.buf = b""

    def frames(self):
        """
        Generator that yields full JPEG bytes (b'\xff\xd8' ... b'\xff\xd9')
        """
        if not self.sock:
            self.connect()
        while True:
            try:
                chunk = self.sock.recv(4096)
                if not chunk:
                    raise IOError("Socket closed by remote")
                self.buf += chunk

                # Search for JPEG start and end markers
                while True:
                    start = self.buf.find(b'\xff\xd8')
                    end = self.buf.find(b'\xff\xd9')
                    if start != -1 and end != -1 and end > start:
                        jpg = self.buf[start:end+2]
                        self.buf = self.buf[end+2:]
                        yield jpg
                    else:
                        # not a full JPEG yet, break to recv more
                        break
            except socket.timeout:
                debug("Socket timeout — no data. Will attempt reconnect.")
                raise
            except Exception as e:
                debug(f"Socket error: {e}")
                raise

# ----------------- Main streaming loop -----------------
def main_loop():
    ser = None
    reader = None

    try:
        # Serial open (blocking retry)
        if SEND_TO_SERIAL:
            ser = open_serial(SERIAL_PORT, SERIAL_BAUD)
            # notify TFT waiting
            try:
                ser.write(b'STATUS_WAITING\n')
            except Exception as e:
                debug("Serial write STATUS_WAITING failed:", e)

        while True:
            # connect to camera (with retries)
            try:
                reader = MJPEGSocketReader(CAM_HOST, CAM_PORT, CAM_PATH, timeout=STREAM_TIMEOUT)
                reader.connect()
            except Exception as e:
                debug(f"Camera connect failed: {e}. Retrying in {RECONNECT_DELAY}s")
                if reader:
                    reader.close()
                time.sleep(RECONNECT_DELAY)
                continue

            debug("Camera connected — starting frame loop")
            # notify status started
            if ser:
                try:
                    ser.write(b'STATUS_STARTED\n')
                except Exception as e:
                    debug("Serial STATUS_STARTED write failed:", e)

            # set up preview window
            window_name = "ESP32-CAM Preview (press q to quit)"
            cv2.namedWindow(window_name, cv2.WINDOW_AUTOSIZE)

            frame_count = 0
            t0 = time.time()

            try:
                for jpg in reader.frames():
                    # decode JPEG bytes
                    arr = np.frombuffer(jpg, dtype=np.uint8)
                    img = cv2.imdecode(arr, cv2.IMREAD_COLOR)
                    if img is None:
                        debug("cv2.imdecode returned None — skipping")
                        continue

                    frame_count += 1
                    # show preview
                    cv2.imshow(window_name, img)
                    if cv2.waitKey(1) & 0xFF == ord('q'):
                        debug("User requested exit (q). Exiting main loop.")
                        raise KeyboardInterrupt()

                    # Prepare frame for TFT
                    resized = cv2.resize(img, (WIDTH, HEIGHT), interpolation=cv2.INTER_AREA)
                    rgb565 = rgb888_to_rgb565_bytes(resized)

                    # send serial framed packet
                    if ser and SEND_TO_SERIAL:
                        try:
                            header = b'START' + struct.pack('>HHI', WIDTH, HEIGHT, len(rgb565))
                            ser.write(header)
                            ser.write(rgb565)
                        except Exception as e:
                            debug("Serial write error:", e)
                            # try to reopen serial
                            try:
                                ser.close()
                            except:
                                pass
                            ser = open_serial(SERIAL_PORT, SERIAL_BAUD)
                            # after reconnection, re-send waiting/started as safe
                            try:
                                ser.write(b'STATUS_STARTED\n')
                            except:
                                pass

                    # lightweight fps print every 30 frames
                    if frame_count % 30 == 0:
                        elapsed = time.time() - t0
                        fps = frame_count / elapsed if elapsed > 0 else 0.0
                        debug(f"Frames: {frame_count}, FPS approx: {fps:.2f}")

            except KeyboardInterrupt:
                debug("KeyboardInterrupt caught, stopping.")
                break
            except Exception as e:
                debug(f"Streaming loop error: {e}. Will reconnect camera.")
                # Continue to reconnect
                try:
                    reader.close()
                except:
                    pass
                time.sleep(RECONNECT_DELAY)
                continue
            finally:
                cv2.destroyAllWindows()

    except KeyboardInterrupt:
        debug("Exiting by user request.")
    finally:
        debug("Cleaning up...")
        try:
            if reader:
                reader.close()
        except:
            pass
        try:
            if ser:
                ser.close()
        except:
            pass
        debug("Stopped.")

if __name__ == "__main__":
    main_loop()
