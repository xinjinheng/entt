#ifndef ENTT_CORE_EXCEPTION_HPP
#define ENTT_CORE_EXCEPTION_HPP

#include <exception>
#include <string>
#include <typeinfo>

#include "../config/config.h"
#include "type_info.hpp"

namespace entt {

/**
 * @brief Base class for all EnTT exceptions.
 * 
 * This is the base class for all exceptions thrown by EnTT. It inherits from
 * std::exception and provides a what() method that returns the error message.
 */
class component_exception : public std::exception {
public:
    /**
     * @brief Constructs an exception with the given error message.
     * @param message The error message.
     */
    explicit component_exception(std::string message) noexcept
        : msg{std::move(message)} {}

    /**
     * @brief Returns the error message.
     * @return The error message as a C-style string.
     */
    [[nodiscard]] const char *what() const noexcept override {
        return msg.c_str();
    }

protected:
    std::string msg;
};

/**
 * @brief Exception thrown when an invalid entity is encountered.
 * 
 * This exception is thrown when an operation is performed on an invalid entity,
 * such as an entity that has been destroyed or has never been created.
 */
class invalid_entity_exception : public component_exception {
public:
    /**
     * @brief Constructs an exception for an invalid entity.
     * @param entity The invalid entity ID.
     */
    explicit invalid_entity_exception(const std::uint32_t entity) noexcept
        : component_exception{"Invalid entity: " + std::to_string(entity)} {}
};

/**
 * @brief Exception thrown when a component is not found.
 * 
 * This exception is thrown when an attempt is made to access a component that
 * does not exist for a given entity.
 */
class component_not_found_exception : public component_exception {
public:
    /**
     * @brief Constructs an exception for a missing component.
     * @param entity The entity ID.
     * @param type The type information of the missing component.
     */
    component_not_found_exception(const std::uint32_t entity, const type_info &type) noexcept
        : component_exception{"Component not found for entity " + std::to_string(entity) + 
                              ": " + type.name()} {}
};

/**
 * @brief Exception thrown when a component type mismatch is detected.
 * 
 * This exception is thrown when an operation is performed on a component of
 * the wrong type.
 */
class component_type_mismatch_exception : public component_exception {
public:
    /**
     * @brief Constructs an exception for a type mismatch.
     * @param entity The entity ID.
     * @param expected The expected component type.
     * @param actual The actual component type.
     */
    component_type_mismatch_exception(const std::uint32_t entity, 
                                     const type_info &expected, 
                                     const type_info &actual) noexcept
        : component_exception{"Component type mismatch for entity " + std::to_string(entity) + 
                              ": expected " + expected.name() + ", got " + actual.name()} {}
};

/**
 * @brief Exception thrown when a memory allocation fails.
 * 
 * This exception is thrown when a memory allocation operation fails, such as
 * when creating a new entity or component.
 */
class memory_allocation_failure_exception : public component_exception {
public:
    /**
     * @brief Constructs an exception for a memory allocation failure.
     * @param operation The operation that caused the failure.
     * @param size The size of the memory block that could not be allocated.
     */
    memory_allocation_failure_exception(const std::string &operation, const std::size_t size) noexcept
        : component_exception{"Memory allocation failed for " + operation + 
                              ": could not allocate " + std::to_string(size) + " bytes"} {}
};

/**
 * @brief Exception thrown when an operation is performed on a destroyed entity.
 * 
 * This exception is thrown when an operation is performed on an entity that
 * has been destroyed but not yet recycled.
 */
class destroyed_entity_exception : public component_exception {
public:
    /**
     * @brief Constructs an exception for a destroyed entity.
     * @param entity The destroyed entity ID.
     */
    explicit destroyed_entity_exception(const std::uint32_t entity) noexcept
        : component_exception{"Entity has been destroyed: " + std::to_string(entity)} {}
};

/**
 * @brief Exception thrown when an operation is performed on a non-existent entity.
 * 
 * This exception is thrown when an operation is performed on an entity that
 * has never been created.
 */
class non_existent_entity_exception : public component_exception {
public:
    /**
     * @brief Constructs an exception for a non-existent entity.
     * @param entity The non-existent entity ID.
     */
    explicit non_existent_entity_exception(const std::uint32_t entity) noexcept
        : component_exception{"Entity does not exist: " + std::to_string(entity)} {}
};

/**
 * @brief Exception thrown when an operation is performed on a component that already exists.
 * 
 * This exception is thrown when an attempt is made to add a component to an
 * entity that already has that component.
 */
class component_already_exists_exception : public component_exception {
public:
    /**
     * @brief Constructs an exception for an existing component.
     * @param entity The entity ID.
     * @param type The type information of the existing component.
     */
    component_already_exists_exception(const std::uint32_t entity, const type_info &type) noexcept
        : component_exception{"Component already exists for entity " + std::to_string(entity) + 
                              ": " + type.name()} {}
};

} // namespace entt

#endif