import cv2
url = "http://192.168.31.234:81/stream"
cap = cv2.VideoCapture(url)
if not cap.isOpened():
    print("FAILED TO CONNECT")
else:
    print("CONNECTED!")
    for i in range(10):
        ret, frame = cap.read()
        print("Frame", i, ":", "OK" if ret else "Fail")
