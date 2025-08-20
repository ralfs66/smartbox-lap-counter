#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// Display configuration
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET    -1
#define SCREEN_ADDRESS 0x3C

// Pin definitions
#define BUZZER_PIN   26    // Buzzer connected to pin 26
#define RELAY_PIN    33    // Relay connected to pin 33
#define TRIGGER_PIN  5     // trigger for ultrasound sensor
#define ECHO_PIN     18    // echo for ultrasound sensor
#define BUTTON1_PIN  12    // Red button
#define BUTTON2_PIN  13    // Green button
#define BOOT_BUTTON  0     // Select button

// Constants
#define MAX_LAPS 50
#define DETECTION_DISTANCE 20  // 20cm detection threshold
#define SOUND_SPEED 0.034      // Speed of sound in cm/microsecond
#define DEBOUNCE_DELAY 50      // Button debounce delay
#define MIN_LAP_TIME 5000      // Minimum lap time in milliseconds (5 seconds)

// Distance audio settings
#define MIN_DISTANCE_PITCH 2000    // Highest pitch frequency (Hz) for 1cm
#define MAX_DISTANCE_PITCH 200     // Lowest pitch frequency (Hz) for 100cm+
#define DISTANCE_AUDIO_RANGE 100   // Distance range for audio feedback (cm)


// Global variables
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

unsigned long lapTimes[MAX_LAPS];
unsigned long bestLapTime = 0xFFFFFFFF;  // Initialize to max value
unsigned long sessionStartTime = 0;
unsigned long lastLapTime = 0;
unsigned long lastDetectionTime = 0;
unsigned long button1LastPress = 0;
unsigned long button2LastPress = 0;
unsigned long bootButtonLastPress = 0;

int currentLap = 0;
int totalLaps = 0;
bool isSessionActive = false;
bool isDetectionActive = false;
bool showBestLap = false;
bool showStats = false;
bool showDistance = false;

// Distance measurement
float currentDistance = 0.0;

// Beeper control
bool beeperEnabled = true;

// Session timing
unsigned long sessionStartMillis = 0;
bool sessionTimerStarted = false;

// Button states
bool button1Pressed = false;
bool button2Pressed = false;
bool bootButtonPressed = false;

