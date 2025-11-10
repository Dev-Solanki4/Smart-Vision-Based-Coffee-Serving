#include <WiFi.h>
#include <TJpg_Decoder.h>  // For decoding JPEGs
#include <TFT_eSPI.h>      // For the display
#include <HTTPClient.h>    // For making status requests (Port 80)
#include <ArduinoJson.h>   // For parsing the JSON status (Port 80)

// --- Pin Definitions ---
#define TFT_CS   15
#define TFT_DC   2
#define TFT_RST  4
#define RELAY_PIN 5  // Using D5 (GPIO 5) for the relay

// --- Global Objects ---
TFT_eSPI tft = TFT_eSPI();
WiFiClient client; // This client is for the VIDEO STREAM (Port 81)

// --- WiFi & Server Settings ---
const char* ssid = "solanki";
const char* password = "9825714771";
const char* streamHost = "192.168.31.234";
const int streamPort = 81;     // Video stream port
const char* streamPath = "/stream";

const char* statusHost = "192.168.31.234";
const int statusPort = 80;     // Status/control port
const char* statusPath = "/status";

// --- Buffers & Timers ---
#define JPEG_BUFFER_SIZE (35 * 1024) // Use 35KB internal RAM buffer
uint8_t *jpeg_buf = NULL;

HTTPClient http;          // This client is for the STATUS (Port 80)
StaticJsonDocument<256> jsonDoc; // Document to hold the JSON

// --- NEW "CONFIDENCE" LOGIC VARS ---
String currentFaceStatus = "No face";  // This is now our "LATCHED" or "CONFIRMED" state.
String lastPolledStatus = "No face";   // This is the last status we received from the server.
int statusConfidenceCounter = 0;       // How many times we've seen the same status in a row.
const int STATUS_CONFIDENCE_THRESHOLD = 2; // Must see status 2 times (2 * 1.0s = 2s) to act.
// ------------------------------------

unsigned long lastStatusCheck = 0; // Timer for checking status

// --- UI Timers ---
bool isMessageOnScreen = false;
uint32_t messageDisplayTime = 0;

// --- NEW Relay Timer ---
bool isRelayActive = false;       // Flag to track if relay is ON
uint32_t relayOffTime = 0;      // Time (in millis()) when the relay should turn OFF

// --- TJpg_Decoder Callback ---
bool tft_output(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap) {
  if (y >= tft.height() || x >= tft.width()) return false;
  tft.pushImage(x, y, w, h, bitmap);
  return true;
}

// --- Full-Screen Status Message ---
void showStatus(const char* msg, uint16_t color) {
  tft.fillScreen(color);
  tft.setTextColor(TFT_BLACK);
  tft.setTextSize(2);
  tft.setCursor(10, 110);
  tft.print(msg);
}

// --- WiFi Connection ---
void connectWiFi() {
  WiFi.begin(ssid, password);
  showStatus("Connecting WiFi...", TFT_YELLOW);
  while (WiFi.status() != WL_CONNECTED) delay(300);
  showStatus("WiFi Connected", TFT_GREEN);
  delay(1000);
}

// --- Video Stream Connection (Port 81) ---
bool connectStream() {
  showStatus("Connecting Stream...", TFT_CYAN);
  Serial.println("Connecting to stream...");

  if (!client.connect(streamHost, streamPort)) {
    showStatus("Stream Connect Fail", TFT_RED);
    Serial.println("Stream connection failed!");
    delay(2000);
    return false;
  }
  Serial.println("Stream connected.");
  
  client.print(String("GET ") + streamPath + " HTTP/1.1\r\n" +
               "Host: " + streamHost + "\r\n" +
               "Connection: keep-alive\r\n\r\n");
  Serial.println("GET request sent.");

  int wait_start = millis();
  while (!client.available() && millis() - wait_start < 3000) {
    delay(10);
  }

  if (!client.available()) {
    showStatus("No Stream Response", TFT_RED);
    Serial.println("No response from server!");
    client.stop();
    delay(1000);
    return false;
  }
  
  Serial.println("Response received. Stream OK.");
  tft.fillScreen(TFT_BLACK); // Clear screen for video
  client.setTimeout(2000); // 2-second timeout for future reads
  return true;
}

