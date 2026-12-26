/*
   Copyright 2021 Scott Bezek and the splitflap contributors

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

       http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.
*/
#if HTTP
#include "web_server_task.h"

#include <string>
#include <vector>

#include "../core/arduino_json.h"
#include "web_ui_html.h"

WebServerTask::WebServerTask(SplitflapTask& splitflap_task,
                             HTTPTask& http_task,
                             WiFiManager& wifi_manager,
                             Logger& logger,
                             const uint8_t task_core)
    : Task("WebServer", 8192, 1, task_core),
      splitflap_task_(splitflap_task),
      http_task_(http_task),
      wifi_manager_(wifi_manager),
      logger_(logger),
      server_(80) {}

void WebServerTask::addCorsHeaders() {
    server_.sendHeader("Access-Control-Allow-Origin", "*");
    server_.sendHeader("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS");
    server_.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

void WebServerTask::sendJson(int status_code, const JsonDocument& doc) {
    addCorsHeaders();
    size_t len = measureJson(doc);
    std::string body;
    body.resize(len);
    serializeJson(doc, &body[0], len + 1);
    server_.send(status_code, "application/json", body.c_str());
}

void WebServerTask::sendError(int status_code, const char* message) {
    StaticJsonDocument<256> doc;
    doc["ok"] = false;
    doc["error"] = message ? message : "Unknown error";
    sendJson(status_code, doc);
}

void WebServerTask::sendOk() {
    StaticJsonDocument<64> doc;
    doc["ok"] = true;
    sendJson(200, doc);
}

void WebServerTask::registerRoutes() {
    server_.on("/", HTTP_GET, [this]() { handleRoot(); });
    server_.on("/index.html", HTTP_GET, [this]() { handleRoot(); });

    server_.on("/api/status", HTTP_GET, [this]() { handleGetStatus(); });
    server_.on("/api/config", HTTP_GET, [this]() { handleGetConfig(); });
    server_.on("/api/config/display", HTTP_PUT, [this]() { handlePutDisplayConfig(); });
    server_.on("/api/config/reset", HTTP_POST, [this]() { handlePostResetConfig(); });

    server_.on("/api/providers", HTTP_PUT, [this]() { handlePutProviders(); });
    server_.on("/api/providers/settings", HTTP_PUT, [this]() { handlePutProviderSettings(); });

    server_.on("/api/manual", HTTP_POST, [this]() { handlePostManual(); });
    server_.on("/api/manual", HTTP_DELETE, [this]() { handleDeleteManual(); });

    server_.on("/api/timed-messages", HTTP_GET, [this]() { handleGetTimedMessages(); });
    server_.on("/api/timed-messages", HTTP_POST, [this]() { handlePostTimedMessage(); });
    server_.on("/api/timed-messages", HTTP_PUT, [this]() { handlePutTimedMessage(); });
    server_.on("/api/timed-messages", HTTP_DELETE, [this]() { handleDeleteTimedMessage(); });
    server_.on("/api/timed-messages/import", HTTP_POST, [this]() { handleImportTimedMessages(); });

    server_.on("/api/hardware/reset", HTTP_POST, [this]() { handleHardwareReset(); });
    server_.on("/api/hardware/refresh", HTTP_POST, [this]() { handleHardwareRefresh(); });

    server_.onNotFound([this]() { handleNotFound(); });
}

void WebServerTask::handleRoot() {
    server_.sendHeader("Content-Encoding", "gzip");
    server_.sendHeader("Cache-Control", "no-cache");
    server_.send_P(200, "text/html", reinterpret_cast<const char*>(WEB_UI_HTML_GZ),
                   WEB_UI_HTML_GZ_LEN);
}

void WebServerTask::handleGetStatus() {
    DynamicJsonDocument doc(4096 + NUM_MODULES * 96);
    http_task_.writeStatusJson(doc);
    sendJson(200, doc);
}

void WebServerTask::handleGetConfig() {
    DynamicJsonDocument doc(8192);
    http_task_.writeConfigJson(doc);
    sendJson(200, doc);
}

void WebServerTask::handlePutDisplayConfig() {
    if (!server_.hasArg("plain")) {
        sendError(400, "Missing JSON body");
        return;
    }
    DynamicJsonDocument doc(1024);
    DeserializationError err = deserializeJson(doc, server_.arg("plain"));
    if (err) {
        sendError(400, err.c_str());
        return;
    }
    std::string error_out;
    if (!http_task_.updateDisplaySettings(doc.as<JsonObjectConst>(), error_out)) {
        sendError(400, error_out.c_str());
        return;
    }
    sendOk();
}

void WebServerTask::handlePostResetConfig() {
    std::string error_out;
    if (!http_task_.resetConfigToDefaults(error_out)) {
        sendError(500, error_out.c_str());
        return;
    }
    sendOk();
}

void WebServerTask::handlePutProviders() {
    if (!server_.hasArg("plain")) {
        sendError(400, "Missing JSON body");
        return;
    }
    DynamicJsonDocument doc(4096);
    DeserializationError err = deserializeJson(doc, server_.arg("plain"));
    if (err) {
        sendError(400, err.c_str());
        return;
    }
    std::string error_out;
    if (!http_task_.updateProviders(doc.as<JsonObjectConst>(), error_out)) {
        sendError(400, error_out.c_str());
        return;
    }
    sendOk();
}

void WebServerTask::handlePutProviderSettings() {
    if (!server_.hasArg("id")) {
        sendError(400, "Missing query parameter 'id'");
        return;
    }
    if (!server_.hasArg("plain")) {
        sendError(400, "Missing JSON body");
        return;
    }
    DynamicJsonDocument doc(2048);
    DeserializationError err = deserializeJson(doc, server_.arg("plain"));
    if (err) {
        sendError(400, err.c_str());
        return;
    }
    std::string id = server_.arg("id").c_str();
    std::string error_out;
    if (!http_task_.updateProviderSettings(id, doc.as<JsonObjectConst>(), error_out)) {
        sendError(400, error_out.c_str());
        return;
    }
    sendOk();
}

void WebServerTask::handlePostManual() {
    if (!server_.hasArg("plain")) {
        sendError(400, "Missing JSON body");
        return;
    }
    DynamicJsonDocument doc(2048);
    DeserializationError err = deserializeJson(doc, server_.arg("plain"));
    if (err) {
        sendError(400, err.c_str());
        return;
    }

    std::vector<std::string> messages;
    if (doc.containsKey("messages") && doc["messages"].is<JsonArrayConst>()) {
        for (JsonVariantConst v : doc["messages"].as<JsonArrayConst>()) {
            const char* s = v.as<const char*>();
            if (s && s[0] != '\0') {
                messages.emplace_back(s);
            }
        }
    } else if (doc.containsKey("message")) {
        const char* s = doc["message"].as<const char*>();
        if (s && s[0] != '\0') {
            messages.emplace_back(s);
        }
    }

    uint32_t duration_seconds = doc["duration_seconds"] | 0;
    std::string error_out;
    if (!http_task_.setManualOverride(messages, duration_seconds, error_out)) {
        sendError(400, error_out.c_str());
        return;
    }
    sendOk();
}

void WebServerTask::handleDeleteManual() {
    http_task_.clearManualOverride();
    sendOk();
}

void WebServerTask::handleGetTimedMessages() {
    // Snapshot quickly under lock, then stream outside lock to avoid big heap allocations
    std::vector<TimedMessage> items = http_task_.snapshotTimedMessages();

    addCorsHeaders();
    server_.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server_.send(200, "application/json", "");
    server_.sendContent("{\"messages\":[");

    char buf[512];
    for (size_t i = 0; i < items.size(); i++) {
        if (i > 0) {
            server_.sendContent(",");
        }
        StaticJsonDocument<512> item_doc;
        TimedMessageStore::serializeTimedMessage(items[i], item_doc.to<JsonObject>());
        size_t len = serializeJson(item_doc, buf, sizeof(buf));
        if (len > 0 && len < sizeof(buf)) {
            server_.sendContent(buf);
        }
    }
    server_.sendContent("]}");
    server_.sendContent("");
}

void WebServerTask::handlePostTimedMessage() {
    if (!server_.hasArg("plain")) {
        sendError(400, "Missing JSON body");
        return;
    }
    StaticJsonDocument<1024> doc;
    DeserializationError err = deserializeJson(doc, server_.arg("plain"));
    if (err) {
        sendError(400, err.c_str());
        return;
    }
    TimedMessage msg;
    std::string error_out;
    if (!TimedMessageStore::deserializeTimedMessage(doc.as<JsonObjectConst>(), msg, error_out,
                                                    false)) {
        sendError(400, error_out.c_str());
        return;
    }
    uint32_t new_id = 0;
    if (!http_task_.addTimedMessage(msg, new_id, error_out)) {
        sendError(400, error_out.c_str());
        return;
    }
    StaticJsonDocument<128> resp;
    resp["ok"] = true;
    resp["id"] = new_id;
    sendJson(201, resp);
}

void WebServerTask::handlePutTimedMessage() {
    if (!server_.hasArg("plain")) {
        sendError(400, "Missing JSON body");
        return;
    }
    StaticJsonDocument<1024> doc;
    DeserializationError err = deserializeJson(doc, server_.arg("plain"));
    if (err) {
        sendError(400, err.c_str());
        return;
    }
    TimedMessage msg;
    std::string error_out;
    if (!TimedMessageStore::deserializeTimedMessage(doc.as<JsonObjectConst>(), msg, error_out,
                                                    true)) {
        sendError(400, error_out.c_str());
        return;
    }
    if (!http_task_.updateTimedMessage(msg, error_out)) {
        sendError(404, error_out.c_str());
        return;
    }
    sendOk();
}

void WebServerTask::handleDeleteTimedMessage() {
    if (server_.hasArg("all") && server_.arg("all") == "true") {
        http_task_.deleteAllTimedMessages();
        sendOk();
        return;
    }
    if (server_.hasArg("expired") && server_.arg("expired") == "true") {
        size_t removed = http_task_.deleteExpiredTimedMessages();
        StaticJsonDocument<128> resp;
        resp["ok"] = true;
        resp["removed"] = removed;
        sendJson(200, resp);
        return;
    }
    if (!server_.hasArg("id")) {
        sendError(400, "Specify id, expired=true, or all=true");
        return;
    }
    uint32_t id = static_cast<uint32_t>(server_.arg("id").toInt());
    if (id == 0 || !http_task_.deleteTimedMessage(id)) {
        sendError(404, "Scheduled message not found");
        return;
    }
    sendOk();
}

void WebServerTask::handleImportTimedMessages() {
    if (!server_.hasArg("plain")) {
        sendError(400, "Missing JSON body");
        return;
    }
    DynamicJsonDocument doc(8192);
    DeserializationError err = deserializeJson(doc, server_.arg("plain"));
    if (err) {
        sendError(400, err.c_str());
        return;
    }
    bool replace = doc["replace"] | false;
    JsonArrayConst arr = doc["messages"].as<JsonArrayConst>();
    if (arr.isNull()) {
        sendError(400, "Missing 'messages' array");
        return;
    }

    std::vector<TimedMessage> batch;
    batch.reserve(arr.size());
    for (JsonVariantConst item : arr) {
        JsonObjectConst obj = item.as<JsonObjectConst>();
        if (obj.isNull()) {
            continue;
        }
        TimedMessage msg;
        std::string item_err;
        if (TimedMessageStore::deserializeTimedMessage(obj, msg, item_err, false)) {
            batch.push_back(msg);
        }
    }

    size_t imported = 0;
    std::string error_out;
    if (!http_task_.importTimedMessages(batch, replace, imported, error_out)) {
        sendError(500, error_out.c_str());
        return;
    }

    StaticJsonDocument<256> resp;
    resp["ok"] = true;
    resp["imported"] = imported;
    if (!error_out.empty()) {
        resp["warning"] = error_out.c_str();
    }
    sendJson(200, resp);
}

void WebServerTask::handleHardwareReset() {
    http_task_.triggerRehome();
    sendOk();
}

void WebServerTask::handleHardwareRefresh() {
    http_task_.requestRefresh();
    sendOk();
}

void WebServerTask::handleNotFound() {
    if (server_.method() == HTTP_OPTIONS) {
        addCorsHeaders();
        server_.send(204);
        return;
    }
    String uri = server_.uri();
    if (uri.startsWith("/api/")) {
        sendError(404, "Endpoint not found");
        return;
    }
    server_.sendHeader("Location", "/");
    server_.send(302, "text/plain", "Redirecting to /");
}

void WebServerTask::run() {
    wifi_manager_.waitForConnection();
    registerRoutes();
    server_.begin();

    char buf[128];
    snprintf(buf, sizeof(buf), "Web UI started: http://%s.local (http://%s)",
             wifi_manager_.getHostname(), WiFi.localIP().toString().c_str());
    logger_.log(buf);

    while (1) {
        server_.handleClient();
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}
#endif
