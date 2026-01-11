#include <ArduinoJson.h>
#include <ESP8266WiFi.h>

#include <mqtt.h>
#include <web_server_scheduled.h>
#include <wifi.h>

extern MQTT MqttSettings;

String device_hostname = HOSTNAME;
String TopicCheckIn = "hunter/" + device_hostname + "/checkIn";
String TopicResult = "hunter/" + device_hostname + "/result";
String TopicZone = "hunter/" + device_hostname + "/zone/";
String TopicProgram = "hunter/" + device_hostname + "/program/";

WiFiClient espClient;
PubSubClient client(espClient);

void mqtt_subscribe_topics() {
  Serial.println("[MQTT] Subscribing to topics...");
  int subscribed = 0;
  for (int i = 1; i <= 48; i++) {
    String zone_number = String(i);
    String TopicZoneFull = TopicZone + zone_number;
    if (client.subscribe(TopicZoneFull.c_str())) {
      subscribed++;
    }
  };
  for (int i = 1; i <= 4; i++) {
    String program_number = String(i);
    String TopicProgramFull = TopicProgram + program_number;
    if (client.subscribe(TopicProgramFull.c_str())) {
      subscribed++;
    }
  };
  Serial.printf("[MQTT] Subscribed to %d topics (48 zones + 4 programs)\n", subscribed);
}

void mqtt_connect(const char *MQTT_USER, const char *MQTT_PASSWORD) {
  static bool boot = true;
  
  Serial.println("[MQTT] Attempting to connect...");
  Serial.printf("[MQTT] Server: %s:%d\n", MqttSettings.server.c_str(), MqttSettings.port);
  
  // Handle authentication - support anonymous connections (empty username/password)
  bool hasAuth = (MQTT_USER != NULL && strlen(MQTT_USER) > 0);
  if (hasAuth) {
    Serial.printf("[MQTT] Username: %s\n", MQTT_USER);
    Serial.println("[MQTT] Password: (set)");
  } else {
    Serial.println("[MQTT] Authentication: Anonymous (no username/password)");
  }
  Serial.printf("[MQTT] Client ID: %s\n", HOSTNAME);
  
  // Attempt to connect - PubSubClient accepts NULL or empty strings for anonymous connection
  const char *user = (hasAuth && MQTT_USER != NULL) ? MQTT_USER : NULL;
  const char *pass = (hasAuth && MQTT_PASSWORD != NULL && strlen(MQTT_PASSWORD) > 0) ? MQTT_PASSWORD : NULL;
  
  if (client.connect(HOSTNAME, user, pass, TopicCheckIn.c_str(),
                     0, 0, "Dead Somewhere")) {
    Serial.println("[MQTT] ✓ Connected successfully!");
    
    // Once connected, publish an announcement...
    if (boot == false) {
      Serial.println("[MQTT] Publishing reconnection message...");
      if (client.publish(TopicCheckIn.c_str(), "Reconnected")) {
        Serial.println("[MQTT] ✓ Reconnection message published");
      } else {
        Serial.println("[MQTT] ✗ Failed to publish reconnection message");
      }
    }
    if (boot == true) {
      Serial.println("[MQTT] Publishing boot message...");
      if (client.publish(TopicCheckIn.c_str(), "Rebooted")) {
        Serial.println("[MQTT] ✓ Boot message published");
      } else {
        Serial.println("[MQTT] ✗ Failed to publish boot message");
      }
      boot = false;
    }
    // ... and resubscribe
    mqtt_subscribe_topics();
  } else {
    Serial.print("[MQTT] ✗ Connection failed! State: ");
    Serial.print(client.state());
    Serial.print(" (");
    switch (client.state()) {
      case -4: Serial.print("MQTT_CONNECTION_TIMEOUT"); break;
      case -3: Serial.print("MQTT_CONNECTION_LOST"); break;
      case -2: Serial.print("MQTT_CONNECT_FAILED"); break;
      case -1: Serial.print("MQTT_DISCONNECTED"); break;
      case 1: Serial.print("MQTT_CONNECT_BAD_PROTOCOL"); break;
      case 2: Serial.print("MQTT_CONNECT_BAD_CLIENT_ID"); break;
      case 3: Serial.print("MQTT_CONNECT_UNAVAILABLE"); break;
      case 4: Serial.print("MQTT_CONNECT_BAD_CREDENTIALS"); break;
      case 5: Serial.print("MQTT_CONNECT_UNAUTHORIZED"); break;
      default: Serial.print("UNKNOWN"); break;
    }
    Serial.println(")");
  }
}

void mqttPublishResult(const char *toSend) {
  Serial.printf("[MQTT] Publishing result to %s: %s\n", TopicResult.c_str(), toSend);
  if (client.publish(TopicResult.c_str(), toSend)) {
    Serial.println("[MQTT] ✓ Result published successfully");
  } else {
    Serial.println("[MQTT] ✗ Failed to publish result");
  }
}

void mqtt_callback(char *topic, byte *payload, unsigned int length) {
  String newTopic = topic;
  payload[length] = '\0';
  String payloadStr = String((char *)payload);
  
  Serial.printf("[MQTT] Message received on topic: %s\n", topic);
  Serial.printf("[MQTT] Payload (%d bytes): %s\n", length, payloadStr.c_str());
  
  StaticJsonDocument<200> doc;
  DeserializationError error = deserializeJson(doc, payloadStr);
  if (error) {
    Serial.print(F("[MQTT] ✗ deserializeJson() failed: "));
    Serial.println(error.f_str());
    return;
  }
  
  String action = doc["action"];
  byte time = doc["time"];
  Serial.printf("[MQTT] Parsed action: %s, time: %d\n", action.c_str(), time);
  
  for (byte i = 1; i <= 48; i++) {
    String zone_number = String(i);
    String TopicZoneFull = TopicZone + zone_number;
    if (newTopic == TopicZoneFull.c_str()) {
      Serial.printf("[MQTT] Processing zone %d command\n", i);
      if (action == "start") {
        Serial.printf("[MQTT] Starting zone %d for %d minutes\n", i, time);
        startZone(i, time, "");
      }
      if (action == "stop") {
        Serial.printf("[MQTT] Stopping zone %d\n", i);
        stopZone(i, "");
      }
      return;
    }
  };
  for (byte i = 1; i <= 4; i++) {
    String program_number = String(i);
    String TopicProgramFull = TopicProgram + program_number;
    if (newTopic == TopicProgramFull.c_str()) {
      Serial.printf("[MQTT] Processing program %d command\n", i);
      if (action == "start") {
        Serial.printf("[MQTT] Starting program %d\n", i);
        startProgram(i, "");
      }
      return;
    }
  };
  Serial.println("[MQTT] ⚠ No matching topic handler found");
}