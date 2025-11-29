#ifndef ENTT_ENTITY_HISTORY_HPP
#define ENTT_ENTITY_HISTORY_HPP

#include <algorithm>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>
#include "../config/config.h"
#include "../core/any.hpp"
#include "../core/type_info.hpp"
#include "../core/type_traits.hpp"
#include "../signal/signal.hpp"
#include "entity.hpp"
#include "fwd.hpp"
#include "registry.hpp"
#include "storage.hpp"

namespace entt {

/**
 * @brief History settings structure to configure history behavior.
 */
struct history_settings {
    /**
     * @brief Maximum number of snapshots to keep before automatic cleanup.
     * Set to 0 for unlimited snapshots.
     */
    std::size_t max_snapshots{0};
    
    /**
     * @brief Whether to automatically cleanup old snapshots when max_snapshots is reached.
     */
    bool auto_cleanup{true};
    
    /**
     * @brief Whether to record component modifications.
     */
    bool record_modifications{true};
    
    /**
     * @brief Whether to record component additions.
     */
    bool record_additions{true};
    
    /**
     * @brief Whether to record component removals.
     */
    bool record_removals{true};
    
    /**
     * @brief Whether to record entity creations.
     */
    bool record_creations{true};
    
    /**
     * @brief Whether to record entity destructions.
     */
    bool record_destructions{true};
};

/**
 * @brief Snapshot structure to store entity and component states.
 */
struct snapshot {
    /**
     * @brief Unique identifier of the snapshot.
     */
    std::size_t id{0};
    
    /**
     * @brief Name of the snapshot (optional).
     */
    std::string name;
    
    /**
     * @brief Timestamp of the snapshot (optional).
     */
    std::size_t timestamp{0};
    
    /**
     * @brief Additional metadata for the snapshot (optional).
     */
    basic_any<0u> metadata;
};

/**
 * @brief Basic history class to manage component history and rollback.
 * 
 * This class provides functionality to create snapshots of the current entity
 * and component states, and to roll back to previous snapshots.
 * 
 * @tparam Entity Type of entity identifier.
 * @tparam Allocator Type of allocator used to manage memory.
 */
template<typename Entity, typename Allocator = std::allocator<void>>
class basic_history {
    using alloc_traits = std::allocator_traits<Allocator>;
    using registry_type = basic_registry<Entity, Allocator>;
    using entity_type = Entity;
    using snapshot_container_type = std::vector<snapshot, typename alloc_traits::template rebind_alloc<snapshot>>;
    
    // Forward declaration of the change record structure
    struct change_record;
    
    // Type of change
    enum class change_type {
        CREATE_ENTITY,
        DESTROY_ENTITY,
        ADD_COMPONENT,
        REMOVE_COMPONENT,
        MODIFY_COMPONENT
    };
    
    // Change record structure to capture entity and component changes
    struct change_record {
        change_type type;                     // Type of change
        entity_type entity;                   // Entity involved
        id_type component_id{0};              // Component type id (for component changes)
        basic_any<0u> old_value;              // Old value (for modify/remove)
        basic_any<0u> new_value;              // New value (for add/modify)
        std::size_t snapshot_id{0};           // Snapshot id this change belongs to
    };
    
    using change_record_container_type = std::vector<change_record, typename alloc_traits::template rebind_alloc<change_record>>;
    
public:
    /**
     * @brief Constructs a history object attached to a registry.
     * 
     * @param registry The registry to attach the history to.
     * @param settings The settings to configure the history behavior.
     * @param allocator The allocator to use for memory management.
     */
    explicit basic_history(registry_type &registry, const history_settings &settings = history_settings{}, const Allocator &allocator = Allocator{}) 
        : registry_{registry}, settings_{settings}, snapshots_{allocator}, change_records_{allocator} {
        // Connect to registry signals to capture changes
        if (settings_.record_creations) {
            registry_.on_construct<entity_type>().connect<&basic_history::on_entity_construct>(this);
        }
        if (settings_.record_destructions) {
            registry_.on_destroy<entity_type>().connect<&basic_history::on_entity_destroy>(this);
        }
        if (settings_.record_additions || settings_.record_modifications || settings_.record_removals) {
            // Connect to component signals for all component types
            registry_.each([this](const auto component_id) {
                this->connect_component_signals(component_id);
            });
            // Also connect to the component added signal to handle new component types
            registry_.on_component_added().connect<&basic_history::on_component_added>(this);
        }
    }
    
    /**
     * @brief Destructor.
     */
    ~basic_history() = default;
    
