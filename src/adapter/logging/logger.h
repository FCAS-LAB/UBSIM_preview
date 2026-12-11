/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef UBSIM_LOGGING_LOGGER_H_
#define UBSIM_LOGGING_LOGGER_H_

#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <utility>

#include <fmt/format.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

namespace ubsim {

enum class LogLevel {
    kDebug,
    kInfo,
    kWarn,
    kError,
};

class Logger {
public:
    static Logger& Instance()
    {
        static Logger instance;
        return instance;
    }

    void SetLevel(LogLevel level)
    {
        std::unique_lock<std::shared_mutex> lock(mutex_);
        defaultLevel_ = level;
        for (auto& entry : loggers_) {
            if (componentLevels_.find(entry.first) == componentLevels_.end()) {
                entry.second->set_level(ToSpdLevel(level));
            }
        }
    }

    void SetComponentLevel(const std::string& component, LogLevel level)
    {
        std::unique_lock<std::shared_mutex> lock(mutex_);
        componentLevels_[component] = level;
        auto it = loggers_.find(component);
        if (it != loggers_.end()) {
            it->second->set_level(ToSpdLevel(level));
        }
    }

    void SetPattern(const std::string& pattern)
    {
        std::unique_lock<std::shared_mutex> lock(mutex_);
        pattern_ = pattern;
        // 修改：更新两个 sink 的 pattern
        stdoutSink_->set_pattern(pattern_);
        stderrSink_->set_pattern(pattern_);
        for (auto& entry : loggers_) {
            entry.second->set_pattern(pattern_);
        }
    }

    void Log(LogLevel level, const std::string& component, const std::string& message)
    {
        auto logger = GetLogger(component);
        logger->log(ToSpdLevel(level), message);
    }

    template <typename... Args>
    void LogFmt(LogLevel level, const std::string& component, const char* formatText, Args&&... args)
    {
        auto logger = GetLogger(component);
        logger->log(ToSpdLevel(level), fmt::vformat(formatText, fmt::make_format_args(args...)));
    }

    template <typename... Args>
    void LogStatsInfo(const std::string& component, const char* formatText, Args&&... args)
    {
        // Add "-stats" suffix to component name
        std::string statsComponent = component + STATS_SUFFIX;
        auto logger = GetLogger(statsComponent);
        
        // Format message without "STATS:" prefix - just key=value pairs
        std::string statsMessage = fmt::vformat(formatText, fmt::make_format_args(args...));
        logger->info(statsMessage);
    }

    void LogStatsCompleted(const std::string& component)
    {
        // Add "-stats" suffix to component name
        std::string statsComponent = component + STATS_SUFFIX;
        auto logger = GetLogger(statsComponent);

        // Format message without "STATS:" prefix - just key=value pairs
        logger->info("Simulation execution completed.");
    }

private:
    Logger()
        // 修改：创建两个 sink，stdout 给 Debug/Info，stderr 给 Warn/Error
        : stdoutSink_(std::make_shared<spdlog::sinks::stdout_color_sink_mt>()),
          stderrSink_(std::make_shared<spdlog::sinks::stderr_color_sink_mt>()),
          pattern_("%Y-%m-%d %H:%M:%S.%e [%L] %n: %v")
    {
        stdoutSink_->set_pattern(pattern_);
        stderrSink_->set_pattern(pattern_);
        // 设置级别过滤：stdout 只接收 DEBUG 和 INFO
        stdoutSink_->set_level(spdlog::level::debug);
        // 设置 stderr 只接收 WARN 及以上（WARN, ERROR, CRITICAL）
        stderrSink_->set_level(spdlog::level::warn);
    }

    static spdlog::level::level_enum ToSpdLevel(LogLevel level)
    {
        switch (level) {
            case LogLevel::kDebug:
                return spdlog::level::debug;
            case LogLevel::kInfo:
                return spdlog::level::info;
            case LogLevel::kWarn:
                return spdlog::level::warn;
            case LogLevel::kError:
                return spdlog::level::err;
            default:
                return spdlog::level::info;
        }
    }

    std::shared_ptr<spdlog::logger> GetLogger(const std::string& component)
    {
        {
            std::shared_lock<std::shared_mutex> lock(mutex_);
            auto it = loggers_.find(component);
            if (it != loggers_.end()) {
                return it->second;
            }
        }

        std::unique_lock<std::shared_mutex> lock(mutex_);
        auto it = loggers_.find(component);
        if (it != loggers_.end()) {
            return it->second;
        }

        // 修改：创建 logger 时同时挂载两个 sink
        std::vector<spdlog::sink_ptr> sinks = {stdoutSink_, stderrSink_};
        auto logger = std::make_shared<spdlog::logger>(component, sinks.begin(), sinks.end());

        logger->set_pattern(pattern_);
        auto levelIt = componentLevels_.find(component);
        if (levelIt != componentLevels_.end()) {
            logger->set_level(ToSpdLevel(levelIt->second));
        } else {
            logger->set_level(ToSpdLevel(defaultLevel_));
        }
        loggers_[component] = logger;
        return logger;
    }

    LogLevel defaultLevel_ = LogLevel::kInfo;
    // 分流 stdout 和 stderr
    std::shared_ptr<spdlog::sinks::stdout_color_sink_mt> stdoutSink_;
    std::shared_ptr<spdlog::sinks::stderr_color_sink_mt> stderrSink_;
    std::string pattern_;
    std::unordered_map<std::string, std::shared_ptr<spdlog::logger>> loggers_;
    std::unordered_map<std::string, LogLevel> componentLevels_;
    mutable std::shared_mutex mutex_;
    static constexpr const char* STATS_SUFFIX = "-stats";
};

inline void LogDebug(const std::string& component, const std::string& message)
{
    Logger::Instance().Log(LogLevel::kDebug, component, message);
}

template <typename... Args>
inline void LogDebug(const std::string& component, const char* formatText, Args&&... args)
{
    Logger::Instance().LogFmt(LogLevel::kDebug, component, formatText, std::forward<Args>(args)...);
}

inline void LogInfo(const std::string& component, const std::string& message)
{
    Logger::Instance().Log(LogLevel::kInfo, component, message);
}

template <typename... Args>
inline void LogInfo(const std::string& component, const char* formatText, Args&&... args)
{
    Logger::Instance().LogFmt(LogLevel::kInfo, component, formatText, std::forward<Args>(args)...);
}

inline void LogWarn(const std::string& component, const std::string& message)
{
    Logger::Instance().Log(LogLevel::kWarn, component, message);
}

template <typename... Args>
inline void LogWarn(const std::string& component, const char* formatText, Args&&... args)
{
    Logger::Instance().LogFmt(LogLevel::kWarn, component, formatText, std::forward<Args>(args)...);
}

inline void LogError(const std::string& component, const std::string& message)
{
    Logger::Instance().Log(LogLevel::kError, component, message);
}

template <typename... Args>
inline void LogError(const std::string& component, const char* formatText, Args&&... args)
{
    Logger::Instance().LogFmt(LogLevel::kError, component, formatText, std::forward<Args>(args)...);
}

template <typename... Args>
inline void LogStatsInfo(const std::string& component, const char* formatText, Args&&... args)
{
    Logger::Instance().LogStatsInfo(component, formatText, std::forward<Args>(args)...);
}

inline void LogStatsCompleted(const std::string& component)
{
    Logger::Instance().LogStatsCompleted(component);
}

}  // namespace ubsim

#endif  // UBSIM_LOGGING_LOGGER_H_
