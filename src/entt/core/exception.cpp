#include "exception.hpp"

namespace entt {

namespace internal {

/**
 * @brief Returns the global exception handler storage.
 * @return The global exception handler storage.
 */
exception_handler_storage &get_exception_handler_storage() noexcept {
    static exception_handler_storage storage;
    return storage;
}

} // namespace internal

/**
 * @brief Sets the global exception handler.
 * @param handler The exception handler to set.
 */
void set_exception_handler(exception_handler handler) {
    internal::get_exception_handler_storage().set_handler(std::move(handler));
}

/**
 * @brief Invokes the global exception handler if set.
 * @param exception The exception to handle.
 */
void invoke_exception_handler(const component_exception &exception) {
    const auto handler = internal::get_exception_handler_storage().get_handler();
    if(handler) {
        handler(exception);
    }
}

} // namespace entt
