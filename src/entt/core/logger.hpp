#ifndef ENTT_CORE_LOGGER_HPP
#define ENTT_CORE_LOGGER_HPP

#include <chrono>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <utility>

#include "../config/config.h"
#include "type_info.hpp"

namespace entt {

/**
 * @brief Log levels supported by the logger.
 */
enum class log_level {
    DEBUG,
    INFO,
    WARN,
    ERROR
};

/**
 * @brief Thread-safe logger for EnTT.
 */
class logger {
public:
    /**
     * @brief Constructs a logger with the given configuration.
     * @param level Minimum log level to output.
     * @param enable_console Whether to enable console output.
     * @param log_file Path to log file (empty to disable file output).
     */
    explicit logger(const log_level level = log_level::INFO, const bool enable_console = true, std::string log_file = {}) {
        set_level(level);
        console_enabled = enable_console;

        if(!log_file.empty()) {
            file_stream.open(log_file, std::ios::out | std::ios::app);
            file_enabled = file_stream.is_open();
        }
    }

    /**
     * @brief Destructor that closes the log file if open.
     */
    ~logger() {
        if(file_stream.is_open()) {
            file_stream.close();
        }
    }

    // Non-copyable
    logger(const logger &) = delete;
    logger &operator=(const logger &) = delete;

    // Movable
    logger(logger &&) noexcept = default;
    logger &operator=(logger &&) noexcept = default;

    /**
     * @brief Sets the minimum log level to output.
     * @param level Minimum log level.
     */
    void set_level(const log_level level) {
        const std::lock_guard lock{mutex};
        current_level = level;
    }

    /**
     * @brief Enables or disables console output.
     * @param enable Whether to enable console output.
     */
    void enable_console(const bool enable) {
        const std::lock_guard lock{mutex};
        console_enabled = enable;
    }

    /**
     * @brief Enables or disables file output.
     * @param enable Whether to enable file output.
     */
    void enable_file(const bool enable) {
        const std::lock_guard lock{mutex};
        file_enabled = enable && file_stream.is_open();
    }

    /**
     * @brief Logs a message at the given level.
     * @param level Log level of the message.
     * @param message Message to log.
     */
    void log(const log_level level, std::string message) const {
        if(level < current_level) {
            return;
        }

        const auto now = std::chrono::system_clock::now();
        const auto time = std::chrono::system_clock::to_time_t(now);

        std::string level_str;

        switch(level) {
            case log_level::DEBUG:  level_str = "DEBUG"; break;
            case log_level::INFO:   level_str = "INFO";  break;
            case log_level::WARN:   level_str = "WARN";  break;
            case log_level::ERROR:  level_str = "ERROR"; break;
        }

        const std::string formatted_message = 
            "[" + std::string{ctime(&time)} + "] [" + level_str + "]: " + message + "\n";

        const std::lock_guard lock{mutex};

        if(console_enabled) {
            const auto &stream = (level >= log_level::WARN) ? std::cerr : std::cout;
            stream << formatted_message << std::flush;
        }

        if(file_enabled && file_stream.is_open()) {
            file_stream << formatted_message << std::flush;
        }
    }

    /**
     * @brief Logs a debug message.
     * @param message Message to log.
     */
    void debug(std::string message) const {
        log(log_level::DEBUG, std::move(message));
    }

    /**
     * @brief Logs an info message.
     * @param message Message to log.
     */
    void info(std::string message) const {
        log(log_level::INFO, std::move(message));
    }

    /**
     * @brief Logs a warning message.
     * @param message Message to log.
     */
    void warn(std::string message) const {
        log(log_level::WARN, std::move(message));
    }

    /**
     * @brief Logs an error message.
     * @param message Message to log.
     */
    void error(std::string message) const {
        log(log_level::ERROR, std::move(message));
    }

    /**
     * @brief Logs an exception with detailed context.
     * @param ex Exception to log.
     * @param operation Operation that caused the exception.
     * @param entity Entity involved (optional).
     * @param component Component type involved (optional).
     */
    void log_exception(const std::exception &ex, const std::string &operation, const entity entity = null, const type_info *component = nullptr) const {
        std::string message = "Exception in '" + operation + "': " + ex.what();

        if(entity != null) {
            message += " [Entity: " + std::to_string(static_cast<unsigned long long>(entity)) + "]";
        }

        if(component) {
            message += " [Component: " + std::string{component->name()} + "]";
        }

        error(std::move(message));
    }

private:
    mutable std::mutex mutex;
    log_level current_level{log_level::INFO};
    bool console_enabled{true};
    bool file_enabled{false};
    mutable std::ofstream file_stream;
};

/**
 * @brief Global logger instance for EnTT.
 */
inline logger global_logger{};

/**
 * @brief Registers a custom exception handler.
 * @param handler Function to call when an exception occurs.
 */
using exception_handler = void(*)(const std::exception &);

inline exception_handler custom_exception_handler{nullptr};

/**
 * @brief Sets the custom exception handler.
 * @param handler Function to call when an exception occurs.
 */
inline void set_exception_handler(exception_handler handler) {
    custom_exception_handler = handler;
}

/**
 * @brief Handles an exception by logging it and calling the custom handler if set.
 * @param ex Exception to handle.
 * @param operation Operation that caused the exception.
 * @param entity Entity involved (optional).
 * @param component Component type involved (optional).
 */
inline void handle_exception(const std::exception &ex, const std::string &operation, const entity entity = null, const type_info *component = nullptr) {
    global_logger.log_exception(ex, operation, entity, component);

    if(custom_exception_handler) {
        custom_exception_handler(ex);
    }
}

} // namespace entt

#endif // ENTT_CORE_LOGGER_HPP
