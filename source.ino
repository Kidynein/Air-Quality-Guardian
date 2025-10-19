#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <FirebaseESP32.h>
#include <NTPClient.h>
#include <WiFiUdp.h>
#include <PubSubClient.h>
// =================== YOUR DETAILS ===================
#define WIFI_SSID       "._."
#define WIFI_PASSWORD   "22042005"

// --- Firebase Credentials ---
#define FIREBASE_HOST "https://data-c20b1-default-rtdb.asia-southeast1.firebasedatabase.app/"
#define FIREBASE_AUTH "AIzaSyAJJH9Il0Cy33ulUF7DcXoIbW9GHk6AEiI"
// =====================================================

// --- Hardware Pins ---
LiquidCrystal_I2C lcd(0x27, 16, 2);
const int dustPin = 32;
const int ledPowerPin = 5;
const int mq135Pin = 34;
const int buzzerPin = 14;
const int led1Pin = 2;   // LED 1
const int led2Pin = 4;   // LED 2

// --- Sensor Timing ---
const int samplingTime = 280;
const int deltaTime    = 40;
const int sleepTime    = 9680;

// --- Firebase object ---
FirebaseData fbdo;
FirebaseConfig config;
FirebaseAuth auth;

// --- NTP ---
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", 7 * 3600); // UTC+7

// --- MQTT ---
const char* mqtt_server = "test.mosquitto.org";
const int mqtt_port = 1883;
WiFiClient espClient;
PubSubClient client(espClient);

/// --- PushSafer ---
const char* host = "www.pushsafer.com";
const int port = 80;
const char* pushsaferKey = "6te1nne8W94oqI9kqDCP"; 

// --- Cooldown timer for notifications ---
unsigned long lastNotificationTime = 0;
const unsigned long notificationCooldown = 10000;

// --- Control ---
int pm25_threshold = 80;
int gas_threshold = 300;
int automode = 1;

void wifiConnect(){
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi Connected!");
}

// Hàm khi nhận tin nhắn MQTT
void callback(char* topic, byte* payload, unsigned int length) {
  String message;
  for (int i = 0; i < length; i++) {
    message += (char)payload[i];
  }
  message.trim();
  Serial.printf("Nhận từ topic [%s]: %s\n", topic, message.c_str());
  if (String(topic) == "home/airguardian/control") {
    if (message.equalsIgnoreCase("ON")) {
      digitalWrite(led1Pin, HIGH);
      digitalWrite(led2Pin, HIGH);
      client.publish("home/airguardian/controlWeb", "1");
      Serial.println("Máy lọc không khí BẬT");
    } 
    else if (message.equalsIgnoreCase("OFF")) {
      digitalWrite(led1Pin, LOW);
      digitalWrite(led2Pin, LOW);
      client.publish("home/airguardian/controlWeb", "0");
      Serial.println("Máy lọc không khí TẮT");
    }
  }
  if (String(topic) == "home/airguardian/pm25_threshold") {
    pm25_threshold = message.toInt();
    Serial.printf("Cập nhật ngưỡng PM2.5 = %d\n", pm25_threshold);
  }
  if (String(topic) == "home/airguardian/gas_threshold") {
    gas_threshold = message.toInt();
    Serial.printf("Cập nhật ngưỡng Gas = %d\n", gas_threshold);
  }
  if (String(topic) == "home/airguardian/automode") {
    if (message.equalsIgnoreCase("ON")) {
      automode = 1;
      Serial.println("Chế độ tự động đang bật");
    } 
    else if (message.equalsIgnoreCase("OFF")) {
      automode = 0;
      Serial.println("Chế độ tự động đang tắt");
    }
  }
}
// Kết nối MQTT
void MQTTreconnect() {
  while (!client.connected()) {
    Serial.print("Kết nối MQTT...");
    if (client.connect("ESP32_AirGuardian")) {
      Serial.println("Connected");
      client.subscribe("home/airguardian/control");
      client.subscribe("home/airguardian/pm25_threshold");
      client.subscribe("home/airguardian/gas_threshold");
      client.subscribe("home/airguardian/automode");
    } else {
      Serial.print("Thất bại, rc=");
      Serial.print(client.state());
      Serial.println(" Thử lại sau 5s");
      delay(5000);
    }
  }
}

String urlencode(String str) {
  String encoded = "";
  char c;
  char code0;
  char code1;
  char code2;
  for (int i = 0; i < str.length(); i++) {
    c = str.charAt(i);
    if (isalnum(c)) {
      encoded += c;
    } else {
      code1 = (c >> 4) & 0xF;
      code2 = c & 0xF;
      code0 = '%';
      encoded += code0;
      encoded += "0123456789ABCDEF"[code1];
      encoded += "0123456789ABCDEF"[code2];
    }
  }
  return encoded;
}

void sendHttpRequest() {
  WiFiClient client;
  while (!client.connect(host, port)) {
    Serial.println("Connection fail");
    delay(1000);
  }

  String title = "ESP32 Alert";
  String message = "Air quality exceeds pollution threshold!!!";

  String postData = "k=" + String(pushsaferKey) +
                  "&t=" + urlencode(title) +
                  "&m=" + urlencode(message);

  client.print("POST /api HTTP/1.1\r\n");
  client.print("Host: " + String(host) + "\r\n");
  client.print("Content-Type: application/x-www-form-urlencoded\r\n");
  client.print("Content-Length: " + String(postData.length()) + "\r\n");
  client.print("Connection: close\r\n\r\n");
  client.print(postData);

  delay(500);

  while (client.available()) {
    String line = client.readStringUntil('\r');
    Serial.print(line);
  }
}

