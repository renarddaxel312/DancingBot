#pragma once

#include <cstdarg>
#include <cstdint>

namespace dancing {

enum class LogLevel : uint8_t {
    Error = 0,
    Warn = 1,
    Info = 2,
    Debug = 3,
};

class LogSink {
public:
    virtual ~LogSink() = default;
    virtual void write(LogLevel level, const char* tag, const char* message) = 0;
};

// Journal sans allocation. Les messages qui ressemblent à un secret sont
// remplacés avant d'atteindre la sortie.
class Logger {
public:
    void setSink(LogSink* sink) { sink_ = sink; }
    void setLevel(LogLevel level) { level_ = level; }
    LogLevel level() const { return level_; }

    void log(LogLevel level, const char* tag, const char* message);
    void logf(LogLevel level, const char* tag, const char* fmt, ...);

    void error(const char* tag, const char* message) { log(LogLevel::Error, tag, message); }
    void warn(const char* tag, const char* message) { log(LogLevel::Warn, tag, message); }
    void info(const char* tag, const char* message) { log(LogLevel::Info, tag, message); }
    void debug(const char* tag, const char* message) { log(LogLevel::Debug, tag, message); }

    void infof(const char* tag, const char* fmt, ...);
    void warnf(const char* tag, const char* fmt, ...);
    void errorf(const char* tag, const char* fmt, ...);

private:
    void logv(LogLevel level, const char* tag, const char* fmt, va_list args);

    LogSink* sink_ = nullptr;
    LogLevel level_ = LogLevel::Info;
};

const char* logLevelName(LogLevel level);

}  // namespace dancing