    /**
     * @brief Move constructor.
     * 
     * @param other The history object to move from.
     */
    basic_history(basic_history &&other) noexcept = default;
    
    /**
     * @brief Move assignment operator.
     * 
     * @param other The history object to move from.
     * @return Reference to this history object.
     */
    basic_history &operator=(basic_history &&other) noexcept = default;
    
    /**
     * @brief Creates a new snapshot of the current entity and component states.
     * 
     * @param name The name of the snapshot (optional).
     * @param metadata Additional metadata for the snapshot (optional).
     * @return The created snapshot.
     */
    snapshot create_snapshot(const std::string &name = "", const basic_any<0u> &metadata = basic_any<0u>{}) {
        snapshot snap;
        snap.id = next_snapshot_id_++;
        snap.name = name;
        snap.timestamp = next_timestamp_++;
        snap.metadata = metadata;
        
        // Update current snapshot ID for new change records
        current_snapshot_id_ = snap.id;
        
        snapshots_.push_back(snap);
        
        // Trigger snapshot created signal
        if (on_snapshot_created_) {
            on_snapshot_created_(registry_, snap);
        }
        
        // Cleanup old snapshots if needed
        cleanup_snapshots();
        
        return snap;
    }
    
    /**
     * @brief Rolls back to the specified snapshot.
     * 
     * @param snapshot The snapshot to roll back to.
     */
    void rollback(const snapshot &snap) {
        // Trigger rollback starting signal
        if (on_rollback_starting_) {
            on_rollback_starting_(registry_, snap);
        }
        
        // Find the last change record before or at this snapshot
        auto it = std::upper_bound(change_records_.begin(), change_records_.end(), 
                                 snap.id, [](std::size_t id, const change_record &rec) {
                                     return id < rec.snapshot_id;
                                 });
        
        // Roll back changes in reverse order
        for (auto curr = it; curr != change_records_.begin();) {
            --curr;
            apply_reverse_change(*curr);
        }
        
        // Clear all change records after this snapshot
        change_records_.erase(it, change_records_.end());
        
        // Remove all snapshots after this one
        auto snap_it = std::find(snapshots_.begin(), snapshots_.end(), snap);
        if (snap_it != snapshots_.end()) {
            snapshots_.erase(snap_it + 1, snapshots_.end());
            next_snapshot_id_ = snap.id + 1;
            current_snapshot_id_ = snap.id;
        }
        
        // Trigger rollback completed signal
        if (on_rollback_completed_) {
            on_rollback_completed_(registry_, snap);
        }
    }
    
    /**
     * @brief Rolls back to the snapshot with the specified id.
     * 
     * @param id The id of the snapshot to roll back to.
     */
    void rollback(std::size_t id) {
        auto it = std::find_if(snapshots_.begin(), snapshots_.end(), [id](const auto &snap) { return snap.id == id; });
        if (it != snapshots_.end()) {
            rollback(*it);
        }
    }
    
    /**
     * @brief Rolls back to the previous snapshot.
     */
    void rollback_previous() {
        if (snapshots_.size() > 1) {
            rollback(snapshots_[snapshots_.size() - 2]);
        }
    }
    
    /**
     * @brief Returns the list of snapshots.
     * 
     * @return Const reference to the list of snapshots.
     */
    [[nodiscard]] const snapshot_container_type &snapshots() const noexcept {
        return snapshots_;
    }
    
    /**
     * @brief Returns the current settings.
     * 
     * @return Const reference to the settings.
     */
    [[nodiscard]] const history_settings &settings() const noexcept {
        return settings_;
    }
    
    /**
     * @brief Updates the settings.
     * 
     * @param settings The new settings.
     */
    void set_settings(const history_settings &settings) {
        settings_ = settings;
    }
    
    /**
     * @brief Clears all snapshots and change records.
     */
    void clear() {
        snapshots_.clear();
        change_records_.clear();
        next_snapshot_id_ = 1;
        next_timestamp_ = 1;
    }
    
    /**
     * @brief Returns the list of change records.
     * 
     * @return Const reference to the list of change records.
     */
    [[nodiscard]] const change_record_container_type &change_records() const noexcept {
        return change_records_;
    }
    
    /**
     * @brief Returns a sink object for the snapshot created signal.
     * 
     * Use this function to receive notifications whenever a new snapshot is created.
     * 
     * @return A temporary sink object.
     */
    [[nodiscard]] auto on_snapshot_created() noexcept {
        return sink(on_snapshot_created_);
    }
    
    /**
     * @brief Returns a sink object for the rollback starting signal.
     * 
     * Use this function to receive notifications whenever a rollback operation is starting.
     * 
     * @return A temporary sink object.
     */
    [[nodiscard]] auto on_rollback_starting() noexcept {
        return sink(on_rollback_starting_);
    }
    
