/*
  Enhanced Health Monitoring System with OLED Display
  Features: Step Counting, Seizure Detection, Fall Detection
  Uses MPU6050 accelerometer/gyroscope data with OLED feedback
  Based on MYOSA platform working sensor code
  Optimized with scientific thresholds but easier triggering for testing
*/

#include <Wire.h>
#include <oled.h>
#include <math.h>
#include "time.h"

#include <Arduino.h>
#include <atomic>
#include <WiFi.h>
#include <FirebaseESP32.h>
// Provide the token generation process info.
#include <addons/TokenHelper.h>
#include <addons/RTDBHelper.h>
// Provide the RTDB payload printing info and other helper functions.

// ------------- Firebase stuff -----------------

#if __has_include("device_config.h")
#include "device_config.h"
#else
#include "device_config.example.h"
#endif

// Define Firebase Data object
FirebaseData fbdo;

FirebaseAuth auth;
FirebaseConfig config;

unsigned long sendDataPrevMillis = 0;

constexpr unsigned long WIFI_RETRY_MS = 15000;
unsigned long lastWifiAttempt = 0;
bool firebaseStarted = false;

//-----------------------------------------------

// MPU6050 I2C address (MYOSA platform uses 0x69)
#define MPU6050_ADDRESS 0x69

// MPU6050 register addresses
#define MPU6050_PWR_MGMT_1   0x6B
#define MPU6050_ACCEL_XOUT_H 0x3B
#define MPU6050_GYRO_XOUT_H  0x43
#define MPU6050_WHO_AM_I     0x75

// Create OLED display object
oLed display(SCREEN_WIDTH, SCREEN_HEIGHT);

// Constants for health monitoring (Made easier to trigger for testing)
#define BUZZER_PIN 12

// STEP COUNTING PARAMETERS (Based on scientific research)
#define STEP_THRESHOLD 1.15        // Reduced from 1.25g for easier testing
#define STEP_MIN_PERIOD 250        // 250ms minimum between steps (instead of 300ms)
#define STEP_MAX_PERIOD 2000       // 2 seconds maximum between steps
#define STEP_VARIANCE_THRESHOLD 0.008  // Reduced variance threshold

// SEIZURE DETECTION PARAMETERS (Easier triggering)
#define SEIZURE_THRESHOLD 2.7   // Reduced from 2.0g for easier testing
#define SEIZURE_DURATION 700       // Reduced from 400ms to 300ms
#define SEIZURE_BURST_COUNT 15      // Number of consecutive bursts needed
#define SEIZURE_RESET_TIME 1000    // Reset if no activity for 1 second

// FALL DETECTION PARAMETERS (Easier triggering)
#define FALL_FREE_FALL_THRESHOLD 0.563   // Increased from 0.563g (easier to trigger)
#define FALL_IMPACT_THRESHOLD 1.5     // Reduced from 2.5g
#define FALL_ORIENTATION_THRESHOLD 35   // Reduced from 30 degrees
#define FALL_STILLNESS_TIME 200       // Reduced from 1000ms
#define FALL_STILLNESS_THRESHOLD 1.1   // Increased from 0.5g
#define FALL_STILLNESS_THRESHOLD_min 0.9 // min acc to start stillness

// Kalman Filter State Variables
float filteredAx = 0, filteredAy = 0, filteredAz = 0;
float filteredGx = 0, filteredGy = 0, filteredGz = 0;
float kalmanQ = 0.01;
float kalmanR = 0.5;
float P_ax = 1.0, P_ay = 1.0, P_az = 1.0;
float P_gx = 1.0, P_gy = 1.0, P_gz = 1.0;

//------------------- for buffer sending of data -----------------------------------------------

String sessionID;
struct SensorData {
  unsigned long timestamp;
  float value;
};

#define MAX_DATA_POINTS 300 
SensorData dataBuffer[MAX_DATA_POINTS];
int dataCount = 0;

int nextSample = 0;
uint32_t samplesWritten = 0;
portMUX_TYPE bufferLock = portMUX_INITIALIZER_UNLOCKED;
SensorData uploadBatch[MAX_DATA_POINTS];  // Owned by the cloud worker.
std::atomic<int> reportedSteps{0};
std::atomic<bool> locateRequested{false};

