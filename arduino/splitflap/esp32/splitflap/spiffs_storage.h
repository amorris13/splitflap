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

#if HTTP
#include <FS.h>
#include <SPIFFS.h>

#include <string>

#include "provider_types.h"

class SpiffsStorage : public StorageIO {
public:
    bool begin() {
        mounted_ = SPIFFS.begin(true);
        return mounted_;
    }

    bool isMounted() const { return mounted_; }

    bool readFile(const char* path, std::string& out, bool* exists = nullptr) override {
        out.clear();
        if (!mounted_) {
            if (exists) {
                *exists = false;
            }
            return false;
        }
        if (!SPIFFS.exists(path)) {
            if (exists) {
                *exists = false;
            }
            return false;
        }
        if (exists) {
            *exists = true;
        }
        File file = SPIFFS.open(path, FILE_READ);
        if (!file || file.isDirectory()) {
            return false;
        }
        size_t size = file.size();
        out.reserve(size);
        char buf[256];
        while (file.available()) {
            size_t n = file.readBytes(buf, sizeof(buf));
            if (n == 0) {
                break;
            }
            out.append(buf, n);
        }
        file.close();
        return true;
    }

    bool writeFileAtomic(const char* path, const std::string& data) override {
        if (!mounted_) {
            return false;
        }
        std::string tmp_path = std::string(path) + ".tmp";
        if (SPIFFS.exists(tmp_path.c_str())) {
            SPIFFS.remove(tmp_path.c_str());
        }
        File file = SPIFFS.open(tmp_path.c_str(), FILE_WRITE);
        if (!file) {
            return false;
        }
        size_t written = file.write(reinterpret_cast<const uint8_t*>(data.data()), data.size());
        file.flush();
        file.close();
        if (written != data.size()) {
            SPIFFS.remove(tmp_path.c_str());
            return false;
        }
        if (SPIFFS.exists(path)) {
            SPIFFS.remove(path);
        }
        if (!SPIFFS.rename(tmp_path.c_str(), path)) {
            return false;
        }
        return true;
    }

    bool forEachLine(const char* path,
                     const std::function<bool(const std::string&)>& cb,
                     bool* exists = nullptr) override {
        if (!mounted_) {
            if (exists) {
                *exists = false;
            }
            return false;
        }
        if (!SPIFFS.exists(path)) {
            if (exists) {
                *exists = false;
            }
            return false;
        }
        if (exists) {
            *exists = true;
        }
        File file = SPIFFS.open(path, FILE_READ);
        if (!file || file.isDirectory()) {
            return false;
        }
        std::string line;
        line.reserve(128);
        while (file.available()) {
            int c = file.read();
            if (c < 0) {
                break;
            }
            if (c == '\r') {
                continue;
            }
            if (c == '\n') {
                if (!cb(line)) {
                    file.close();
                    return true;
                }
                line.clear();
            } else {
                if (line.size() < 600) {
                    line.push_back(static_cast<char>(c));
                }
            }
        }
        if (!line.empty()) {
            cb(line);
        }
        file.close();
        return true;
    }

    bool writeLinesAtomic(
        const char* path,
        const std::function<bool(const std::function<bool(const std::string&)>&)>& producer)
        override {
        if (!mounted_) {
            return false;
        }
        std::string tmp_path = std::string(path) + ".tmp";
        if (SPIFFS.exists(tmp_path.c_str())) {
            SPIFFS.remove(tmp_path.c_str());
        }
        File file = SPIFFS.open(tmp_path.c_str(), FILE_WRITE);
        if (!file) {
            return false;
        }
        bool io_ok = true;
        auto emit = [&file, &io_ok](const std::string& line) -> bool {
            size_t n1 = file.write(reinterpret_cast<const uint8_t*>(line.data()), line.size());
            size_t n2 = file.write('\n');
            if (n1 != line.size() || n2 != 1) {
                io_ok = false;
                return false;
            }
            return true;
        };
        bool prod_ok = producer(emit);
        file.flush();
        file.close();
        if (!prod_ok || !io_ok) {
            SPIFFS.remove(tmp_path.c_str());
            return false;
        }
        if (SPIFFS.exists(path)) {
            SPIFFS.remove(path);
        }
        return SPIFFS.rename(tmp_path.c_str(), path);
    }

private:
    bool mounted_ = false;
};
#endif
