#include <WiFi.h>
#include <PubSubClient.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <FlowSensor.h>

#define type YFS201
#define SENSOR  27
FlowSensor Sensor(type, SENSOR);
unsigned long timebefore = 0;

// Konfigurasi WiFi
const char* ssid = "TAHU BAKSO BU PUDJI";
const char* password = "opticruise";

// Konfigurasi MQTT
const char* mqtt_server = "broker.hivemq.com";
const int mqtt_port = 1883;
const char* mqtt_topic_control = "smartwater/control";
const char* mqtt_topic_params = "smartwater/params";
const char* mqtt_client_id = "esp32-client-1";

// Konfigurasi HTTP
const char* serverName = "https://script.google.com/macros/s/AKfycbw6bGLirzGZILpCQjyu-_MshY39oIGlwObH-WjXaufTVqCOAeoB4mb64XIE9u8a9DqO/exec";

WiFiClient espClient;
PubSubClient client(espClient);

//Konfigurasi LCD
int lcdColumns = 16;
int lcdRows = 2;
LiquidCrystal_I2C lcd(0x27, lcdColumns, lcdRows); 

// Pin GPIO
const int led = 2;
const int valve = 4;

// Variabel sistem
String ipAddress = "";      // Alamat IP
int interval = 1800;        // Interval pengiriman (detik)
float tarif = 2000;         // Tarif air
bool valveStatus = false;   // Status valve
unsigned long lastSend = 0; // Waktu terakhir pengiriman data
int counter = 0;            // Counter untuk simulasi

//Variable Sensor
long currentMillis = 0;
long previousMillis = 0;
int interval_sensor = 1000;
float calibrationFactor = 1.328;
float correctedVolume = 0.0;

unsigned long sampleCount = 0;
float flowrate = 0;

void count()
{
	Sensor.count();
}

void setup() {
  Serial.begin(115200);
  
  // Inisialisasi GPIO
  pinMode(led, OUTPUT);
  pinMode(valve, OUTPUT);
  digitalWrite(valve, LOW);
  digitalWrite(led, LOW);
  
  // Koneksi WiFi
  setupWiFi();
  
  // Setup MQTT
  client.setServer(mqtt_server, mqtt_port);
  client.setCallback(callback);
  
  // Kirim data pertama saat startup
  sendSensorData();

  //Setup LCD
  Wire.begin();
  lcd.init();
  lcd.backlight();
  splashScreen();
  
  //variable awal sensor
  previousMillis = 0;

  Sensor.begin(count);
}

void loop() {
  //proses sensor
  currentMillis = millis();
  if (currentMillis - previousMillis > interval_sensor) {
    lcd.clear();
    // Hitung flowRate
    Sensor.read();
    flowrate = Sensor.getFlowRate_m() * calibrationFactor;
		correctedVolume = Sensor.getVolume() * calibrationFactor;
		Serial.print("Flow rate (L/minute) : ");
		Serial.println(flowrate);
		timebefore = millis();

    lcd.setCursor(0, 0);
    lcd.print("Flow rate (L/minute) : ");
    lcd.setCursor(0, 1);
    lcd.print(flowrate, 4);
    lcd.setCursor(7, 1);
    lcd.print("L");
    
    previousMillis = millis();
  }

  // Handle MQTT
  if (!client.connected()) {
    reconnect();
  }
  client.loop();
  
  // Kirim data secara periodik
  if (millis() - lastSend >= interval * 1000) {
    sendSensorData();
    lastSend = millis();
  }
  
  counter++;
  delay(10); // Jeda kecil
}

void setupWiFi() {
  WiFi.begin(ssid, password);
  Serial.print("Menghubungkan ke WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  ipAddress = WiFi.localIP().toString();
  Serial.println("\nWiFi Terhubung!");
  Serial.print("IP Address: ");
  Serial.println(ipAddress);
}

void reconnect() {
  while (!client.connected()) {
    Serial.print("Attempting MQTT connection...");
    if (client.connect(mqtt_client_id)) {
      Serial.println("connected");
      client.subscribe(mqtt_topic_control);
      client.subscribe(mqtt_topic_params);
    } else {
      Serial.print("failed, rc=");
      Serial.print(client.state());
      Serial.println(" try again in 5 seconds");
      delay(5000);
    }
  }
}

void callback(char* topic, byte* payload, unsigned int length) {
  String message;
  for (int i = 0; i < length; i++) {
    message += (char)payload[i];
  }

  Serial.print("Message arrived [");
  Serial.print(topic);
  Serial.print("]: ");
  Serial.println(message);

  if (String(topic) == mqtt_topic_control) {
    if (message == "ON") {
      digitalWrite(valve, HIGH);
      valveStatus = true;
      Serial.println("Valve ON");
    } else if (message == "OFF") {
      digitalWrite(valve, LOW);
      valveStatus = false;
      Serial.println("Valve OFF");
    }
  }
  else if (String(topic) == mqtt_topic_params) {
    int commaIndex = message.indexOf(',');
    if (commaIndex > 0) {
      interval = message.substring(0, commaIndex).toInt();
      tarif = message.substring(commaIndex+1).toFloat();
      Serial.printf("Parameter updated - Interval: %d, Tarif: %.2f\n", interval, tarif);
    }
  }
}

void sendSensorData() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi Tidak Terhubung");
    return;
  }

  HTTPClient http;
  http.begin(serverName);
  http.addHeader("Content-Type", "application/json");

  // Format data sebagai JSON
  StaticJsonDocument<200> doc;
  doc["sensor1"] = correctedVolume;  // Data flow meter
  doc["sensor2"] = ipAddress;       // IP Address
  doc["sensor3"] = interval;        // Interval pengiriman
  doc["sensor4"] = tarif;           // Tarif
  doc["sensor5"] = 1;               // Default value
  doc["sensor6"] = valveStatus ? "1" : "0"; // Status valve

  String requestBody;
  serializeJson(doc, requestBody);

  // Kirim data
  int httpResponseCode = http.POST(requestBody);

  if (httpResponseCode > 0) {
    Serial.print("HTTP Response code: ");
    Serial.println(httpResponseCode);
    String response = http.getString();
    Serial.println("Server response:");
    Serial.println(response);
    
    // Indikator LED
    digitalWrite(led, HIGH);
    delay(200);
    digitalWrite(led, LOW);
    resetFlowCalculation();
  } else {
    Serial.print("Error code: ");
    Serial.println(httpResponseCode);
  }

  http.end();
}

void resetFlowCalculation() {
  Sensor.resetVolume();
  Serial.println("Reset berhasil!");
}

void splashScreen() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("WATER FLOW METER");
  lcd.setCursor(0, 1);
  lcd.print("   Version 1.0");
  delay(2000);

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Calib Factor:");
  lcd.setCursor(0, 1);
  lcd.print(calibrationFactor);
  delay(1500);

  lcd.clear();
  lcd.print("Initializing...");
  delay(1000);
  
  lcd.clear();
  lcd.print("  SYSTEM READY");
  lcd.setCursor(0, 1);
  lcd.print("  WAITING FLOW");
  delay(1000);
}