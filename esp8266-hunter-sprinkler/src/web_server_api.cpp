/**
 * This file includes all the functions that are called by the webserver to
 * serve API paths. It makes it easier to control the actions to be performed to
 * the Hunter Irrigation System.
 *
 * First version: July 2020 - Eloi Codina Torras
 */
#include "LittleFS.h"
#include <ArduinoJson.h>
#include <Schedule.h>

#include <mqtt.h>
#include <web_server_api.h>
#include <web_server_scheduled.h>

extern MQTT MqttSettings;
extern PubSubClient client;

/**
 * Extract the latest parameter on the URL given the request and the base path.
 * It has to be done with this "hack" as REGEX doesnt't work properly on the
 * ESP8266 currently.
 *
 * Example:
 * AsyncWebServerRequest request </api/start/zone/3>
 * int id = getIdFromURL(request, "/api/start/zone/");
 * Serial.println(id);
 *  --> 3
 *
 * @param request request made by the client
 * @param root base path of the URL.
 */
int getIdFromURL(AsyncWebServerRequest *request, String root) {
  String string_id = request->url();
  string_id.replace(root, "");
  int id = string_id.toInt();
  return id;
}

/**
 * Function to be called when the client makes a request to
 * /api/start/zone
 * It checks that all the parameters have been passed and schedules a function
 * to be run at the next loop to start the zone with the HunterRoam library.
 *
 * @param request request made by the client
 */
void startZoneRequest(AsyncWebServerRequest *request) {
  if (!(request->hasParam("time"))) {
    request->send_P(400, "text/plain", "Please include parameter 'time'.");
  } else {
    byte num = getIdFromURL(request, "/api/start/zone/");
    byte time = request->getParam("time")->value().toInt();

    String result;
    String toReturn;
    if (!(request->hasParam("result"))) {
      result = "";
      toReturn = "\"As you have not specified a 'result' argument, the result "
                 "of the operation can't be send to you.\"";
    } else {
      result = (String)request->getParam("result")->value();
      toReturn = "\"After the action, the result will be sent to the webhook "
                 "url you have specified.\"";
    }

    schedule_function([num, time, result]() { startZone(num, time, result); });

    request->send_P(200, "application/json",
                    ((String) "{\"status\": \"Request received and processed "
                              "correctly.\"," +
                     (String) "\"result\": " + toReturn + "}")
                        .c_str());
  }
}

/**
 * Function to be called when the client makes a request to
 * /api/start/program
 * It checks that all the parameters have been passed and schedules a function
 * to be run at the next loop to start the program with the HunterRoam library.
 *
 * @param request request made by the client
 */
void startProgramRequest(AsyncWebServerRequest *request) {

  String result;
  String toReturn;
  if (!(request->hasParam("result"))) {
    result = "";
    toReturn = "\"As you have not specified a 'result' argument, the result of "
               "the operation can't be send to you.\"";
  } else {
    result = request->getParam("result")->value();
    toReturn = "\"After the action, the result will be sent to the webhook url "
               "you have specified.\"";
  }

  byte num = getIdFromURL(request, "/api/start/program/");
  schedule_function([num, result]() { startProgram(num, result); });

  request->send_P(
      200, "application/json",
      ((String) "{\"status\": \"Request received and processed correctly.\"," +
       (String) "\"result\": " + toReturn + "}")
          .c_str());
}

/**
 * Function to be called when the client makes a request to
 * /api/stop/zone
 * It checks that all the parameters have been passed and schedules a function
 * to be run at the next loop to stop the zone with the HunterRoam library.
 *
 * @param request request made by the client
 */
void stopZoneRequest(AsyncWebServerRequest *request) {

  String result;
  String toReturn;
  if (!(request->hasParam("result"))) {
    result = "";
    toReturn = "\"As you have not specified a 'result' argument, the result of "
               "the operation can't be send to you.\"";
  } else {
    result = request->getParam("result")->value();
    toReturn = "\"After the action, the result will be sent to the webhook url "
               "you have specified.\"";
  }

  byte num = getIdFromURL(request, "/api/stop/zone/");
  schedule_function([num, result]() { stopZone(num, result); });

  request->send_P(
      200, "application/json",
      ((String) "{\"status\": \"Request received and processed correctly.\"," +
       (String) "\"result\": " + toReturn + "}")
          .c_str());
}

/**
 * Function to update MQTT configuration via API
 * POST /api/config/mqtt
 * Parameters: server, port, username, password, enable (optional)
 * 
 * @param request request made by the client
 */