void setup() {
  Serial.begin(115200);
  
  // Initialize pins
  pinMode(TRIGGER_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(RELAY_PIN, OUTPUT);
  pinMode(BUTTON1_PIN, INPUT_PULLUP);
  pinMode(BUTTON2_PIN, INPUT_PULLUP);
  pinMode(BOOT_BUTTON, INPUT_PULLUP);
  
  // Initialize display
  if(!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    Serial.println(F("SSD1306 allocation failed"));
    for(;;);
  }
  

  
  // Initial display
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(5, 20);
  display.println("LAP COUNTER");
  display.setCursor(20, 45);
  display.println("Press GREEN to start");
  display.display();
  
  // Initial buzzer beep
  beep(100);
  
  Serial.println("Lap Counter initialized");
}

void loop() {
  // Handle button inputs
  handleButtons();
  
  // Handle ultrasonic detection
  handleUltrasonicDetection();
  
  // Update display
  updateDisplay();
  
  // Small delay to prevent overwhelming the system
  delay(50);
}

void handleButtons() {
  // Button 1 (Red) - Reset session if in lap mode, toggle beeper otherwise
  if (digitalRead(BUTTON1_PIN) == LOW && !button1Pressed && 
      (millis() - button1LastPress) > DEBOUNCE_DELAY) {
    button1Pressed = true;
    button1LastPress = millis();
    
    if (isSessionActive) {
      // In lap mode - reset session
      resetSession();
      if (beeperEnabled) beep(200);
    } else {
      // Not in lap mode - toggle beeper
      beeperEnabled = !beeperEnabled;
      if (beeperEnabled) {
        beep(100);
        Serial.println("Beeper: ON");
      } else {
        Serial.println("Beeper: OFF");
      }
    }
  } else if (digitalRead(BUTTON1_PIN) == HIGH) {
    button1Pressed = false;
  }
  
  // Button 2 (Green) - Start/Stop session
  if (digitalRead(BUTTON2_PIN) == LOW && !button2Pressed && 
      (millis() - button2LastPress) > DEBOUNCE_DELAY) {
    button2Pressed = true;
    button2LastPress = millis();
    toggleSession();
    if (beeperEnabled) beep(200);
  } else if (digitalRead(BUTTON2_PIN) == HIGH) {
    button2Pressed = false;
  }
  
  // Boot Button - Toggle display mode
  if (digitalRead(BOOT_BUTTON) == LOW && !bootButtonPressed && 
      (millis() - bootButtonLastPress) > DEBOUNCE_DELAY) {
    bootButtonPressed = true;
    bootButtonLastPress = millis();
    toggleDisplayMode();
    if (beeperEnabled) beep(100);
  } else if (digitalRead(BOOT_BUTTON) == HIGH) {
    bootButtonPressed = false;
  }
}

void handleUltrasonicDetection() {
  // Always measure distance for display
  // Trigger ultrasonic pulse
  digitalWrite(TRIGGER_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIGGER_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIGGER_PIN, LOW);
  
  // Read echo with timeout
  long duration = pulseIn(ECHO_PIN, HIGH, 30000); // 30ms timeout
  currentDistance = duration * SOUND_SPEED / 2;
  
  // Debug output to Serial and play distance pitch
  if (showDistance) {
    Serial.print("Distance: ");
    Serial.print(currentDistance, 1);
    Serial.println(" cm");
    // Play pitch-based distance audio
    playDistancePitch(currentDistance);
  }
  
  // Only process lap detection if session is active
  if (isSessionActive) {
    // Check if object is within detection distance
    if (currentDistance < DETECTION_DISTANCE && currentDistance > 0) {
      if (!isDetectionActive && (millis() - lastDetectionTime) > 1000) {
        // Check minimum lap time (skip check for first lap)
        if (currentLap == 0 || (millis() - lastLapTime) >= MIN_LAP_TIME) {
          // New lap detected
          recordLap();
          lastDetectionTime = millis();
          isDetectionActive = true;
          Serial.println("LAP DETECTED!");
        } else {
          // Too soon for new lap
          unsigned long timeSinceLastLap = millis() - lastLapTime;
          Serial.print("Lap too soon: ");
          Serial.print(timeSinceLastLap);
          Serial.println("ms (min: 5000ms)");
        }
      }
    } else {
      // Reset detection flag when object moves away
      if (isDetectionActive) {
        isDetectionActive = false;
        Serial.println("Object moved away");
      }
    }
  }
}

void recordLap() {
  if (currentLap >= MAX_LAPS) return;
  
  unsigned long currentTime = millis();
  unsigned long lapTime;
  
  if (currentLap == 0) {
    lapTime = currentTime - sessionStartTime;
  } else {
    lapTime = currentTime - lastLapTime;
  }
  
  lapTimes[currentLap] = lapTime;
  lastLapTime = currentTime;
  currentLap++;
  totalLaps++;
  
  // Check if this is a new best lap
  if (lapTime < bestLapTime) {
    bestLapTime = lapTime;
    // Celebration beep
    if (beeperEnabled) {
      for (int i = 0; i < 3; i++) {
        tone(BUZZER_PIN, 1000, 100);  // 1kHz for 100ms
        delay(100);
      }
    }
  } else {
    // Regular lap beep
    if (beeperEnabled) {
      tone(BUZZER_PIN, 800, 150);  // 800Hz for 150ms
    }
  }
  
  Serial.print("Lap ");
  Serial.print(currentLap);
  Serial.print(": ");
  Serial.print(lapTime);
  Serial.println("ms");
}

void toggleSession() {
  if (isSessionActive) {
    // Stop session
    isSessionActive = false;
    showStats = true;
  } else {
    // Start new session
    startNewSession();
  }
}

void startNewSession() {
  isSessionActive = true;
  currentLap = 0;
  totalLaps = 0;
  sessionStartTime = millis();
  sessionStartMillis = millis();
  sessionTimerStarted = true;
  lastLapTime = sessionStartTime;
  showStats = false;
  showBestLap = false;
  showDistance = false;
  
  // Clear lap times array
  for (int i = 0; i < MAX_LAPS; i++) {
    lapTimes[i] = 0;
  }
  
  Serial.println("New session started");
}

void resetSession() {
  isSessionActive = false;
  currentLap = 0;
  totalLaps = 0;
  sessionTimerStarted = false;
  showStats = false;
  showBestLap = false;
  showDistance = false;
  
  Serial.println("Session reset");
}

void toggleDisplayMode() {
  if (showStats) {
    showStats = false;
    showBestLap = true;
  } else if (showBestLap) {
    showBestLap = false;
    showDistance = true;
  } else if (showDistance) {
    showDistance = false;
  } else {
    // From main menu, go directly to distance mode
    showDistance = true;
  }
}

void updateDisplay() {
  display.clearDisplay();
  
  if (showStats) {
    displayStats();
  } else if (showBestLap) {
    displayBestLap();
  } else if (showDistance) {
    displayDistance();
  } else if (isSessionActive) {
    displayActiveSession();
  } else {
    displayMainMenu();
  }
  
  display.display();
}

void displayMainMenu() {
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(5, 5);
  display.println("LAP COUNTER");
  if (bestLapTime != 0xFFFFFFFF) {
    display.setCursor(5, 20);
    display.print("Best: ");
    display.println(formatTime(bestLapTime));
  }
  display.setCursor(5, 35);
  display.println("GREEN: Start");
  display.setCursor(5, 45);
  display.print("RED: Beeper ");
  display.println(beeperEnabled ? "ON" : "OFF");
  display.setCursor(5, 55);
  display.println("BOOT: Distance");
}

void displayActiveSession() {
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(5, 5);
  display.print("LAP ");
  display.println(currentLap + 1);
  display.setCursor(5, 16);
  display.print("Time: ");
  display.println(formatClock());
  if (bestLapTime != 0xFFFFFFFF) {
    display.setCursor(5, 25);
    display.print("Best: ");
    display.println(formatTime(bestLapTime));
  }
  if (currentLap > 0) {
    display.setCursor(5, 35);
    display.print("Last: ");
    display.println(formatTime(lapTimes[currentLap - 1]));
  }
  display.setCursor(5, 45);
  if (isDetectionActive) {
    display.println("DETECTED!");
  } else {
    display.println("Waiting...");
  }
}

void displayStats() {
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(5, 5);
  display.println("SESSION STATS");
  if (totalLaps > 0) {
    display.setCursor(5, 20);
    display.print("Total Laps: ");
    display.println(totalLaps);
    unsigned long totalTime = 0;
    for (int i = 0; i < currentLap; i++) {
      totalTime += lapTimes[i];
    }
    unsigned long avgTime = totalTime / currentLap;
    display.setCursor(5, 30);
    display.print("Avg Lap: ");
    display.println(formatTime(avgTime));
    display.setCursor(5, 40);
    display.print("Best Lap: ");
    display.println(formatTime(bestLapTime));
    display.setCursor(5, 50);
    display.print("Session: ");
    display.println(formatTime(millis() - sessionStartTime));
  } else {
    display.setCursor(5, 30);
    display.println("No laps recorded");
  }
  display.setCursor(5, 60);
  display.println("BOOT: Best Lap | GREEN: New");
}

void displayBestLap() {
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(5, 5);
  display.println("BEST LAP RECORDS");
  if (bestLapTime != 0xFFFFFFFF) {
    display.setCursor(5, 25);
    display.println("BEST TIME:");
    display.setCursor(5, 35);
    display.println(formatTime(bestLapTime));
  } else {
    display.setCursor(5, 30);
    display.println("No best time yet");
  }
  display.setCursor(5, 50);
  display.println("BOOT: Stats | GREEN: New");
}

String formatTime(unsigned long timeMs) {
  if (timeMs == 0) return "00:00.000";
  
  unsigned long minutes = timeMs / 60000;
  unsigned long seconds = (timeMs % 60000) / 1000;
  unsigned long milliseconds = timeMs % 1000;
  
  char timeStr[20];
  sprintf(timeStr, "%02lu:%02lu.%03lu", minutes, seconds, milliseconds);
  return String(timeStr);
}

String formatClock() {
  if (!sessionTimerStarted) {
    return "00:00";
  }
  
  unsigned long sessionTime = millis() - sessionStartMillis;
  unsigned long minutes = sessionTime / 60000;
  unsigned long seconds = (sessionTime % 60000) / 1000;
  
  char clockStr[10];
  sprintf(clockStr, "%02lu:%02lu", minutes, seconds);
  return String(clockStr);
}

void beep(int duration) {
  digitalWrite(BUZZER_PIN, HIGH);
  delay(duration);
  digitalWrite(BUZZER_PIN, LOW);
}

void playDistancePitch(float distance) {
  if (!beeperEnabled || distance <= 0 || distance > DISTANCE_AUDIO_RANGE) {
    return; // No sound if beeper disabled or distance out of range
  }
  
  // Calculate pitch: closer = higher pitch
  // Map distance from 1-100cm to frequency from 2000-200Hz
  int frequency = map(distance, 1, DISTANCE_AUDIO_RANGE, MIN_DISTANCE_PITCH, MAX_DISTANCE_PITCH);
  
  // Play tone for a short duration
  tone(BUZZER_PIN, frequency, 100);
}

void displayDistance() {
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(5, 5);
  display.println("DISTANCE");
  display.setCursor(5, 25);
  if (currentDistance > 0 && currentDistance < 400) {
    display.print(currentDistance, 1);
    display.println(" cm");
  } else if (currentDistance == 0) {
    display.println("No echo");
  } else {
    display.println("Out of range");
  }
  display.setCursor(5, 50);
  display.println("BOOT: Next");
  display.setCursor(5, 60);
  display.println("GREEN: Start");
}
