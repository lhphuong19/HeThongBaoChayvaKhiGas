#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <DHT.h>

// === WIFI ===
const char *ssid = "Wokwi-GUEST";
const char *password = "";

// === MQTT HIVEMQ ===
const char *mqtt_server = "c1efe30fb5dd4bf09218916ce1e1c320.s1.eu.hivemq.cloud";
const char *mqtt_user = "lhphuong19";
const char *mqtt_pass = "Phuong1910";

WiFiClientSecure espClient;
PubSubClient client(espClient);

// === CẢM BIẾN ===
#define DHTPIN 4
#define DHTTYPE DHT22
DHT dht(DHTPIN, DHTTYPE);

#define GAS_PIN 34 // MQ-2
#define LED_PIN 17
#define BUZZER_PIN 16

// LED Nhà
#define LIGHT_PIN 18

// === BIẾN GLOBAL ===
unsigned long lastMsg = 0;
bool isAlarmActive = false;
unsigned long lastBlink = 0;
bool alarmState = LOW;

// === NGƯỠNG CẢNH BÁO ===
const float TEMP_THRESHOLD = 55.0; // Báo cháy khi nhiệt độ > 55, độ ẩm < 40% và khí gas > 1800
const float HUM_MAX = 40.0;
const int GAS_THRESHOLD = 1800;

void setup_wifi()
{
  Serial.print("🔌 WiFi...");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED)
  {
    delay(300);
    Serial.print(".");
  }
  Serial.println("\n✅ WiFi OK!");
}

void callback(char *topic, byte *payload, unsigned int length)
{
  String msg = "";
  for (unsigned int i = 0; i < length; i++)
    msg += (char)payload[i];

  Serial.println("MQTT: " + String(topic) + " = " + msg);

  // Xử lý báo động cháy
  if (String(topic) == "esp/alert")
  {
    if (msg == "ON")
    {
      isAlarmActive = true;
    }
    else if (msg == "OFF")
    {
      isAlarmActive = false;
      digitalWrite(LED_PIN, LOW);
      digitalWrite(BUZZER_PIN, LOW);
    }
  }

  // Xử lý điều khiển thiết bị điện trong nhà (đèn)
  if (String(topic) == "home/lights/all")
  {
    bool currentState = digitalRead(LIGHT_PIN);

    if (msg == "ON" && currentState == LOW)
    {
      digitalWrite(LIGHT_PIN, HIGH); // Bật đèn
      Serial.println("💡 Đèn trong nhà: BẬT");
      client.publish("home/lights/state", "ON", true);
    }
    else if (msg == "OFF" && currentState == HIGH)
    {
      digitalWrite(LIGHT_PIN, LOW); // Tắt đèn
      Serial.println("💡 Đèn trong nhà: TẮT");
      client.publish("home/lights/state", "OFF", true);
    }
  }
}

void reconnect()
{
  while (!client.connected())
  {
    Serial.print("MQTT...");
    String clientId = "ESP32-" + String(random(0xffff), HEX);

    if (client.connect(clientId.c_str(), mqtt_user, mqtt_pass))
    {
      Serial.println(" ✅ OK!");
      client.subscribe("esp/alert");
      client.subscribe("home/lights/all");
      if (digitalRead(LIGHT_PIN))
      {
        client.publish("home/lights/state", "ON", true);
      }
      else
      {
        client.publish("home/lights/state", "OFF", true);
      }
    }
    else
    {
      Serial.print(" ❌ rc=" + String(client.state()));
      delay(5000);
    }
  }
}

void setup()
{
  Serial.begin(115200);

  // LED nhà
  pinMode(LIGHT_PIN, OUTPUT);
  digitalWrite(LIGHT_PIN, HIGH);

  // Pins
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  digitalWrite(BUZZER_PIN, LOW);

  // Sensors
  dht.begin();

  // Network
  setup_wifi();
  espClient.setInsecure();
  client.setServer(mqtt_server, 8883);
  client.setCallback(callback);
}

void loop()
{
  if (!client.connected())
    reconnect();
  client.loop();

  // === BUZZER + LED NHÁY 1 GIÂY (500ms ON + 500ms OFF) ===
  if (isAlarmActive)
  {
    if (millis() - lastBlink >= 500)
    {
      lastBlink = millis();
      alarmState = !alarmState;
      digitalWrite(LED_PIN, alarmState);
      digitalWrite(BUZZER_PIN, alarmState);
    }
  }

  // === ĐỌC CẢM BIẾN 5 GIÂY/LẦN ===
  if (millis() - lastMsg > 5000)
  {
    lastMsg = millis();

    // Đọc giá trị thực trước để kiểm tra lỗi
    float rawTemp = dht.readTemperature();
    float rawHum = dht.readHumidity();

    if (isnan(rawTemp) || isnan(rawHum))
    {
      Serial.println("❌ DHT Error!");
      return;
    }

    // Gắn giá trị random theo yêu cầu mới
    float temp = rawTemp + random(-64, 56);
    float hum = rawHum + random(-40, 60);
    int gas = analogRead(GAS_PIN) + random(-3628, 467);

    // Đảm bảo dữ liệu không vượt quá giới hạn vật lý logic sau khi random
    hum = constrain(hum, 0, 100);
    gas = constrain(gas, 0, 4095);

    // ✅ KIỂM TRA ĐIỀU KIỆN CHÁY THEO YÊU CẦU MỚI
    bool fireDetected = (temp >= TEMP_THRESHOLD) &&
                        (hum < HUM_MAX) &&
                        (gas > GAS_THRESHOLD);

    // TỰ ĐỘNG BẬT/TẮT ALARM
    if (fireDetected && !isAlarmActive)
    {
      isAlarmActive = true;
      Serial.println("🚨 PHÁT HIỆN CHÁY! (Nhiệt độ: " + String(temp, 1) + "°C)");
    }
    else if (!fireDetected && isAlarmActive)
    {
      isAlarmActive = false;
      digitalWrite(LED_PIN, LOW);
      digitalWrite(BUZZER_PIN, LOW);
      Serial.println("✅ AN TOÀN");
    }

    // MQTT JSON
    String json = "{";
    json += "\"temperature\":" + String(temp, 1) + ",";
    json += "\"humidity\":" + String(hum, 1) + ",";
    json += "\"gas\":" + String(gas);
    json += "}";

    Serial.println("📤 " + json);
    client.publish("esp/data", json.c_str());
  }
}