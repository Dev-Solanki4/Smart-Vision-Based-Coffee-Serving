# 1. Importing Required Libraries
import cv2
import urllib.request
import numpy as np

# 2. Loading Pre-Trained Models (Haar Cascades) for Face and Eye Detection
f_cas = cv2.CascadeClassifier(cv2.data.haarcascades + 'haarcascade_frontalface_default.xml')
eye_cascade = cv2.CascadeClassifier(cv2.data.haarcascades + 'haarcascade_eye.xml')

# 3. Defining the ESP32-CAM URL
url = 'http://192.168.31.234/capture'  # Replace with your ESP32-CAM IP address

# 4. Creating a Display Window
cv2.namedWindow("Live Transmission", cv2.WINDOW_AUTOSIZE)

# 5. Main Loop to Continuously Capture and Process Frames
while True:
    img_resp = urllib.request.urlopen(url)
    imgnp = np.array(bytearray(img_resp.read()), dtype=np.uint8)
    img = cv2.imdecode(imgnp, -1)

    # 6. Converting the Image to Grayscale
    gray = cv2.cvtColor(img, cv2.COLOR_BGR2GRAY)

    # 7. Detecting Faces in the Image
    face = f_cas.detectMultiScale(gray, scaleFactor=1.1, minNeighbors=5)

    # 8. Drawing Rectangles Around Detected Faces and Eyes
    for (x, y, w, h) in face:
        cv2.rectangle(img, (x, y), (x + w, y + h), (0, 0, 255), 3)

        # 9. Detecting and Highlighting Eyes Within the Detected Face
        roi_gray = gray[y:y+h, x:x+w]
        roi_color = img[y:y+h, x:x+w]
        eyes = eye_cascade.detectMultiScale(roi_gray)

        for (ex, ey, ew, eh) in eyes:
            cv2.rectangle(roi_color, (ex, ey), (ex + ew, ey + eh), (0, 255, 0), 2)

    # 10. Displaying the Result
    cv2.imshow("Live Transmission", img)

    # 11. Exiting the Program
    key = cv2.waitKey(5)
    if key == ord('q'):
        break

# 12. Cleanup
cv2.destroyAllWindows()
