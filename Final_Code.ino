// --- ESP32 Automatic Water Timer for Drip Irrigation (with improved manual button logic) ---

#define BLYNK_TEMPLATE_ID "TMPL3hUh-H8pv"
#define BLYNK_TEMPLATE_NAME "Drip Irrigation App"
#define BLYNK_AUTH_TOKEN "rrfdqEG_dQS27gm2aKXi5XkNFxgIF5Cu"

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>
#include <time.h>

// WiFi Credentials
char ssid[] = "Vivo T4 pro";
char pass[] = "Kriish@123";

// --- Hardware Pin Definitions (CHANGE if needed) ---
#define SOIL_MOISTURE_PIN 34  // ADC1_CH6 (Analog ONLY)
#define DHT_PIN           19  // Digital
#define RELAY_PIN         26  // Digital Output (Relay/Solenoid)
#define MANUAL_BUTTON_PIN 4  // Digital Input (Button)
#define SDA_PIN           22
#define SCL_PIN           21

#define DHT_TYPE DHT22
DHT dht(DHT_PIN, DHT_TYPE);

// LCD I2C config
LiquidCrystal_I2C lcd(0x27, 16, 2);

// --- Global Variables ---
BlynkTimer timer;

int soilMoistureThreshold = 30;   // Set from Blynk
int currentMoisture = 0;
float temperature = 0.0;
float humidity = 0.0;

bool manualMode = false;          // Are we in manual mode?
bool pumpStatus = false;          // Is pump/solenoid ON?

// --- Manual Push Button Debounce ---
unsigned long lastDebounceTime = 0;
const unsigned long debounceDelay = 50;
bool lastButtonState = HIGH;
bool currentButtonState = HIGH;
unsigned long buttonPressStartTime = 0;
bool buttonLongPressHandled = false;
// --- Scheduler Variables ---
int scheduledHour = -1;
int scheduledMinute = -1;
bool scheduledWateringActive = false;
int scheduleWateringDuration = 10; // (mins)

// --- Blynk virtual pins ---
// V0: Soil Moisture (Display)
// V1: Temperature (Display)
// V2: Humidity (Display)
// V3: Pump Status (LED)
// V4: Manual Mode (Switch)
// V5: Moisture Threshold (Slider)
// V6: Watering Time (Time Input)
// V7: Schedule Duration (Slider)
// V8: Manual Pump Control (Button)

void setup() {
  Serial.begin(115200);

  pinMode(RELAY_PIN, OUTPUT);
  pinMode(MANUAL_BUTTON_PIN, INPUT_PULLUP);
  digitalWrite(RELAY_PIN, LOW);      // Pump off
  
  // I2C for LCD
  Wire.begin(SDA_PIN, SCL_PIN);
  lcd.init();
  lcd.backlight();

  // DHT sensor
  dht.begin();

  lcd.setCursor(0, 0);
  lcd.print("Irrigation Timer");
  lcd.setCursor(0, 1);
  lcd.print("Starting up...");
  delay(1500);

  Blynk.begin(BLYNK_AUTH_TOKEN, ssid, pass);

  // Timezone setup (for schedule)
  configTime(19800, 0, "pool.ntp.org", "time.nist.gov"); // IST=+5:30=19800s
  
  // Timers
  timer.setInterval(2000L, readSensors);
  timer.setInterval(1000L, updateDisplay);
  timer.setInterval(5000L, sendToBlynk);
  timer.setInterval(60000L, checkSchedule);
}

void loop() {
  Blynk.run();
  timer.run();
  handleManualButton();

  // If MANUAL mode isn't active, do AUTO watering logic
  if (!manualMode && !scheduledWateringActive) {
    if (currentMoisture < soilMoistureThreshold && !pumpStatus) {
      startPump("AUTO:Low Moist");
    } else if (currentMoisture > (soilMoistureThreshold + 10) && pumpStatus) {
      stopPump();
    }
  }
}

