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
#pragma once

#include <Arduino.h>
#include <WebServer.h>

#include "../core/logger.h"
#include "../core/splitflap_task.h"
#include "../core/task.h"
#include "http_task.h"
#include "wifi_manager.h"

class WebServerTask : public Task<WebServerTask> {
    friend class Task<WebServerTask>;  // Allow base Task to invoke protected run()

public:
    WebServerTask(SplitflapTask& splitflap_task,
                  HTTPTask& http_task,
                  WiFiManager& wifi_manager,
                  Logger& logger,
                  const uint8_t task_core);

protected:
    void run();

private:
    void registerRoutes();
    void sendJson(int status_code, const JsonDocument& doc);
    void sendError(int status_code, const char* message);
    void sendOk();
    void addCorsHeaders();

    void handleRoot();
    void handleGetStatus();
    void handleGetConfig();
    void handlePutDisplayConfig();
    void handlePostResetConfig();
    void handlePutProviders();
    void handlePutProviderSettings();
    void handlePostManual();
    void handleDeleteManual();
    void handleGetTimedMessages();
    void handlePostTimedMessage();
    void handlePutTimedMessage();
    void handleDeleteTimedMessage();
    void handleImportTimedMessages();
    void handleHardwareReset();
    void handleHardwareRefresh();
    void handleNotFound();

    SplitflapTask& splitflap_task_;
    HTTPTask& http_task_;
    WiFiManager& wifi_manager_;
    Logger& logger_;
    WebServer server_;
};