void setup() {
  Serial.begin(9600);

  // --- Hardware init ---
  pinMode(ledPowerPin, OUTPUT);
  digitalWrite(ledPowerPin, HIGH);
  pinMode(buzzerPin, OUTPUT);
  digitalWrite(buzzerPin, LOW);
  analogSetWidth(12);
  analogSetPinAttenuation(dustPin, ADC_11db);
  analogSetPinAttenuation(mq135Pin, ADC_11db);
  pinMode(led1Pin, OUTPUT);
  pinMode(led2Pin, OUTPUT);
  digitalWrite(led1Pin, LOW);
  digitalWrite(led2Pin, LOW);

  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Connecting WiFi...");
  // -- WIFI --
  wifiConnect();

  // --- NTP sync ---
  timeClient.begin();
  while (!timeClient.update()) {
    timeClient.forceUpdate();
  }
  Serial.println("Time synced: " + timeClient.getFormattedTime());

  // --- MQTT ---
  client.setServer(mqtt_server, mqtt_port);
  client.setCallback(callback);

  // --- Firebase ---
  config.host = FIREBASE_HOST;
  config.signer.tokens.legacy_token = FIREBASE_AUTH;

  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Air Monitor Ready");
}

float readDustPM25() {
  digitalWrite(ledPowerPin, LOW);
  delayMicroseconds(samplingTime);
  int raw = analogRead(dustPin);
  delayMicroseconds(deltaTime);
  digitalWrite(ledPowerPin, HIGH);
  delayMicroseconds(sleepTime);
  float voltage = raw * 3.3 / 4095.0;
  float dustDensity_mg_m3 = 0.17 * voltage - 0.1;
  if (dustDensity_mg_m3 < 0) dustDensity_mg_m3 = 0;
  return dustDensity_mg_m3 * 1000; // µg/m³
}

float readMQ135PPM() {
  int raw = analogRead(mq135Pin);
  float voltage = raw * 3.3 / 4095.0;
  float resistance = (3.3 - voltage) / voltage;
  float ppm = 1.0 / (0.03588 * pow(resistance, 1.336));
  return ppm;
}

int linearMap(float C, float Clow, float Chigh, int Ilow, int Ihigh) {
  return (int)(((Ihigh - Ilow) / (Chigh - Clow)) * (C - Clow) + Ilow);
}

int calculateAQI(float pm25) {
  if (pm25 <= 12.0) return linearMap(pm25, 0.0, 12.0, 0, 50);
  if (pm25 <= 35.4) return linearMap(pm25, 12.1, 35.4, 51, 100);
  if (pm25 <= 55.4) return linearMap(pm25, 35.5, 55.4, 101, 150);
  if (pm25 <= 150.4) return linearMap(pm25, 55.5, 150.4, 151, 200);
  if (pm25 <= 250.4) return linearMap(pm25, 150.5, 250.4, 201, 300);
  if (pm25 <= 350.4) return linearMap(pm25, 250.5, 350.4, 301, 400);
  if (pm25 <= 500.4) return linearMap(pm25, 350.5, 500.4, 401, 500);
  return 500; // max AQI
}

void loop() {
  if (!client.connected()) {
    MQTTreconnect();
  }
  client.loop();
  float pm25_value = readDustPM25();
  float ppm_value = readMQ135PPM();
  timeClient.update();
  long timestamp = timeClient.getEpochTime();

  Serial.printf(">> PM2.5: %.1f ug/m3\n", pm25_value);
  Serial.printf(">> MQ135: %.1f ppm\n", ppm_value);

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("PM2.5:"); lcd.print((int)pm25_value);
  lcd.setCursor(0, 1);
  lcd.print("MQ135:"); lcd.print((int)ppm_value); lcd.print("ppm");

  int aqi = calculateAQI(pm25_value);

  String basePath = "/air_quality_logs/" + String(timestamp);
  Firebase.setInt(fbdo, basePath + "/aqi", aqi);
  Firebase.setInt(fbdo, basePath + "/pm25", (int)pm25_value);
  Firebase.setInt(fbdo, basePath + "/gas", (int)ppm_value);
  Firebase.setInt(fbdo, basePath + "/ts", timestamp);
  bool danger = (pm25_value > pm25_threshold || ppm_value > gas_threshold);
  if (automode){
    if (danger) {
      tone(buzzerPin, 1000);
      digitalWrite(led1Pin, HIGH); // Bật LED 1
      digitalWrite(led2Pin, HIGH); // Bật LED 2
      client.publish("home/airguardian/controlWeb", "1");
      lcd.setCursor(11, 1);
      lcd.print("!!");

      if (lastNotificationTime == 0 || millis() - lastNotificationTime > notificationCooldown) {
        sendHttpRequest();
        lastNotificationTime = millis();
      }
      delay(1000);
      noTone(buzzerPin);
    } else {
      noTone(buzzerPin);
      digitalWrite(led1Pin, LOW); // Tắt LED 1
      digitalWrite(led2Pin, LOW); // Tắt LED 2
      client.publish("home/airguardian/controlWeb", "0");
    }
  }
  delay(1000);
}