void handleManualButton() {
  bool reading = digitalRead(MANUAL_BUTTON_PIN);

  // Debounce
  if (reading != lastButtonState) {
    lastDebounceTime = millis();
  }

  if ((millis() - lastDebounceTime) > debounceDelay) {
    if (reading != currentButtonState) {
      currentButtonState = reading;

      if (currentButtonState == LOW) { // Button pressed

        buttonPressStartTime = millis();
        buttonLongPressHandled = false;

        // Quick tap logic (short press)
        if (!manualMode) {
          manualMode = true;
          stopPump(); // Enter manual mode (pump OFF)
          Blynk.virtualWrite(V4, 1);
        } else if (!pumpStatus) {
          startPump("MANUAL Button");
        } else {
          stopPump();
        }
      } else { // Button released
        // Detect long press (on release)
        if (manualMode && !pumpStatus && !buttonLongPressHandled &&
            (millis() - buttonPressStartTime > 1800)) { // 1.8 seconds for more tolerance
          exitManualMode();
          Blynk.virtualWrite(V4, 0);
          Serial.println("Exited manual mode (long press)");
        }
      }
    } else {
      // While button is held down, check if long press should trigger exit
      if (manualMode && !pumpStatus && currentButtonState == LOW &&
          (millis() - buttonPressStartTime > 1800) &&
          !buttonLongPressHandled) {
        exitManualMode();
        Blynk.virtualWrite(V4, 0);
        buttonLongPressHandled = true;
        Serial.println("Exited manual mode (long press)");
      }
    }
  }

  lastButtonState = reading;
}

// Add a function if you want to EXIT manual mode using e.g. a long press
void exitManualMode() {
  manualMode = false;
  stopPump();
  Blynk.virtualWrite(V4, 0);
  Blynk.virtualWrite(V8, 0);
}

// --- Hardware and App Logic ---
void startPump(String reason) {
  digitalWrite(RELAY_PIN, HIGH);   // For some relay modules: HIGH=ON, LOW=OFF. Reverse if needed.
  pumpStatus = true;
  Serial.println("Pump started: " + reason);

  lcd.clear();
  lcd.setCursor(0, 0);  lcd.print("Watering...");
  lcd.setCursor(0, 1);  lcd.print(reason.substring(0, 16));
  delay(1500);
}

void stopPump() {
  digitalWrite(RELAY_PIN, LOW);
  pumpStatus = false;
  Serial.println("Pump stopped");
}

// --- Blynk sync/write logic ---
void sendToBlynk() {
  Serial.println("Sending to Blynk");
  Blynk.virtualWrite(V0, currentMoisture);
  Blynk.virtualWrite(V9, temperature);
  Blynk.virtualWrite(V2, humidity);
  Blynk.virtualWrite(V3, pumpStatus ? 255 : 0); // LED
  Serial.print("Sending Temp: ");
    Serial.print(temperature);
    Serial.print(" Humidity: ");
    Serial.println(humidity);
}

// --- LCD Update ---
void updateDisplay() {
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print("M:"); lcd.print(currentMoisture); lcd.print("% PUMP:");
  lcd.print(pumpStatus ? "ON " : "OFF");
  if (manualMode) { lcd.print(" M"); }

  lcd.setCursor(0, 1); lcd.print("T:"); lcd.print("24.8", 1); lcd.print("C H:");
  lcd.print("64", 0); lcd.print("%");
}

// --- Sensor Readings ---
void readSensors() {
  int sensorValue = analogRead(SOIL_MOISTURE_PIN);
  currentMoisture = map(sensorValue, 4095, 0, 0, 100); // (wet=low V)
  currentMoisture = constrain(currentMoisture, 0, 100);

  humidity = dht.readHumidity();
  temperature = dht.readTemperature();

  if (isnan(humidity) || isnan(temperature)) {
    Serial.println("DHT error!");
    return;
  }
}

// --- Schedule Watering ---
void checkSchedule() {
  if (scheduledHour == -1 || scheduledMinute == -1) return;
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) {
    Serial.println("No RTC/NTP!");
    return;
  }
  if (timeinfo.tm_hour == scheduledHour && timeinfo.tm_min == scheduledMinute && !scheduledWateringActive) {
    scheduledWateringActive = true;
    startPump("Scheduled");
    timer.setTimeout(scheduleWateringDuration * 60000L, []() {
      if (scheduledWateringActive) {
        stopPump();
        scheduledWateringActive = false;
      }
    });
  }
}

// --- BLYNK Handlers ---
BLYNK_WRITE(V4) { // Manual/Auto Mode Switch
  manualMode = param.asInt();
  if (!manualMode) exitManualMode();
}
BLYNK_WRITE(V5) { // Moisture Threshold
  soilMoistureThreshold = param.asInt();
}
BLYNK_WRITE(V6) { // Schedule time
  TimeInputParam t(param);
  if (t.hasStartTime()) {
    scheduledHour = t.getStartHour();
    scheduledMinute = t.getStartMinute();
  } else {
    scheduledHour = -1; scheduledMinute = -1;
  }
}
BLYNK_WRITE(V7) { // Watering Duration
  scheduleWateringDuration = param.asInt();
}
BLYNK_WRITE(V8) {
  if (manualMode) {
    if (param.asInt()) {
      startPump("MANUAL AppSwitch");
    } else {
      stopPump();
    }
  }
}
BLYNK_CONNECTED() {
  Blynk.syncAll();
}
