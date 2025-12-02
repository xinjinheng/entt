#ifndef ENTT_CORE_LOGGER_HPP
#define ENTT_CORE_LOGGER_HPP

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <type_traits>
#include <vector>

#include "../config/config.h"
#include "type_info.hpp"

namespace entt {

/**
 * @brief Log levels.
 */
enum class log_level : int {
    debug = 0,
    info,
    warn,
    error,
    fatal
};

/**
 * @brief Converts a log level to a string.
 * @param level The log level to convert.
 * @return The string representation of the log level.
 */
[[nodiscard]] inline std::string to_string(const log_level level) {
    switch(level) {
        case log_level::debug:
            return "DEBUG";
        case log_level::info:
            return "INFO";
        case log_level::warn:
            return "WARN";
        case log_level::error:
            return "ERROR";
        case log_level::fatal:
            return "FATAL";
        default:
            return "UNKNOWN";
    }
}

/**
 * @brief Base class for log sinks.
 */
class log_sink {
public:
    /**
     * @brief Virtual destructor.
     */
    virtual ~log_sink() = default;

    /**
     * @brief Logs a message.
     * @param level The log level.
     * @param message The message to log.
     */
    virtual void log(const log_level level, const std::string &message) = 0;
};

/**
 * @brief Console log sink.
 */
class console_sink : public log_sink {
public:
    /**
     * @brief Logs a message to the console.
     * @param level The log level.
     * @param message The message to log.
     */
    void log(const log_level level, const std::string &message) override {
        std::lock_guard<std::mutex> lock{mutex};

        // Set color based on log level
        switch(level) {
            case log_level::debug:
                std::cout << "\033[37m";
                break;
            case log_level::info:
                std::cout << "\033[32m";
                break;
            case log_level::warn:
                std::cout << "\033[33m";
                break;
            case log_level::error:
            case log_level::fatal:
                std::cout << "\033[31m";
                break;
            default:
                break;
        }

        std::cout << message;
        std::cout << "\033[0m" << std::endl;
    }

private:
    std::mutex mutex;
};

/**
 * @brief File log sink.
 */
class file_sink : public log_sink {
public:
    /**
     * @brief Constructs a file log sink.
     * @param filename The name of the file to log to.
     */
    explicit file_sink(const std::string &filename) {
        file.open(filename, std::ios::out | std::ios::app);
    }

    /**
     * @brief Destructor.
     */
    ~file_sink() override {
        if(file.is_open()) {
            file.close();
        }
    }

    /**
     * @brief Logs a message to a file.
     * @param level The log level.
     * @param message The message to log.
     */
    void log(const log_level level, const std::string &message) override {
        std::lock_guard<std::mutex> lock{mutex};

        if(file.is_open()) {
            file << message << std::endl;
        }
    }

private:
    std::ofstream file;
    std::mutex mutex;
};

/**
 * @brief Thread-safe logger class.
 */
class logger {
public:
    /**
     * @brief Constructs a logger with a default console sink.
     */
    logger() {
        add_sink(std::make_unique<console_sink>());
    }

    /**
     * @brief Destructor.
     */
    ~logger() = default;

    /**
     * @brief Adds a log sink to the logger.
     * @param sink The log sink to add.
     */
    void add_sink(std::unique_ptr<log_sink> sink) {
        std::lock_guard<std::mutex> lock{mutex};
        sinks.push_back(std::move(sink));
    }

    /**
     * @brief Sets the minimum log level.
     * @param level The minimum log level to set.
     */
    void set_level(const log_level level) {
        std::lock_guard<std::mutex> lock{mutex};
        min_level = level;
    }

    /**
     * @brief Logs a message.
     * @param level The log level.
     * @param message The message to log.
     */
    void log(const log_level level, const std::string &message) {
        std::lock_guard<std::mutex> lock{mutex};

        if(level < min_level) {
            return;
        }

        const auto timestamp = get_timestamp();
        const auto log_message = timestamp + " [" + to_string(level) + "] " + message;

        for(auto &sink : sinks) {
            sink->log(level, log_message);
        }
    }

    /**
     * @brief Logs a debug message.
     * @param message The message to log.
     */
    void debug(const std::string &message) {
        log(log_level::debug, message);
    }

    /**
     * @brief Logs an info message.
     * @param message The message to log.
     */
    void info(const std::string &message) {
        log(log_level::info, message);
    }

    /**
     * @brief Logs a warning message.
     * @param message The message to log.
     */
    void warn(const std::string &message) {
        log(log_level::warn, message);
    }

    /**
     * @brief Logs an error message.
     * @param message The message to log.
     */
    void error(const std::string &message) {
        log(log_level::error, message);
    }

    /**
     * @brief Logs a fatal message.
     * @param message The message to log.
     */
    void fatal(const std::string &message) {
        log(log_level::fatal, message);
    }

    /**
     * @brief Returns the singleton instance of the logger.
     * @return The singleton instance of the logger.
     */
    static logger &instance() {
        static logger instance;
        return instance;
    }

private:
    /**
     * @brief Returns the current timestamp as a string.
     * @return The current timestamp as a string.
     */
    [[nodiscard]] std::string get_timestamp() const {
        const auto now = std::chrono::system_clock::now();
        const auto time_t = std::chrono::system_clock::to_time_t(now);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;

        char buffer[24];
        std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", std::localtime(&time_t));

        return std::string{buffer} + "." + std::to_string(ms.count());
    }

    std::vector<std::unique_ptr<log_sink>> sinks;
    log_level min_level{log_level::info};
    std::mutex mutex;
};

/**
 * @brief Logs a debug message using the singleton logger.
 * @param message The message to log.
 */
inline void log_debug(const std::string &message) {
    logger::instance().debug(message);
}

/**
 * @brief Logs an info message using the singleton logger.
 * @param message The message to log.
 */
inline void log_info(const std::string &message) {
    logger::instance().info(message);
}

/**
 * @brief Logs a warning message using the singleton logger.
 * @param message The message to log.
 */
inline void log_warn(const std::string &message) {
    logger::instance().warn(message);
}

/**
 * @brief Logs an error message using the singleton logger.
 * @param message The message to log.
 */
inline void log_error(const std::string &message) {
    logger::instance().error(message);
}

/**
 * @brief Logs a fatal message using the singleton logger.
 * @param message The message to log.
 */
inline void log_fatal(const std::string &message) {
    logger::instance().fatal(message);
}

} // namespace entt

#endif // ENTT_CORE_LOGGER_HPP