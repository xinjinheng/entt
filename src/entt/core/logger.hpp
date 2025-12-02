#ifndef ENTT_CORE_LOGGER_HPP
#define ENTT_CORE_LOGGER_HPP

#include <atomic>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

#include "../config/config.h"
#include "type_info.hpp"

namespace entt {

/**
 * @brief Log levels for the logger.
 * 
 * These levels represent the severity of log messages.
 */
enum class log_level {
    DEBUG,  ///< Debug messages for development and debugging
    INFO,   ///< Informational messages about normal operation
    WARN,   ///< Warning messages about potential issues
    ERROR,  ///< Error messages about failures that can be recovered from
    FATAL   ///< Fatal errors that cause the program to terminate
};

/**
 * @brief Thread-safe logger for EnTT.
 * 
 * This logger provides thread-safe logging functionality with support for
 * multiple log levels and output destinations (console and file).
 */
class logger {
public:
    /**
     * @brief Constructs a logger with the given output destinations.
     * @param console_output Whether to output to the console.
     * @param file_output Whether to output to a file.
     * @param filename The filename to use for file output (default: "entt.log").
     */
    explicit logger(const bool console_output = true, 
                    const bool file_output = false, 
                    const std::string &filename = "entt.log")
        : console_output_{console_output}, file_output_{file_output} {
        if (file_output_) {
            file_.open(filename, std::ios::app);
        }
    }

    /**
     * @brief Destructor.
     * 
     * Closes the file stream if it's open.
     */
    ~logger() {
        if (file_.is_open()) {
            file_.close();
        }
    }

    /**
     * @brief Logs a message with the given level.
     * @param level The log level.
     * @param message The message to log.
     */
    void log(const log_level level, const std::string &message) {
        const auto timestamp = get_timestamp();
        const auto level_str = level_to_string(level);
        const auto thread_id = std::this_thread::get_id();

        const std::string log_message = 
            "[" + timestamp + "] " +
            "[" + level_str + "] " +
            "[Thread: " + thread_id_to_string(thread_id) + "] " +
            message + "\n";

        std::lock_guard<std::mutex> lock(mutex_);

        if (console_output_) {
            std::cout << log_message;
        }

        if (file_output_ && file_.is_open()) {
            file_ << log_message;
            file_.flush();
        }
    }

    /**
     * @brief Logs a debug message.
     * @param message The message to log.
     */
    void debug(const std::string &message) {
        log(log_level::DEBUG, message);
    }

    /**
     * @brief Logs an informational message.
     * @param message The message to log.
     */
    void info(const std::string &message) {
        log(log_level::INFO, message);
    }

    /**
     * @brief Logs a warning message.
     * @param message The message to log.
     */
    void warn(const std::string &message) {
        log(log_level::WARN, message);
    }

    /**
     * @brief Logs an error message.
     * @param message The message to log.
     */
    void error(const std::string &message) {
        log(log_level::ERROR, message);
    }

    /**
     * @brief Logs a fatal error message.
     * @param message The message to log.
     */
    void fatal(const std::string &message) {
        log(log_level::FATAL, message);
    }

    /**
     * @brief Logs an exception.
     * @param ex The exception to log.
     * @param operation The operation that caused the exception.
     */
    void log_exception(const std::exception &ex, const std::string &operation = "") {
        std::string message = "Exception occurred";
        if (!operation.empty()) {
            message += " during " + operation;
        }
        message += ": " + std::string(ex.what());
        error(message);
    }

    /**
     * @brief Logs a component operation.
     * @param operation The operation performed.
     * @param entity The entity involved.
     * @param type The component type involved.
     * @param level The log level (default: INFO).
     */
    void log_component_operation(const std::string &operation, 
                                 const std::uint32_t entity, 
                                 const type_info &type, 
                                 const log_level level = log_level::INFO) {
        const std::string message = 
            "Component operation: " + operation + 
            " on entity " + std::to_string(entity) + 
            " with component type " + type.name();
        log(level, message);
    }

    /**
     * @brief Sets the console output flag.
     * @param enable Whether to enable console output.
     */
    void set_console_output(const bool enable) {
        console_output_ = enable;
    }

    /**
     * @brief Sets the file output flag.
     * @param enable Whether to enable file output.
     */
    void set_file_output(const bool enable) {
        file_output_ = enable;
    }

    /**
     * @brief Sets the filename for file output.
     * @param filename The filename to use.
     */
    void set_filename(const std::string &filename) {
        if (file_.is_open()) {
            file_.close();
        }
        file_.open(filename, std::ios::app);
    }

private:
    /**
     * @brief Gets the current timestamp as a string.
     * @return The timestamp string.
     */
    [[nodiscard]] std::string get_timestamp() const {
        const auto now = std::chrono::system_clock::now();
        const auto time = std::chrono::system_clock::to_time_t(now);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;

        std::stringstream ss;
        ss << std::put_time(std::localtime(&time), "%Y-%m-%d %H:%M:%S");
        ss << "." << std::setw(3) << std::setfill('0') << ms.count();
        return ss.str();
    }

    /**
     * @brief Converts a log level to a string.
     * @param level The log level.
     * @return The string representation of the log level.
     */
    [[nodiscard]] std::string level_to_string(const log_level level) const {
        switch (level) {
            case log_level::DEBUG: return "DEBUG";
            case log_level::INFO: return "INFO";
            case log_level::WARN: return "WARN";
            case log_level::ERROR: return "ERROR";
            case log_level::FATAL: return "FATAL";
            default: return "UNKNOWN";
        }
    }

    /**
     * @brief Converts a thread ID to a string.
     * @param id The thread ID.
     * @return The string representation of the thread ID.
     */
    [[nodiscard]] std::string thread_id_to_string(const std::thread::id &id) const {
        std::stringstream ss;
        ss << id;
        return ss.str();
    }

    std::mutex mutex_;
    bool console_output_;
    bool file_output_;
    std::ofstream file_;
};

/**
 * @brief Global logger instance.
 * 
 * This is the global logger instance used by EnTT. It can be accessed and
 * configured by users.
 */
extern logger global_logger;

} // namespace entt

#endif