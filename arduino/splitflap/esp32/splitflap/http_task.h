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

#include <string>
#include <vector>

#include "../core/arduino_json.h"
#include "../core/logger.h"
#include "../core/splitflap_task.h"
#include "../core/task.h"

#include "clock_provider.h"
#include "config_store.h"
#include "display_scheduler.h"
#include "display_task.h"
#include "flight_data_provider.h"
#include "manual_message_provider.h"
#include "santa_tracker_provider.h"
#include "spiffs_storage.h"
#include "timed_message_provider.h"
#include "timed_message_store.h"
#include "wifi_manager.h"

class HTTPTask : public Task<HTTPTask> {
    friend class Task<HTTPTask>;  // Allow base Task to invoke protected run()

public:
    HTTPTask(SplitflapTask& splitflap_task,
             DisplayTask& display_task,
             WiFiManager& wifi_manager,
             Logger& logger,
             const uint8_t task_core);
    ~HTTPTask();

    // Mounts SPIFFS, registers providers, loads saved config/schedules, and applies TZ.
    // Must be called in setup() before launching HTTPTask and WebServerTask.
    void init();

    // Thread-safe API used by WebServerTask
    void writeStatusJson(JsonDocument& out);
    void writeConfigJson(JsonDocument& out);

    bool updateDisplaySettings(JsonObjectConst in, std::string& error_out);
    bool updateProviders(JsonObjectConst in, std::string& error_out);
    bool updateProviderSettings(const std::string& id,
                                JsonObjectConst in,
                                std::string& error_out);
    bool resetConfigToDefaults(std::string& error_out);

    bool setManualOverride(const std::vector<std::string>& messages,
                           uint32_t duration_seconds,
                           std::string& error_out);
    void clearManualOverride();

    std::vector<TimedMessage> snapshotTimedMessages();
    bool addTimedMessage(const TimedMessage& msg, uint32_t& out_id, std::string& error_out);
    bool updateTimedMessage(const TimedMessage& msg, std::string& error_out);
    bool deleteTimedMessage(uint32_t id);
    size_t deleteExpiredTimedMessages();
    void deleteAllTimedMessages();
    bool importTimedMessages(const std::vector<TimedMessage>& msgs,
                             bool replace,
                             size_t& imported_count,
                             std::string& error_out);

    void requestRefresh();
    void triggerRehome();

protected:
    void run();

private:
    void notifyWake(bool force_poll, bool force_redraw);
    void updateTftStatus(const SchedulerSnapshot& snap);

    SplitflapTask& splitflap_task_;
    DisplayTask& display_task_;
    WiFiManager& wifi_manager_;
    Logger& logger_;

    SemaphoreHandle_t config_mutex_;
    bool initialized_ = false;
    bool force_poll_ = false;
    bool force_redraw_ = false;
    uint32_t last_tft_update_ms_ = 0;

    SpiffsStorage storage_;
    TimedMessageStore timed_store_;
    DisplayScheduler scheduler_;

    ManualMessageProvider manual_provider_;
    TimedMessageProvider timed_provider_;
    SantaTrackerProvider santa_provider_;
    FlightDataProvider flight_provider_;
    ClockProvider clock_provider_;
};
