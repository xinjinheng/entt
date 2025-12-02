#ifndef ENTT_CORE_EXCEPTION_HPP
#define ENTT_CORE_EXCEPTION_HPP

#include <exception>
#include <string>
#include <utility>

#include "../config/config.h"

namespace entt {

/**
 * @brief Base class for all component exceptions.
 */
class component_exception: public std::exception {
public:
    /**
     * @brief Constructs a component exception with a given message.
     * @param msg Error message.
     */
    explicit component_exception(std::string msg) ENTT_NOEXCEPT
        : message{std::move(msg)} {}

    /**
     * @brief Returns an explanatory string.
     * @return An explanatory string.
     */
    [[nodiscard]] const char *what() const ENTT_NOEXCEPT override {
        return message.c_str();
    }

protected:
    std::string message;
};

/**
 * @brief Exception thrown when an invalid entity is encountered.
 */
class invalid_entity_exception: public component_exception {
public:
    /**
     * @brief Constructs an invalid entity exception.
     * @param entity The invalid entity identifier.
     */
    explicit invalid_entity_exception(const entity entity) ENTT_NOEXCEPT
        : component_exception{"Invalid entity: " + std::to_string(static_cast<unsigned long long>(entity))} {}
};

/**
 * @brief Exception thrown when a component is not found for an entity.
 */
class component_not_found_exception: public component_exception {
public:
    /**
     * @brief Constructs a component not found exception.
     * @param entity The entity for which the component was not found.
     * @param name Name of the component that was not found.
     */
    component_not_found_exception(const entity entity, const char *name) ENTT_NOEXCEPT
        : component_exception{"Component not found for entity " + std::to_string(static_cast<unsigned long long>(entity)) + ": " + name} {}
};

/**
 * @brief Exception thrown when a component type mismatch is detected.
 */
class component_type_mismatch_exception: public component_exception {
public:
    /**
     * @brief Constructs a component type mismatch exception.
     * @param entity The entity for which the mismatch occurred.
     * @param expected Expected component type name.
     * @param actual Actual component type name.
     */
    component_type_mismatch_exception(const entity entity, const char *expected, const char *actual) ENTT_NOEXCEPT
        : component_exception{"Component type mismatch for entity " + std::to_string(static_cast<unsigned long long>(entity)) + ": expected " + expected + ", got " + actual} {}
};

/**
 * @brief Exception thrown when a memory allocation fails.
 */
class memory_allocation_failure_exception: public component_exception {
public:
    /**
     * @brief Constructs a memory allocation failure exception.
     * @param msg Additional error message.
     */
    explicit memory_allocation_failure_exception(std::string msg) ENTT_NOEXCEPT
        : component_exception{"Memory allocation failed: " + std::move(msg)} {}
};

/**
 * @brief Exception thrown when an operation is performed on a destroyed registry.
 */
class registry_destroyed_exception: public component_exception {
public:
    /**
     * @brief Constructs a registry destroyed exception.
     */
    registry_destroyed_exception() ENTT_NOEXCEPT
        : component_exception{"Operation performed on a destroyed registry"} {}
};

} // namespace entt

#endif // ENTT_CORE_EXCEPTION_HPP
