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
#include "wifi_manager.h"
#include "secrets.h"

#include <ESPmDNS.h>
#include <lwip/apps/sntp.h>
#include <stdlib.h>
#include <time.h>

#include "../core/semaphore_guard.h"

#ifndef HOSTNAME
#define HOSTNAME "splitflap"
#endif

// How long to wait for a WiFi connection before trying the next network
#define WIFI_TIMEOUT_MILLIS 15000

// Bound initial NTP sync wait so the local web UI stays reachable on offline LANs
#define NTP_INITIAL_WAIT_MILLIS 15000

#define MIN_VALID_EPOCH 1625099485
#define WIFI_CONNECTED_BIT BIT0

WiFiManager::WiFiManager(DisplayTask& display_task, Logger& logger)
    : display_task_(display_task),
      logger_(logger),
      mutex_(xSemaphoreCreateMutex()),
      event_group_(xEventGroupCreate()) {
    assert(mutex_ != NULL);
    assert(event_group_ != NULL);
}

WiFiManager::~WiFiManager() {
    if (mutex_ != NULL) {
        vSemaphoreDelete(mutex_);
    }
    if (event_group_ != NULL) {
        vEventGroupDelete(event_group_);
    }
}

const char* WiFiManager::getHostname() const {
    return HOSTNAME;
}

bool WiFiManager::isConnected() const {
    return WiFi.status() == WL_CONNECTED;
}

bool WiFiManager::isTimeSynced() const {
    time_t now = 0;
    time(&now);
    return now >= MIN_VALID_EPOCH;
}

void WiFiManager::applyTimezone(const char* posix_tz) {
    if (!posix_tz || posix_tz[0] == '\0') {
        return;
    }
    setenv("TZ", posix_tz, 1);
    tzset();
}

void WiFiManager::waitForConnection() {
    if (WiFi.status() == WL_CONNECTED) {
        return;
    }
    xEventGroupWaitBits(event_group_, WIFI_CONNECTED_BIT, pdFALSE, pdTRUE, portMAX_DELAY);
}

void WiFiManager::startServices() {
    char buf[256];

    if (!mdns_started_) {
        if (MDNS.begin(HOSTNAME)) {
            MDNS.addService("http", "tcp", 80);
            mdns_started_ = true;
            snprintf(buf, sizeof(buf), "mDNS started: http://%s.local", HOSTNAME);
            logger_.log(buf);
        } else {
            logger_.log("Warning: failed to start mDNS responder");
        }
    }

    if (!sntp_started_) {
        sntp_setoperatingmode(SNTP_OPMODE_POLL);
        sntp_setservername(0, const_cast<char*>("pool.ntp.org"));
        sntp_setservername(1, const_cast<char*>("time.nist.gov"));
        sntp_setservername(2, const_cast<char*>("time.google.com"));
        sntp_init();
        sntp_started_ = true;

        log_d("Waiting for NTP time sync (up to 15s)...");
        display_task_.setMessage(1, "Syncing NTP time...");
        unsigned long start = millis();
        while (!isTimeSynced() && (millis() - start < NTP_INITIAL_WAIT_MILLIS)) {
            delay(500);
        }

        if (isTimeSynced()) {
            time_t now = 0;
            time(&now);
            struct tm lt;
            localtime_r(&now, &lt);
            strftime(buf, sizeof(buf), "Got time: %Y-%m-%d %H:%M:%S", &lt);
            logger_.log(buf);
        } else {
            logger_.log("NTP sync timed out; continuing in background");
        }
    }
}

bool WiFiManager::connect() {
    SemaphoreGuard lock(mutex_);

    if (WiFi.status() == WL_CONNECTED) {
        startServices();
        xEventGroupSetBits(event_group_, WIFI_CONNECTED_BIT);
        return true;
    }

    char buf[256];
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(HOSTNAME);
    WiFi.setAutoReconnect(true);
    WiFi.setSleep(false);

    for (const auto& config : wifi_configs) {
        log_d("Trying to connect to %s", config.ssid);
        display_task_.setMessage(1, "Connecting to " + String(config.ssid));
        WiFi.begin(config.ssid, config.password);

        unsigned long start = millis();
        while (WiFi.status() != WL_CONNECTED) {
            if (millis() - start > WIFI_TIMEOUT_MILLIS) {
                log_d("Connection timed out.");
                break;
            }
            delay(500);
            log_d("Waiting for connection...");
        }

        if (WiFi.status() == WL_CONNECTED) {
            snprintf(buf, sizeof(buf), "Connected to %s (%s)", config.ssid,
                     WiFi.localIP().toString().c_str());
            logger_.log(buf);
            display_task_.setMessage(1, String("Wifi: ") + config.ssid + " " +
                                            WiFi.localIP().toString());
            startServices();
            xEventGroupSetBits(event_group_, WIFI_CONNECTED_BIT);
            return true;
        }
    }

    logger_.log("Could not connect to any WiFi network.");
    display_task_.setMessage(1, "No WiFi connection.");
    return false;
}
