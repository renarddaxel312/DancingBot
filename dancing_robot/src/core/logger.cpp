#include "core/logger.hpp"

#include <cstdio>
#include <cstring>

namespace dancing {
namespace {

bool containsSecret(const char* message) {
    if (message == nullptr) {
        return false;
    }
    static const char* kMarkers[] = {
        "refresh_token",
        "refreshToken",
        "access_token",
        "Bearer ",
        "bearer ",
        "password=",
        "password:",
    };
    for (const char* marker : kMarkers) {
        if (std::strstr(message, marker) != nullptr) {
            return true;
        }
    }
    return false;
}

}  // namespace

const char* logLevelName(LogLevel level) {
    switch (level) {
        case LogLevel::Error:
            return "E";
        case LogLevel::Warn:
            return "W";
        case LogLevel::Info:
            return "I";
        case LogLevel::Debug:
            return "D";
    }
    return "?";
}

void Logger::log(LogLevel level, const char* tag, const char* message) {
    if (sink_ == nullptr || static_cast<uint8_t>(level) > static_cast<uint8_t>(level_)) {
        return;
    }
    const char* safe = containsSecret(message) ? "[secret masque]" : message;
    sink_->write(level, tag != nullptr ? tag : "-", safe != nullptr ? safe : "");
}

void Logger::logv(LogLevel level, const char* tag, const char* fmt, va_list args) {
    char buffer[192];
    if (fmt == nullptr) {
        log(level, tag, "");
        return;
    }
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    buffer[sizeof(buffer) - 1] = '\0';
    log(level, tag, buffer);
}

void Logger::logf(LogLevel level, const char* tag, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    logv(level, tag, fmt, args);
    va_end(args);
}

void Logger::infof(const char* tag, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    logv(LogLevel::Info, tag, fmt, args);
    va_end(args);
}

void Logger::warnf(const char* tag, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    logv(LogLevel::Warn, tag, fmt, args);
    va_end(args);
}

void Logger::errorf(const char* tag, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    logv(LogLevel::Error, tag, fmt, args);
    va_end(args);
}

}  // namespace dancing