// --- Setup ---
void setup() {
  Serial.begin(115200);
  tft.begin();
  tft.setRotation(1);
  
  // FIXES SCRAMBLED COLORS
  tft.setSwapBytes(true);

  tft.fillScreen(TFT_BLACK);
  TJpgDec.setCallback(tft_output);

  // Set the pin as INPUT initially (Relay OFF / OPEN state)
  pinMode(RELAY_PIN, INPUT);
  Serial.println("Relay pin set to INPUT (Open/Off)");

  // Allocate from internal RAM
  jpeg_buf = (uint8_t *)malloc(JPEG_BUFFER_SIZE);
  if (!jpeg_buf) {
    showStatus("Internal RAM Alloc Fail!", TFT_RED);
    while (1) delay(1000); // Halt
  }
  Serial.println("Internal RAM buffer allocated");

  connectWiFi();
  connectStream();
}

// --- Frame Reader (for Video Stream) ---
bool readFrame() {
  String line;
  int contentLength = 0;
  int header_start_time = millis();
  
  while (client.connected() && millis() - header_start_time < 3000) {
    if (!client.available()) {
      delay(1);
      continue;
    }
    
    line = client.readStringUntil('\n');
    line.trim();

    if (line.startsWith("Content-Length:")) {
      contentLength = line.substring(line.indexOf(' ') + 1).toInt();
      break;
    }
  }

  if (contentLength == 0) {
    Serial.println("Failed to find Content-Length (timeout or error)");
    return false;
  }

  if (contentLength > JPEG_BUFFER_SIZE) {
    Serial.printf("Frame is too large! %d bytes (Buffer: %d)\n", contentLength, JPEG_BUFFER_SIZE);
    client.readBytes(jpeg_buf, JPEG_BUFFER_SIZE);
    int to_dump = contentLength - JPEG_BUFFER_SIZE;
    while(to_dump > 0) { client.read(); to_dump--; }
    return false;
  }

  int separator_start_time = millis();
  bool foundSeparator = false;

  while (client.connected() && millis() - separator_start_time < 1000) {
    if (!client.available()) {
        delay(1);
        continue;
    }
    line = client.readStringUntil('\n');
    line.trim();
    if (line.length() == 0) {
      foundSeparator = true;
      break;
    }
  }
  
  if (!foundSeparator) {
    Serial.println("Failed to find empty line separator");
    return false;
  }

  int read = client.readBytes(jpeg_buf, contentLength);

  if (read != contentLength) {
    Serial.printf("Read error: Expected %d, got %d\n", contentLength, read);
    return false;
  }

  TJpgDec.drawJpg(0, 0, jpeg_buf, contentLength);
  return true; // Success!
}