    /**
     * @brief Returns a sink object for the rollback completed signal.
     * 
     * Use this function to receive notifications whenever a rollback operation is completed.
     * 
     * @return A temporary sink object.
     */
    [[nodiscard]] auto on_rollback_completed() noexcept {
        return sink(on_rollback_completed_);
    }
    
private:
    /**
     * @brief Cleans up old snapshots if needed.
     */
    void cleanup_snapshots() {
        if (settings_.auto_cleanup && settings_.max_snapshots > 0 && snapshots_.size() > settings_.max_snapshots) {
            const auto num_to_remove = snapshots_.size() - settings_.max_snapshots;
            const auto oldest_snapshot_id = snapshots_[num_to_remove].id;
            
            // Clean up snapshots
            snapshots_.erase(snapshots_.begin(), snapshots_.begin() + num_to_remove);
            
            // Clean up corresponding change records
            auto it = std::find_if(change_records_.begin(), change_records_.end(), 
                                 [oldest_snapshot_id](const change_record &rec) {
                                     return rec.snapshot_id >= oldest_snapshot_id;
                                 });
            if (it != change_records_.end()) {
                change_records_.erase(change_records_.begin(), it);
            }
        }
    }
    
    /**
     * @brief Signal handler for entity construction.
     * 
     * @param registry The registry that emitted the signal.
     * @param entity The entity that was constructed.
     */
    void on_entity_construct(registry_type &registry, entity_type entity) {
        if (current_snapshot_id_ > 0) {
            change_record rec;
            rec.type = change_type::CREATE_ENTITY;
            rec.entity = entity;
            rec.snapshot_id = current_snapshot_id_;
            change_records_.push_back(rec);
        }
    }
    
    /**
     * @brief Signal handler for entity destruction.
     * 
     * @param registry The registry that emitted the signal.
     * @param entity The entity that was destroyed.
     */
    void on_entity_destroy(registry_type &registry, entity_type entity) {
        if (current_snapshot_id_ > 0) {
            change_record rec;
            rec.type = change_type::DESTROY_ENTITY;
            rec.entity = entity;
            rec.snapshot_id = current_snapshot_id_;
            change_records_.push_back(rec);
            
            // Clean up component values for this entity
            component_values_.erase(entity);
        }
    }
    
    /**
     * @brief Signal handler for component type addition to registry.
     * 
     * @param registry The registry that emitted the signal.
     * @param component_id The id of the component type that was added.
     */
    void on_component_added(registry_type &registry, id_type component_id) {
        connect_component_signals(component_id);
    }
    
    /**
     * @brief Connects to signals for a specific component type.
     * 
     * @param component_id The id of the component type.
     */
    void connect_component_signals(id_type component_id) {
        auto *storage = registry_.storage(component_id);
        if (!storage) {
            return;
        }

        if (settings_.record_additions) {
            storage->on_construct().connect<&basic_history::on_component_construct>(this, component_id);
        }
        if (settings_.record_removals) {
            storage->on_destroy().connect<&basic_history::on_component_destroy>(this, component_id);
        }
        if (settings_.record_modifications) {
            storage->on_update().connect<&basic_history::on_component_update>(this, component_id);
        }
    }
    
    /**
     * @brief Signal handler for component construction.
     * 
     * @param component_id The id of the component type.
     * @param entity The entity the component was added to.
     * @param component Pointer to the component data.
     */
    void on_component_construct(id_type component_id, entity_type entity, const void *component) {
        if (current_snapshot_id_ > 0) {
            change_record rec;
            rec.type = change_type::ADD_COMPONENT;
            rec.entity = entity;
            rec.component_id = component_id;
            
            // Store new component value
            const auto &type = registry_.type(component_id);
            rec.new_value = basic_any<0u>::create(type, component);
            
            rec.snapshot_id = current_snapshot_id_;
            change_records_.push_back(rec);
            
            // Track component value for future modifications
            component_values_[entity][component_id] = rec.new_value;
        }
    }
    
    /**
     * @brief Signal handler for component destruction.
     * 
     * @param component_id The id of the component type.
     * @param entity The entity the component was removed from.
     * @param component Pointer to the component data.
     */
    void on_component_destroy(id_type component_id, entity_type entity, const void *component) {
        if (current_snapshot_id_ > 0) {
            change_record rec;
            rec.type = change_type::REMOVE_COMPONENT;
            rec.entity = entity;
            rec.component_id = component_id;
            
            // Store old component value
            const auto &type = registry_.type(component_id);
            rec.old_value = basic_any<0u>::create(type, component);
            
            rec.snapshot_id = current_snapshot_id_;
            change_records_.push_back(rec);
            
            // Clean up tracked component value
            component_values_[entity].erase(component_id);
            if (component_values_[entity].empty()) {
                component_values_.erase(entity);
            }
        }
    }
    
