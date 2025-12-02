#ifndef ENTT_CORE_EXCEPTION_HPP
#define ENTT_CORE_EXCEPTION_HPP

#include <exception>
#include <string>
#include <type_traits>
#include <functional>
#include <mutex>

#include "../config/config.h"
#include "type_info.hpp"

namespace entt {

/**
 * @brief Base class for all EnTT exceptions.
 */
class component_exception : public std::exception {
public:
    /**
     * @brief Constructs a component exception with a given message.
     * @param message The message associated with the exception.
     */
    explicit component_exception(std::string message) noexcept
        : msg{std::move(message)} {}

    /**
     * @brief Returns the message associated with the exception.
     * @return The message associated with the exception.
     */
    [[nodiscard]] const char *what() const noexcept override {
        return msg.c_str();
    }

protected:
    std::string msg;
};

/**
 * @brief Exception thrown when an invalid entity is used.
 */
class invalid_entity_exception : public component_exception {
public:
    /**
     * @brief Constructs an invalid entity exception.
     * @param entity The invalid entity identifier.
     */
    explicit invalid_entity_exception(const entity entity) noexcept
        : component_exception{std::string{"Invalid entity: "}} {
        msg += std::to_string(static_cast<std::underlying_type_t<entity>>(entity));
    }
};

/**
 * @brief Exception thrown when a component is not found.
 */
class component_not_found_exception : public component_exception {
public:
    /**
     * @brief Constructs a component not found exception.
     * @param entity The entity identifier.
     * @param component The type info of the component not found.
     */
    component_not_found_exception(const entity entity, const type_info &component) noexcept
        : component_exception{std::string{"Component not found for entity "}} {
        msg += std::to_string(static_cast<std::underlying_type_t<entity>>(entity));
        msg += ": ";
        msg += component.name();
    }
};

/**
 * @brief Exception thrown when a component type mismatch occurs.
 */
class component_type_mismatch_exception : public component_exception {
public:
    /**
     * @brief Constructs a component type mismatch exception.
     * @param entity The entity identifier.
     * @param expected The type info of the expected component.
     * @param actual The type info of the actual component.
     */
    component_type_mismatch_exception(const entity entity, const type_info &expected, const type_info &actual) noexcept
        : component_exception{std::string{"Component type mismatch for entity "}} {
        msg += std::to_string(static_cast<std::underlying_type_t<entity>>(entity));
        msg += ": expected ";
        msg += expected.name();
        msg += ", actual ";
        msg += actual.name();
    }
};

/**
 * @brief Exception thrown when a memory allocation fails.
 */
class memory_allocation_failure_exception : public component_exception {
public:
    /**
     * @brief Constructs a memory allocation failure exception.
     * @param size The size of the memory block that failed to allocate.
     */
    explicit memory_allocation_failure_exception(const std::size_t size) noexcept
        : component_exception{std::string{"Memory allocation failed for block of size "}} {
        msg += std::to_string(size);
    }
};

/**
 * @brief Exception thrown when an entity is already alive.
 */
class entity_already_alive_exception : public component_exception {
public:
    /**
     * @brief Constructs an entity already alive exception.
     * @param entity The entity identifier.
     */
    explicit entity_already_alive_exception(const entity entity) noexcept
        : component_exception{std::string{"Entity is already alive: "}} {
        msg += std::to_string(static_cast<std::underlying_type_t<entity>>(entity));
    }
};

/**
 * @brief Exception thrown when an entity is already dead.
 */
class entity_already_dead_exception : public component_exception {
public:
    /**
     * @brief Constructs an entity already dead exception.
     * @param entity The entity identifier.
     */
    explicit entity_already_dead_exception(const entity entity) noexcept
        : component_exception{std::string{"Entity is already dead: "}} {
        msg += std::to_string(static_cast<std::underlying_type_t<entity>>(entity));
    }
};

/**
 * @brief Exception handler type.
 * @param exception The exception that was thrown.
 */
typedef std::function<void(const component_exception &)> exception_handler;

/**
 * @brief Sets the global exception handler.
 * @param handler The exception handler to set.
 */
void set_exception_handler(exception_handler handler);

/**
 * @brief Invokes the global exception handler if set.
 * @param exception The exception to handle.
 */
void invoke_exception_handler(const component_exception &exception);

namespace internal {

/**
 * @brief Internal exception handler storage.
 */
struct exception_handler_storage {
    /**
     * @brief Default constructor.
     */
    exception_handler_storage() noexcept = default;

    /**
     * @brief Destructor.
     */
    ~exception_handler_storage() noexcept = default;

    /**
     * @brief Copy constructor.
     * @param other The other storage to copy from.
     */
    exception_handler_storage(const exception_handler_storage &other) {
        std::lock_guard<std::mutex> lock{other.mutex};
        handler = other.handler;
    }

    /**
     * @brief Copy assignment operator.
     * @param other The other storage to copy from.
     * @return A reference to this storage.
     */
    exception_handler_storage &operator=(const exception_handler_storage &other) {
        if(this != &other) {
            std::lock_guard<std::mutex> lock1{mutex};
            std::lock_guard<std::mutex> lock2{other.mutex};
            handler = other.handler;
        }
        return *this;
    }

    /**
     * @brief Move constructor.
     * @param other The other storage to move from.
     */
    exception_handler_storage(exception_handler_storage &&other) noexcept {
        std::lock_guard<std::mutex> lock{other.mutex};
        handler = std::move(other.handler);
    }

    /**
     * @brief Move assignment operator.
     * @param other The other storage to move from.
     * @return A reference to this storage.
     */
    exception_handler_storage &operator=(exception_handler_storage &&other) noexcept {
        if(this != &other) {
            std::lock_guard<std::mutex> lock1{mutex};
            std::lock_guard<std::mutex> lock2{other.mutex};
            handler = std::move(other.handler);
        }
        return *this;
    }

    /**
     * @brief Gets the exception handler.
     * @return The exception handler.
     */
    [[nodiscard]] exception_handler get_handler() const {
        std::lock_guard<std::mutex> lock{mutex};
        return handler;
    }

    /**
     * @brief Sets the exception handler.
     * @param handler The exception handler to set.
     */
    void set_handler(exception_handler handler) {
        std::lock_guard<std::mutex> lock{mutex};
        this->handler = std::move(handler);
    }

private:
    mutable std::mutex mutex;
    exception_handler handler;
};

/**
 * @brief Returns the global exception handler storage.
 * @return The global exception handler storage.
 */
exception_handler_storage &get_exception_handler_storage() noexcept;

} // namespace internal

} // namespace entt

#endif // ENTT_CORE_EXCEPTION_HPP