void updateMqttConfig(AsyncWebServerRequest *request) {
  // Check if required parameters are present
  if (!request->hasParam("server", true)) {
    request->send(400, "application/json", "{\"error\": \"Missing required parameter: server\"}");
    return;
  }

  // Update MQTT settings from request parameters
  if (request->hasParam("server", true)) {
    MqttSettings.server = request->getParam("server", true)->value();
  }
  if (request->hasParam("port", true)) {
    String portStr = request->getParam("port", true)->value();
    MqttSettings.port = portStr.toInt();
  } else {
    MqttSettings.port = 1883; // Default port
  }
  if (request->hasParam("username", true)) {
    MqttSettings.username = request->getParam("username", true)->value();
  } else {
    MqttSettings.username = "";
  }
  if (request->hasParam("password", true)) {
    MqttSettings.password = request->getParam("password", true)->value();
  } else {
    MqttSettings.password = "";
  }
  // Handle enable flag: if server is provided, default to enabled unless explicitly disabled
  if (request->hasParam("enable", true)) {
    String enableStr = request->getParam("enable", true)->value();
    MqttSettings.enable = (enableStr == "1" || enableStr == "true");
  } else {
    // If enable not specified but server is provided, default to enabled
    if (MqttSettings.server.length() > 0) {
      MqttSettings.enable = true;
      Serial.println("[MQTT] Enable flag not specified, defaulting to enabled (server provided)");
    }
    // Otherwise keep current value
  }

  // Save configuration to filesystem
  if (LittleFS.begin()) {
    DynamicJsonDocument doc(1024);
    doc["mqtt_server"] = MqttSettings.server;
    doc["mqtt_port"] = MqttSettings.port;
    doc["mqtt_username"] = MqttSettings.username;
    doc["mqtt_password"] = MqttSettings.password;
    doc["mqtt_enable"] = MqttSettings.enable;
    
    File configFile = LittleFS.open("/config.json", "w");
    if (!configFile) {
      request->send(500, "application/json", "{\"error\": \"Failed to open config file for writing\"}");
      return;
    }
    
    serializeJsonPretty(doc, configFile);
    configFile.close();
    
    // Update MQTT client settings
    Serial.println("[MQTT] Configuration updated via API");
    Serial.printf("[MQTT] Server: %s:%d\n", MqttSettings.server.c_str(), MqttSettings.port);
    if (MqttSettings.username.length() > 0) {
      Serial.printf("[MQTT] Username: %s\n", MqttSettings.username.c_str());
      Serial.println("[MQTT] Password: (set)");
    } else {
      Serial.println("[MQTT] Authentication: Anonymous (no username/password)");
    }
    Serial.printf("[MQTT] Enabled: %s\n", MqttSettings.enable ? "yes" : "no");
    
    if (MqttSettings.enable) {
      client.setServer(MqttSettings.server.c_str(), MqttSettings.port);
      // Disconnect current connection if any
      if (client.connected()) {
        Serial.println("[MQTT] Disconnecting existing connection to apply new settings...");
        client.disconnect();
      }
      Serial.println("[MQTT] New server settings applied, will reconnect in loop()");
    } else {
      Serial.println("[MQTT] MQTT disabled, disconnecting if connected...");
      if (client.connected()) {
        client.disconnect();
      }
    }
    
    request->send(200, "application/json", 
      "{\"status\": \"MQTT configuration updated successfully\", "
      "\"server\": \"" + MqttSettings.server + "\", "
      "\"port\": " + String(MqttSettings.port) + ", "
      "\"enable\": " + String(MqttSettings.enable ? "true" : "false") + "}");
  } else {
    request->send(500, "application/json", "{\"error\": \"Failed to mount filesystem\"}");
  }
}

/**
 * Get MQTT connection status and topic information
 * GET /api/mqtt/status
 * 
 * @param request request made by the client
 */
void mqttStatus(AsyncWebServerRequest *request) {
  String response = "{";
  response += "\"enabled\": " + String(MqttSettings.enable ? "true" : "false") + ",";
  response += "\"connected\": " + String(client.connected() ? "true" : "false") + ",";
  response += "\"server\": \"" + MqttSettings.server + "\",";
  response += "\"port\": " + String(MqttSettings.port) + ",";
  response += "\"client_id\": \"" + String(HOSTNAME) + "\",";
  response += "\"topics\": {";
  response += "\"checkIn\": \"hunter/" + String(HOSTNAME) + "/checkIn\",";
  response += "\"result\": \"hunter/" + String(HOSTNAME) + "/result\",";
  response += "\"zone\": \"hunter/" + String(HOSTNAME) + "/zone/[1-48]\",";
  response += "\"program\": \"hunter/" + String(HOSTNAME) + "/program/[1-4]\"";
  response += "}";
  
  if (!client.connected() && MqttSettings.enable) {
    response += ",\"connection_state\": " + String(client.state());
    response += ",\"connection_state_name\": \"";
    switch (client.state()) {
      case -4: response += "MQTT_CONNECTION_TIMEOUT"; break;
      case -3: response += "MQTT_CONNECTION_LOST"; break;
      case -2: response += "MQTT_CONNECT_FAILED"; break;
      case -1: response += "MQTT_DISCONNECTED"; break;
      case 1: response += "MQTT_CONNECT_BAD_PROTOCOL"; break;
      case 2: response += "MQTT_CONNECT_BAD_CLIENT_ID"; break;
      case 3: response += "MQTT_CONNECT_UNAVAILABLE"; break;
      case 4: response += "MQTT_CONNECT_BAD_CREDENTIALS"; break;
      case 5: response += "MQTT_CONNECT_UNAUTHORIZED"; break;
      default: response += "UNKNOWN"; break;
    }
    response += "\"";
  }
  
  response += "}";
  
  request->send(200, "application/json", response);
}