    /**
     * @brief Signal handler for component update.
     * 
     * @param component_id The id of the component type.
     * @param entity The entity whose component was updated.
     * @param component Pointer to the component data.
     */
    void on_component_update(id_type component_id, entity_type entity, const void *component) {
        if (current_snapshot_id_ > 0) {
            change_record rec;
            rec.type = change_type::MODIFY_COMPONENT;
            rec.entity = entity;
            rec.component_id = component_id;
            
            // Get old component value from tracking map
            const auto entity_it = component_values_.find(entity);
            if (entity_it != component_values_.end()) {
                const auto comp_it = entity_it->second.find(component_id);
                if (comp_it != entity_it->second.end()) {
                    rec.old_value = comp_it->second;
                }
            }
            
            // Store new component value
            const auto &type = registry_.type(component_id);
            rec.new_value = basic_any<0u>::create(type, component);
            
            rec.snapshot_id = current_snapshot_id_;
            change_records_.push_back(rec);
            
            // Update tracked component value
            component_values_[entity][component_id] = rec.new_value;
        }
    }
    
    /**
     * @brief Registry attached to this history object.
     */
    registry_type &registry_;
    
    /**
     * @brief History settings.
     */
    history_settings settings_;
    
    /**
     * @brief List of snapshots.
     */
    snapshot_container_type snapshots_;
    
    /**
     * @brief List of change records.
     */
    change_record_container_type change_records_;
    
    /**
     * @brief Component value tracking for modify operations.
     */
    std::unordered_map<entity_type, std::unordered_map<id_type, basic_any<0u>>> component_values_;
    
    /**
     * @brief Next snapshot id to assign.
     */
    std::size_t next_snapshot_id_{1};
    
    /**
     * @brief Next timestamp to assign.
     */
    std::size_t next_timestamp_{1};
    
    /**
     * @brief Current active snapshot ID for new change records.
     */
    std::size_t current_snapshot_id_{0};
    
    /**
     * @brief Signal emitted when a snapshot is created.
     */
    sigh<void(registry_type &, const snapshot &)> on_snapshot_created_;
    
    /**
     * @brief Signal emitted when a rollback operation is starting.
     */
    sigh<void(registry_type &, const snapshot &)> on_rollback_starting_;
    
    /**
     * @brief Signal emitted when a rollback operation is completed.
     */
    sigh<void(registry_type &, const snapshot &)> on_rollback_completed_;
    
private:
    /**
     * @brief Applies the reverse of a change record.
     * 
     * @param rec The change record to reverse.
     */
    void apply_reverse_change(const change_record &rec) {
        switch (rec.type) {
            case change_type::CREATE_ENTITY:
                if (registry_.valid(rec.entity)) {
                    registry_.destroy(rec.entity);
                }
                break;
            case change_type::DESTROY_ENTITY:
                registry_.create(rec.entity);
                break;
            case change_type::ADD_COMPONENT:
                if (registry_.storage(rec.component_id) && registry_.storage(rec.component_id)->contains(rec.entity)) {
                    registry_.storage(rec.component_id)->remove(rec.entity);
                }
                break;
            case change_type::REMOVE_COMPONENT:
                if (rec.component_id != 0 && !registry_.storage(rec.component_id)->contains(rec.entity)) {
                    // Reconstruct the component using old_value
                    const auto &type = registry_.type(rec.component_id);
                    registry_.emplace(rec.entity, type, rec.old_value.cast(type));
                    // Track the recreated component value
                    component_values_[rec.entity][rec.component_id] = rec.old_value;
                }
                break;
            case change_type::MODIFY_COMPONENT:
                if (rec.component_id != 0 && registry_.storage(rec.component_id)->contains(rec.entity)) {
                    // Restore the old value
                    const auto &type = registry_.type(rec.component_id);
                    registry_.patch(rec.entity, type, rec.old_value.cast(type));
                    // Update tracked component value
                    component_values_[rec.entity][rec.component_id] = rec.old_value;
                }
                break;
        }
    }
};

/**
 * @brief Alias declaration for the most common use case.
 */
template<typename Entity>
using history = basic_history<Entity>;

} // namespace entt

#endif // ENTT_ENTITY_HISTORY_HPP
