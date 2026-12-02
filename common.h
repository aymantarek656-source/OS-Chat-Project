#pragma once
#include <string>
#include <vector>
#include <functional>
#include <ctime>
#include <cstdio>

struct ChatMessage {
    std::string sender;
    std::string text;
    std::string timestamp;
};

inline std::string getCurrentTimeStr() {
    time_t now = time(nullptr);
    struct tm tstruct;
    localtime_s(&tstruct, &now);
    char buf[16];
    snprintf(buf, sizeof(buf), "%02d:%02d:%02d", tstruct.tm_hour, tstruct.tm_min, tstruct.tm_sec);
    return std::string(buf);
}

using MessageCallback = std::function<void(const ChatMessage&)>;