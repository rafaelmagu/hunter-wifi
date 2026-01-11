/**
 * First version: July 2020 - Eloi Codina Torras
 */
#include "LittleFS.h"
#include <ArduinoJson.h>
#include <ESP8266mDNS.h>

#include <mqtt.h>
#include <web_server.h>
#include <wifi.h>

AsyncWebServer server = AsyncWebServer(80);
bool wifiDisconnected = false;
bool enableMQTT = true;
MQTT MqttSettings;
MQTT from_wifi_manager;

void setup() {
  Serial.begin(SERIAL_SPEED);
  // WiFi.mode(WIFI_STA);
  Serial.println("mounting FS...");
  if (LittleFS.begin()) {
    Serial.println("mounted file system");
    if (LittleFS.exists("/config.json")) {
      // file exists, reading and loading
      Serial.println("reading config file");
      File configFile = LittleFS.open("/config.json", "r");
      if (configFile) {
        Serial.println("opened config file");
        DynamicJsonDocument doc(1024);
        DeserializationError error = deserializeJson(doc, configFile);
        serializeJson(doc, Serial);
        if (error) {
          Serial.print(F("\ndeserializeJson() failed: "));
          Serial.println(error.c_str());
          Serial.println("failed to load json config");
        } else {
          Serial.println("\njson successfully parsed");
          MqttSettings.server = doc["mqtt_server"].as<String>();
          MqttSettings.port = doc["mqtt_port"] | 1883; // Default to 1883 if missing
          MqttSettings.username = doc["mqtt_username"].as<String>();
          MqttSettings.password = doc["mqtt_password"].as<String>();
          
          // Handle enable flag: if server is set, default to enabled
          if (doc.containsKey("mqtt_enable")) {
            bool enableFromFile = doc["mqtt_enable"].as<bool>();
            // If server is set but enable is false, that's valid (user disabled it)
            // But if server is empty and enable is false, that's also valid (not configured)
            MqttSettings.enable = enableFromFile;
          } else {
            // If key is missing, default to true if server is set
            MqttSettings.enable = (MqttSettings.server.length() > 0);
            if (MqttSettings.server.length() > 0) {
              Serial.println("[Config] mqtt_enable not found in config, defaulting to enabled (server is set)");
            }
          }
          
          // If server is empty, ensure enable is false
          if (MqttSettings.server.length() == 0 && MqttSettings.enable) {
            Serial.println("[Config] Warning: server is empty but enable=true, setting enable=false");
            MqttSettings.enable = false;
          }
          
          Serial.printf("[Config] Loaded from file: server='%s', port=%d, enable=%d\n",
                        MqttSettings.server.c_str(), MqttSettings.port, MqttSettings.enable);
        }
      }
    }
  } else {
    Serial.println("failed to mount FS");
  }
  // this is here just to make sure that if wifimanager is
  // skipped when config is saved, MQTT still works, otherwise empty data would
  // override what we learned from config file saved on disk
  from_wifi_manager = setup_wifi();
  Serial.printf("[Config] WiFi manager returned: server='%s', enable=%d\n", 
                from_wifi_manager.server.c_str(), from_wifi_manager.enable);
  Serial.printf("[Config] Config file had: server='%s', enable=%d\n", 
                MqttSettings.server.c_str(), MqttSettings.enable);
  
  if (from_wifi_manager.server != "") {
    // WiFi manager provided new values (user configured via portal)
    MqttSettings = from_wifi_manager;
    Serial.println("[Config] Using WiFi manager values");
  } else {
    // WiFi manager returned empty (WiFi already configured, no portal shown)
    // Keep config file values
    Serial.println("[Config] WiFi manager empty, keeping config file values");
  }
  setup_WebServer();
  if (shouldSaveConfig) {
    Serial.println("saving config");
    DynamicJsonDocument doc(1024);
    doc["mqtt_server"] = MqttSettings.server;
    doc["mqtt_port"] = MqttSettings.port;
    doc["mqtt_username"] = MqttSettings.username;
    doc["mqtt_password"] = MqttSettings.password;
    doc["mqtt_enable"] = MqttSettings.enable;
    File configFile = LittleFS.open("/config.json", "w");
    if (!configFile) {
      Serial.println("failed to open config file for writing");
    }
    serializeJson(doc, Serial);
    serializeJsonPretty(doc, configFile);
    configFile.close();
    // end save
  }
  Serial.print("\nIP address: ");
  Serial.println(WiFi.localIP());
  
  if (MqttSettings.enable) {
    Serial.println("\n[MQTT] MQTT is enabled");
    Serial.printf("[MQTT] Server: %s:%d\n", MqttSettings.server.c_str(), MqttSettings.port);
    if (MqttSettings.username.length() > 0) {
      Serial.printf("[MQTT] Username: %s\n", MqttSettings.username.c_str());
      Serial.println("[MQTT] Password: (set)");
    } else {
      Serial.println("[MQTT] Authentication: Anonymous (no username/password)");
    }
    client.setServer(MqttSettings.server.c_str(), MqttSettings.port);
    client.setCallback(mqtt_callback);
    Serial.println("[MQTT] MQTT client configured, will attempt connection in loop()");
  } else {
    Serial.println("\n[MQTT] MQTT is disabled");
  }
  
  Serial.printf("Ready! Open http://%s.local in your browser\n", HOSTNAME);
}

void loop() {
  if (MqttSettings.enable) {
    static unsigned long lastConnectAttempt = 0;
    static int retryCount = 0;
    static bool wasDisconnected = false;
    const unsigned long retryInterval = 5000; // 5 seconds
    
    if (!client.connected()) {
      unsigned long now = millis();
      if (now - lastConnectAttempt >= retryInterval || lastConnectAttempt == 0) {
        lastConnectAttempt = now;
        retryCount++;
        if (retryCount == 1) {
          Serial.println("[MQTT] Connection lost. Starting reconnection attempts...");
          wasDisconnected = true;
        }
        Serial.printf("[MQTT] Retry attempt #%d\n", retryCount);
        mqtt_connect(MqttSettings.username.c_str(), MqttSettings.password.c_str());
        
        if (retryCount >= 50) {
          Serial.println("[MQTT] ✗ Too many connection failures, restarting ESP...");
          ESP.restart();
        }
      }
    } else {
      // Reset retry count on successful connection
      if (retryCount > 0 || wasDisconnected) {
        if (wasDisconnected) {
          Serial.println("[MQTT] ✓ Connection restored!");
          wasDisconnected = false;
        }
        retryCount = 0; // Reset retry count
        lastConnectAttempt = 0; // Reset timer
      }
    }
    client.loop();
  }
  // wifiDisconnected = checkWifiConnection(wifiDisconnected);
  MDNS.update();
  // timer.run();
}