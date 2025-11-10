# Smart-Vision-Based-Coffee-Serving


Smart Vision-Based Beverage Server

This project is an automated, AI-powered beverage server that serves a drink to a new guest once and recognizes them to prevent serving them again. It's built using a two-part ESP32 system that communicates over Wi-Fi.

System Architecture

The system uses a client-server model:

The "Brain" (ESP32-CAM Server): This AI-Thinker module runs esp-who face recognition (on ESP32 Core v1.0.4). It hosts two independent servers:

Port 81 (/stream): A 320x240 MJPEG video stream.

Port 80 (/status): A simple JSON endpoint (e.g., {"face_status":"unknown"}) that reports the current recognition result.

The "Controller" (ESP32 Client): A standard ESP32 dev module without PSRAM drives an ILI9341 TFT and a 5V relay.

Critical Constraint: The lack of PSRAM means the client only has a 35KB internal RAM buffer for the video stream.

Server-Side Solution: The "Brain" features Dynamic Quality. It tries to compress frames at Q=12, but if the resulting JPEG is over 35KB, it re-compresses at a safe Q=20, ensuring the client never crashes from a buffer overflow.

Core Operational Logic

The Controller displays the video stream and polls the /status endpoint every 1.5 seconds. To prevent false triggers, it uses a "confidence counter"—a status like "unknown face" must be received 3 consecutive times before any action is taken.

Scenario 1: New Guest
When "unknown face" is confirmed, the Client shows "New Guest Detected," activates the relay for 4 seconds, and starts a non-blocking timer. The Server simultaneously begins auto-enrolling this new face.

Scenario 2: Known Guest
When the same person returns, the Client confirms the "known face" status, shows "Guest Already Served," and keeps the relay (and pump) off.

Robust Frame Parsing: The Client's readFrame() function parses the Content-Length: header, not JPEG markers. This makes it resilient to the packet loss and tearing issues common with the ESP32 Core v1.0.4 video stream.

Relay Control: The 3.3V ESP32 controls the 5V relay using a robust pinMode(RELAY_PIN, INPUT) (OFF) and pinMode(RELAY_PIN, OUTPUT); digitalWrite(LOW); (ON) logic.