// --- Status Checker (Port 80) ---
void checkServerStatus() {
  String payload = "";
  
  String url = "http://" + String(statusHost) + ":" + String(statusPort) + String(statusPath);
  http.begin(url);

  int httpCode = http.GET();

  if (httpCode > 0) {
    if (httpCode == HTTP_CODE_OK) {
      payload = http.getString();
      
      // --- DEBUG: Print the raw JSON payload ---
      Serial.println("-------------------------");
      Serial.print("Raw JSON Payload: ");
      Serial.println(payload);
      // ----------------------------------------
      
      DeserializationError error = deserializeJson(jsonDoc, payload);
      if (error) {
        Serial.print(F("deserializeJson() failed: "));
        Serial.println(error.c_str());
        http.end(); // Make sure to end connection on error
        return;
      }

      const char* face_status_char = jsonDoc["face_status"];
      String newStatus = String(face_status_char);

      Serial.print("Polled Status: '" + newStatus + "'");

      // --- NEW CONFIDENCE LOGIC ---
      if (newStatus == "enroll complete") {
        // "Enroll complete" is a special, one-time message.
        // Let's show it immediately without a counter.
        if (currentFaceStatus != "enroll complete") {
          Serial.println("\nEnroll Complete status received! Showing message.");
          currentFaceStatus = "enroll complete"; // Latch this state
          lastPolledStatus = "enroll complete";
          statusConfidenceCounter = 0;
          
          pinMode(RELAY_PIN, INPUT); // Ensure relay is OFF
          isRelayActive = false;
          showStatus("Enroll Complete", TFT_BLUE);
          messageDisplayTime = millis();
          isMessageOnScreen = true;
        }
        http.end();
        return; // Exit function early
      }

      // If the polled status is the same as last time, increase confidence
      if (newStatus == lastPolledStatus) {
        statusConfidenceCounter++;
        Serial.printf(" | Confidence: %d/%d\n", statusConfidenceCounter, STATUS_CONFIDENCE_THRESHOLD);
      } else {
        // Status has changed! Reset the counter and update the lastPolledStatus.
        Serial.println("\nStatus changed. Resetting confidence counter.");
        statusConfidenceCounter = 1; // Reset to 1 (we've seen it once)
        lastPolledStatus = newStatus;
      }

      // --- NEW ACTION GATE ---
      // We only act if the confidence counter has reached our threshold.
      // This "debounces" the signal from the server.
      if (statusConfidenceCounter >= STATUS_CONFIDENCE_THRESHOLD) {
        
        // OK, we are CONFIDENT about this status.
        // Now, we only act if this *confirmed* status is different from our *latched* state.
        if (lastPolledStatus != currentFaceStatus) {
          Serial.println("CONFIRMED state is new! Latching and acting.");
          
          // LATCH the new confirmed state
          currentFaceStatus = lastPolledStatus; 

          // --- This is your ORIGINAL logic block, now protected by the confidence check ---
          if (currentFaceStatus == "known face") {
            Serial.println("Relay -> Stays OPEN (INPUT mode)");
            pinMode(RELAY_PIN, INPUT); // Known = OPEN (Relay OFF)
            isRelayActive = false;     // Ensure timer is off
            
            showStatus("Guest Already Served", TFT_GREEN);
            messageDisplayTime = millis(); // Set 1.5s timer for message
            isMessageOnScreen = true;      // Set flag

          } else if (currentFaceStatus == "unknown face detected" || currentFaceStatus == "enrolling") {
            // We only activate the relay if it's not ALREADY active.
            if (!isRelayActive) {
                Serial.println("Relay -> CLOSE (OUTPUT mode LOW) for 4s");
                pinMode(RELAY_PIN, OUTPUT);     // Set as output...
                digitalWrite(RELAY_PIN, LOW); // ...then pull LOW to turn ON
                
                isRelayActive = true;       // Set relay timer flag
                relayOffTime = millis() + 30000; // Set relay timer for 4 seconds
            }
            
            showStatus("New Guest Detected", TFT_WHITE);
            messageDisplayTime = millis(); // Set 1.5s timer for message
            isMessageOnScreen = true;      // Set flag
          
          } else {
            // This is for "No face" or any other default state
            if (!isRelayActive) {
              Serial.println("Relay -> OPEN (INPUT mode) (Default state)");
              pinMode(RELAY_PIN, INPUT); // Default state = OPEN (Relay OFF)
            }
          }
          // --- End of original logic block ---
        
        } else {
           // We are confident, but the state is the same as what we've already latched.
           // Example: Server has sent "No face" 10 times. We don't need to do anything.
           Serial.println("Confirmed, but no change in latched state. No action.");
        }
      }
      // If counter < threshold, we do nothing and wait for more polls.

    }
  } else {
    Serial.printf("[HTTP] GET... failed, error: %s\n", http.errorToString(httpCode).c_str());
  }

  http.end(); // IMPORTANT: Close the connection
}

// --- Main Loop ---
void loop() {

  // --- NEW: Independent 4-Second Relay Timer ---
  // This check runs constantly, no matter what the screen is doing.
  // If the relay is active and the 4-second timer has expired...
  if (isRelayActive && (millis() > relayOffTime)) {
    isRelayActive = false; // Flag that we've turned it off
    Serial.println("4s Timer Expired. Relay -> OPEN (INPUT mode)");
    pinMode(RELAY_PIN, INPUT); // Turn relay OFF
  }
  // ------------------------------------

  // The loop is now split into two modes:
  // 1. isMessageOnScreen = true  -> We are showing a status, just wait for the 1.5s message timer.
  // 2. isMessageOnScreen = false -> We are streaming video and checking for status.

  if (isMessageOnScreen) {
    // --- MESSAGE MODE ---
    // A message is on the screen. Check if it's time to clear it.
    if (millis() - messageDisplayTime > 1500) { // This is the 1.5s timer for the *message*
      isMessageOnScreen = false;       // Turn off the flag
      tft.fillScreen(TFT_BLACK); // Clear the screen for the video
    }
  } else {
    // --- VIDEO MODE ---
    // No message is on screen. Run the video and check for status.
    
    // --- Task 1: Handle Video Stream (FAST) ---
    if (!client.connected()) {
      showStatus("Reconnecting...", TFT_BLUE);
      client.stop();
      delay(1000);
      if (!connectStream()) {
        delay(2000);
        return;
      }
    }

    // Try to read and display one video frame
    if (!readFrame()) {
      Serial.println("Frame error, reconnecting to stream...");
      client.stop();
      delay(500);
      connectStream();
    }

    // --- Task 2: Check Status (SLOW) ---
    // Check the server status every 1.0 seconds (1000 ms)
    if (millis() - lastStatusCheck > 1000) {
      lastStatusCheck = millis(); // Reset the timer
      checkServerStatus(); // Run our new function
    }
  }
}

