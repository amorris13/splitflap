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
#include <WiFi.h>
#include <freertos/event_groups.h>

#include "../core/logger.h"
#include "display_task.h"

class WiFiManager {
public:
    WiFiManager(DisplayTask& display_task, Logger& logger);
    ~WiFiManager();

    bool connect();
    void waitForConnection();
    bool isConnected() const;

    void applyTimezone(const char* posix_tz);
    bool isTimeSynced() const;
    const char* getHostname() const;

private:
    void startServices();

    DisplayTask& display_task_;
    Logger& logger_;
    SemaphoreHandle_t mutex_;
    EventGroupHandle_t event_group_;
    bool sntp_started_ = false;
    bool mdns_started_ = false;
};