bool openCloudSession() {
  if (!Firebase.getInt(fbdo, "/initialSessionID")) return false;
  int id = fbdo.to<int>();
  if (!Firebase.setInt(fbdo, "/initialSessionID", id + 1)) return false;
  sessionID = "/DataCollection/Session_" + String(id);
  return true;
}

void bufferSensorData(float sensorValue) {
  const unsigned long timestamp = millis();
  portENTER_CRITICAL(&bufferLock);
  dataBuffer[nextSample] = {timestamp, sensorValue};
  samplesWritten++;
  nextSample = (nextSample + 1) % MAX_DATA_POINTS;
  if (dataCount < MAX_DATA_POINTS) dataCount++;
  portEXIT_CRITICAL(&bufferLock);
}

bool sendBufferedData() {
  portENTER_CRITICAL(&bufferLock);
  int batchSize = dataCount;
  uint32_t snapshotEnd = samplesWritten;
  for (int i = 0; i < batchSize; i++) {
    int index = (nextSample + MAX_DATA_POINTS - batchSize + i) % MAX_DATA_POINTS;
    uploadBatch[i] = dataBuffer[index];
  }
  portEXIT_CRITICAL(&bufferLock);
  if (!batchSize) return false;

  FirebaseJson json;
  for (int i = 0; i < batchSize; i++) {
    String key = String(uploadBatch[i].timestamp);
    json.set(key.c_str(), uploadBatch[i].value);
  }
  String path = sessionID + "/sensorData";
  if (Firebase.pushJSON(fbdo, path, json)) {
    // Keep everything sampled while Firebase was sending the snapshot.
    portENTER_CRITICAL(&bufferLock);
    uint32_t added = samplesWritten - snapshotEnd;
    dataCount = added < MAX_DATA_POINTS ? added : MAX_DATA_POINTS;
    portEXIT_CRITICAL(&bufferLock);
    return true;
  } else {
    Serial.println("Upload failed: " + fbdo.errorReason());
    return false;
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////

// Seizure detection variables
unsigned long seizure_start_time = 0;
bool seizure_detected = false;
int seizure_burst_count = 0;
unsigned long last_seizure_activity = 0;

// Fall detection variables
bool fall_free_fall_detected = false;
bool fall_impact_detected = false;
int fall_stillness_comfirmed = 0;
bool fall_orientation_changed = false;
unsigned long fall_detection_start = 0;
unsigned long fall_stillness_start = 0;
bool fall_detected = false;
float initial_orientation[3] = {0, 0, 0};

//step variable over
int stepCount = 0;
bool step_L_peak_achieved = false;
bool step_H_peak_achieved = false;
float threshold_step = 0.850;
std::atomic<bool> step_detect{true};

// System variables
enum SystemMode { MODE_MONITORING, MODE_STEP_COUNT, MODE_SEIZURE_ALERT, MODE_FALL_ALERT };
SystemMode currentMode = MODE_MONITORING;
unsigned long lastDisplayUpdate = 0;
unsigned long alertStartTime = 0;

// Function prototypes
bool testMPU6050Connection();
void writeMPU6050(uint8_t reg, uint8_t data);
int16_t readMPU6050(uint8_t reg);
float simpleKalmanFilter(float measurement, float estimate, float& P);
void calibrateInitialOrientation();
float calculateOrientationChange();
void processStepCounting();
void processSeizureDetection();
void processFallDetection();
void triggerSeizureAlert();
void triggerFallAlert();
void resetSeizureDetection();
void resetFallDetection();
void updateDisplay();
void showStartupScreen();
void showErrorScreen(const char* error);
void buzzAlert(int numBuzz, int duration);
void logHealthData();
void readSensorData();

void cloudWorker(void* parameter);

void setup() {
    Serial.begin(115200);
    Serial.println("Enhanced Health Monitoring System - MYOSA Platform");
    Serial.println("Features: Step Count | Seizure Detection | Fall Detection");
    Serial.println("=====================================================");
    
    // Initialize I2C communication
    Wire.begin();
    Wire.setClock(400000);
    
    // Initialize OLED display
    if(!display.begin()) {
        Serial.println("SSD1306 allocation failed");
    } else {
        Serial.println("OLED Display initialized");
        showStartupScreen();
    }
    
    // Initialize MPU6050
    if (testMPU6050Connection()) {
        Serial.println("✓ MPU6050 found at address 0x69!");
        
        // Configure MPU6050 for optimal performance
        writeMPU6050(MPU6050_PWR_MGMT_1, 0x00);  // Wake up
        writeMPU6050(0x1C, 0x00);  // Accelerometer ±2g range
        writeMPU6050(0x1B, 0x00);  // Gyroscope ±250°/s range
        writeMPU6050(0x1A, 0x03);  // Low pass filter ~44Hz
        delay(100);
        
        Serial.println("✓ MPU6050 initialized successfully!");
        calibrateInitialOrientation();
        
    } else {
        Serial.println("✗ MPU6050 not found!");
        showErrorScreen("MPU6050 ERROR!");
        while(1);
    }

    if (WIFI_SSID[0]) {
      if (xTaskCreate(cloudWorker, "myosa-cloud", 16384, nullptr, 1, nullptr) != pdPASS) {
        Serial.println("Cloud task unavailable. Monitoring locally.");
      }
    }
    pinMode(BUZZER_PIN, OUTPUT);
    digitalWrite(BUZZER_PIN, LOW);
    Serial.println("Starting comprehensive health monitoring...");
}

bool cloudReady() {
  if (!WIFI_SSID[0]) return false;
  if (WiFi.status() != WL_CONNECTED) {
    if (millis() - lastWifiAttempt >= WIFI_RETRY_MS) {
      lastWifiAttempt = millis();
      WiFi.reconnect();
    }
    return false;
  }
  if (!API_KEY[0] || !DATABASE_URL[0] || !USER_EMAIL[0] || !USER_PASSWORD[0]) return false;
  if (!firebaseStarted) {
    config.api_key = API_KEY;

    /* Assign the user sign in credentials */
    auth.user.email = USER_EMAIL;
    auth.user.password = USER_PASSWORD;

    /* Assign the RTDB URL (required) */
    config.database_url = DATABASE_URL;

    config.token_status_callback = tokenStatusCallback; // see addons/TokenHelper.h

    Firebase.reconnectNetwork(false);
    fbdo.setBSSLBufferSize(4096 , 1024 );

    Firebase.begin(&config, &auth);

    Firebase.setDoubleDigits(5);
    
    firebaseStarted = true;
  }
  return Firebase.ready();
}

void syncCloudData() {
  if (!sessionID.length() && !openCloudSession()) return;
  if (Firebase.getBool(fbdo, "/StepDetect")) {
    step_detect.store(fbdo.to<bool>());
  }
  if (Firebase.getBool(fbdo, "/FindMy") && fbdo.to<bool>()) {
    locateRequested.store(true);
    Firebase.setBool(fbdo, "/FindMy", false);
  }
  Firebase.setInt(fbdo, sessionID + "/stepCount", reportedSteps.load());
  if (sendBufferedData()) Firebase.setTimestamp(fbdo, sessionID + "/lastUpload");
}

void cloudWorker(void* parameter) {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  lastWifiAttempt = millis();
  for (;;) {
    if (cloudReady() && (millis() - sendDataPrevMillis >= 5000 || !sendDataPrevMillis)) {
      sendDataPrevMillis = millis();
      syncCloudData();
    }
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

void loop() {
  // Read sensor data from MPU6050
  readSensorData();

  // Process step counting if enabled
  if (step_detect) {
    processStepCounting();
  } else {
    stepCount = 0;                    // Reset step count
    step_L_peak_achieved = false;    // Reset step detection state
  }

  reportedSteps.store(stepCount);
  if (locateRequested.exchange(false)) buzzAlert(3, 80);
  

  // Process seizure and fall detection
  processSeizureDetection();
  processFallDetection();

  // Update the OLED display every 20ms (50Hz)
  if (millis() - lastDisplayUpdate > 20) {
    updateDisplay();
    lastDisplayUpdate = millis();
  }

  // Log health data to Serial every second
  logHealthData();

  // Delay for a 20Hz loop frequency
  delay(20);
}


void readSensorData() {
    // Read accelerometer data
    int16_t accelX_raw = readMPU6050(MPU6050_ACCEL_XOUT_H);
    int16_t accelY_raw = readMPU6050(MPU6050_ACCEL_XOUT_H + 2);
    int16_t accelZ_raw = readMPU6050(MPU6050_ACCEL_XOUT_H + 4);
    
    // Read gyroscope data
    int16_t gyroX_raw = readMPU6050(MPU6050_GYRO_XOUT_H);
    int16_t gyroY_raw = readMPU6050(MPU6050_GYRO_XOUT_H + 2);
    int16_t gyroZ_raw = readMPU6050(MPU6050_GYRO_XOUT_H + 4);
    
    // Convert to g units and degrees/second
    float rawAx = accelX_raw / 16384.0;
    float rawAy = accelY_raw / 16384.0;
    float rawAz = accelZ_raw / 16384.0;
    float rawGx = gyroX_raw / 131.0;
    float rawGy = gyroY_raw / 131.0;
    float rawGz = gyroZ_raw / 131.0;
    
    // Apply direct assignment (Kalman filtering commented out)
    filteredAx = rawAx;
    filteredAy = rawAy;
    filteredAz = rawAz;
    filteredGx = rawGx;
    filteredGy = rawGy;
    filteredGz = rawGz;

    float net_acc = sqrt(filteredAx * filteredAx + 
                    filteredAy * filteredAy + 
                    filteredAz * filteredAz);

    bufferSensorData(net_acc);
}

void processStepCounting(){
     float accelMagnitude = sqrt(filteredAx * filteredAx + 
                               filteredAy * filteredAy + 
                               filteredAz * filteredAz);
    
    if(accelMagnitude < threshold_step){
        step_L_peak_achieved = true;
    }

    if(accelMagnitude > 0.95 && accelMagnitude < 1.05 ){
        if(step_L_peak_achieved){
            stepCount += 2;
            step_H_peak_achieved = false;
            step_L_peak_achieved = false;
        }
    }
}

void processSeizureDetection() {
    float accelMagnitude = sqrt(filteredAx * filteredAx + 
                               filteredAy * filteredAy + 
                               filteredAz * filteredAz);
    
    unsigned long currentTime = millis();
    
    // Check for seizure-like acceleration bursts
    if (accelMagnitude > SEIZURE_THRESHOLD) {
        last_seizure_activity = currentTime;
        
        if (!seizure_detected) {
            seizure_start_time = currentTime;
            seizure_detected = true;
            seizure_burst_count = 1;
        } else {
            seizure_burst_count++;
            
            // Check if we have enough consecutive bursts over the duration
            if ((currentTime - seizure_start_time) >= SEIZURE_DURATION && 
                seizure_burst_count >= SEIZURE_BURST_COUNT) {
                
                triggerSeizureAlert();
                seizure_burst_count = 1;
                return;
            }
        }
    } else {
        // Reset if no activity for reset time
        if (seizure_detected && (currentTime - last_seizure_activity) > SEIZURE_RESET_TIME) {
            resetSeizureDetection();
            seizure_burst_count = 1;
        }
    }
}

void processFallDetection() {
    float accelMagnitude = sqrt(filteredAx * filteredAx + 
                               filteredAy * filteredAy + 
                               filteredAz * filteredAz);
    
    float gyroMagnitude = sqrt(filteredGx * filteredGx + 
                              filteredGy * filteredGy + 
                              filteredGz * filteredGz);
    
    unsigned long currentTime = millis();
    
    float reset_time_thresholds = 200;
    // Phase 1: Free fall detection
    if (!fall_free_fall_detected && accelMagnitude < FALL_FREE_FALL_THRESHOLD) {
        fall_free_fall_detected = true;
        fall_detection_start = currentTime;
        Serial.println("Free fall phase detected!");
    }
    
    // Phase 2: Impact detection (after free fall)
    if (fall_free_fall_detected && !fall_impact_detected && 
        accelMagnitude > FALL_IMPACT_THRESHOLD) {
        unsigned long currentTime_2 = millis();
        if(currentTime_2 - fall_detection_start >= reset_time_thresholds){
            fall_impact_detected = true;
            fall_stillness_start = currentTime;
            Serial.println("Impact phase detected!");
        }
    }
    
    // Phase 4: Stillness confirmation
    if (fall_impact_detected) {
        if (accelMagnitude < FALL_STILLNESS_THRESHOLD && (currentTime - fall_stillness_start) > FALL_STILLNESS_TIME) {
            if(accelMagnitude > FALL_STILLNESS_THRESHOLD_min){
                fall_stillness_comfirmed++;
            }
        }
    }
    
    if (fall_free_fall_detected && fall_impact_detected && fall_stillness_comfirmed > 10) { 
        triggerFallAlert();
    }

    // Reset fall detection if too much time has passed
    if (fall_free_fall_detected && (currentTime - fall_detection_start) < reset_time_thresholds) {
        if(accelMagnitude > FALL_IMPACT_THRESHOLD){
            resetFallDetection();
        }  
    } else if (currentTime - fall_detection_start > 1300){
        resetFallDetection();
    }
}

float calculateOrientationChange() {
    float currentOrientation[3] = {
        atan2(filteredAy, filteredAz) * 180.0 / PI,
        atan2(-filteredAx, sqrt(filteredAy * filteredAy + filteredAz * filteredAz)) * 180.0 / PI,
        atan2(filteredAy, filteredAx) * 180.0 / PI
    };
    
    float maxChange = 0;
    for (int i = 0; i < 3; i++) {
        float change = abs(currentOrientation[i] - initial_orientation[i]);
        if (change > maxChange) {
            maxChange = change;
        }
    }
    
    return maxChange;
}

void calibrateInitialOrientation() {
    delay(1000);  // Wait for sensor to stabilize
    
    // Read current sensor data for calibration
    readSensorData();
    
    initial_orientation[0] = atan2(filteredAy, filteredAz) * 180.0 / PI;
    initial_orientation[1] = atan2(-filteredAx, sqrt(filteredAy * filteredAy + filteredAz * filteredAz)) * 180.0 / PI;
    initial_orientation[2] = atan2(filteredAy, filteredAx) * 180.0 / PI;
    
    Serial.println("Initial orientation calibrated");
}

void triggerSeizureAlert() {
    currentMode = MODE_SEIZURE_ALERT;
    alertStartTime = millis();
    
    Serial.println("*** SEIZURE DETECTED! ALERT! ***");
    buzzAlert(5, 200);  // 5 buzzes, 200ms each
    
    resetSeizureDetection();
}

void triggerFallAlert() {
    currentMode = MODE_FALL_ALERT;
    alertStartTime = millis();
    fall_detected = true;
    
    Serial.println("*** FALL DETECTED! ALERT! ***");
    buzzAlert(3, 100);  // 3 buzzes, 100ms each

    resetFallDetection();
}

void resetSeizureDetection() {
    seizure_start_time = 0;
    seizure_detected = false;
    seizure_burst_count = 0;
    last_seizure_activity = 0;
}

void resetFallDetection() {
    fall_free_fall_detected = false;
    fall_impact_detected = false;
    fall_orientation_changed = false;
    fall_detection_start = 0;
    fall_stillness_start = 0;
    fall_detected = false;
    fall_stillness_comfirmed = 0;
}

void updateDisplay() {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    
    switch (currentMode) {
        case MODE_MONITORING: {
            display.print("Health Monitor");
            display.setCursor(0, 12);
            display.print("Steps: ");
            display.print(stepCount);
            
            display.setCursor(0, 24);
            float currentAccel = sqrt(filteredAx * filteredAx + filteredAy * filteredAy + filteredAz * filteredAz);
            display.print("Accel: ");
            display.print(currentAccel, 1);
            display.print("g");
            
            display.setCursor(0, 36);
            display.print("Status: NORMAL");
            
            display.setCursor(0, 48);
            display.print(WiFi.status() == WL_CONNECTED ? "WiFi connected" : "WiFi offline");
            break;
        }
            
        case MODE_SEIZURE_ALERT: {
            display.setTextSize(2);
            display.print("SEIZURE");
            display.setCursor(0, 20);
            display.print("ALERT!");
            display.setTextSize(1);
            display.setCursor(0, 40);
            display.print("Contact: Emergency");
            display.setCursor(0, 52);
            display.print("Steps today: ");
            display.print(stepCount);
            
            // Return to monitoring after 10 seconds
            if (millis() - alertStartTime > 10000) {
                currentMode = MODE_MONITORING;
            }
            break;
        }
            
        case MODE_FALL_ALERT: {
            display.setTextSize(2);
            display.print("FALL");
            display.setCursor(0, 20);
            display.print("DETECTED");
            display.setTextSize(1);
            display.setCursor(0, 40);
            display.print("Emergency Alert!");
            display.setCursor(0, 52);
            display.print("Steps: ");
            display.print(stepCount);
            
            // Return to monitoring after 15 seconds
            if (millis() - alertStartTime > 15000) {
                currentMode = MODE_MONITORING;
            }
            break;
        }
    }
    
    display.display();
}

void showStartupScreen() {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.print("Health Monitor v2.0");
    display.setCursor(0, 12);
    display.print("Step Counter");
    display.setCursor(0, 24);
    display.print("Seizure Detection");
    display.setCursor(0, 36);
    display.print("Fall Detection");
    display.setCursor(0, 52);
    display.print("Initializing...");
    display.display();

}

void showErrorScreen(const char* error) {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.print(error);
    display.display();
}

void buzzAlert(int numBuzz, int duration) {
    for (int i = 0; i < numBuzz; i++) {
        digitalWrite(BUZZER_PIN, HIGH);
        delay(duration);
        digitalWrite(BUZZER_PIN, LOW);
        delay(duration);
    }
}

void logHealthData() {
    static unsigned long lastLog = 0;
    if (millis() - lastLog > 1000) {  // Log every second
        float accelMag = sqrt(filteredAx * filteredAx + filteredAy * filteredAy + filteredAz * filteredAz);
        Serial.print("Steps: ");
        Serial.print(stepCount);
        Serial.print(" | Accel: ");
        Serial.print(accelMag, 2);
        Serial.print("g | Mode: ");
        
        switch (currentMode) {
            case MODE_MONITORING: Serial.print("Monitor"); break;
            case MODE_SEIZURE_ALERT: Serial.print("Seizure"); break;
            case MODE_FALL_ALERT: Serial.print("Fall"); break;
        }
        Serial.println();
        
        lastLog = millis();
    }
}

// Function to test MPU6050 connection
bool testMPU6050Connection() {
    Wire.beginTransmission(MPU6050_ADDRESS);
    uint8_t error = Wire.endTransmission();
    return (error == 0);
}

// Function to write to MPU6050 register
void writeMPU6050(uint8_t reg, uint8_t data) {
    Wire.beginTransmission(MPU6050_ADDRESS);
    Wire.write(reg);
    Wire.write(data);
    Wire.endTransmission();
}

// Function to read 16-bit data from MPU6050
int16_t readMPU6050(uint8_t reg) {
    Wire.beginTransmission(MPU6050_ADDRESS);
    Wire.write(reg);
    Wire.endTransmission(false);
    
    Wire.requestFrom(MPU6050_ADDRESS, 2);
    
    int16_t value = 0;
    if (Wire.available() >= 2) {
        value = Wire.read() << 8;  // High byte
        value |= Wire.read();      // Low byte
    }
    
    return value;
}

// Simple Kalman filter implementation for scalar data smoothing
float simpleKalmanFilter(float measurement, float estimate, float& P) {
    float K = P / (P + kalmanR); // Kalman gain
    estimate = estimate + K * (measurement - estimate);
    P = (1 - K) * P + kalmanQ; // Update the error covariance
    return estimate;
}
