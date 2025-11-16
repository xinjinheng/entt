#ifndef ENTT_TIMELINE_TIMELINE_HPP
#define ENTT_TIMELINE_TIMELINE_HPP

#include <cstdint>
#include <unordered_map>
#include <vector>
#include <memory>
#include <variant>
#include <functional>
#include "../entity/registry.hpp"
#include "../entity/entity.hpp"
#include "../entity/relation.hpp"
#include "../core/type_info.hpp"
#include "../container/dense_map.hpp"

namespace entt {

/**
 * @brief 时间线快照类型
 */
enum class timeline_snapshot_type {
    FULL,       // 全量快照
    INCREMENTAL // 增量快照
};

/**
 * @brief 组件变更记录
 */
struct component_change_record {
    id_type component_type;
    std::uint64_t timestamp;
    timeline_snapshot_type type;
    
    // 字段级别的增量变更记录
    struct field_change {
        id_type field_id;
        std::vector<std::byte> old_value;
        std::vector<std::byte> new_value;
        
        field_change(id_type field_id, std::span<const std::byte> old_val, std::span<const std::byte> new_val)
            : field_id(field_id), old_value(old_val.begin(), old_val.end()), new_value(new_val.begin(), new_val.end()) {}
    };
    
    std::vector<field_change> field_changes;
    
    // 构造函数：全量更新
    component_change_record(id_type component_type, std::uint64_t ts, std::vector<std::byte> data, timeline_snapshot_type type)
        : component_type(component_type), timestamp(ts), type(type) {
        // 保留全量更新的支持，用于第一次创建组件
        // TODO: 实现字段级变更记录的转换
    }
    
    // 构造函数：增量更新
    component_change_record(id_type component_type, std::uint64_t ts, std::vector<field_change> changes)
        : component_type(component_type), timestamp(ts), type(timeline_snapshot_type::INCREMENTAL), field_changes(std::move(changes)) {}
};

/**
 * @brief 实体关系记录
 */
struct entity_relation_record {
    typename basic_registry<entity>::entity_type from;
    typename basic_registry<entity>::entity_type to;
    id_type relation_type;
    std::vector<std::byte> data;
    std::uint64_t timestamp;
    bool is_destroyed{false};
};

/**
 * @brief 实体状态记录
 */
struct entity_state_record {
    typename basic_registry<entity>::entity_type entity;
    std::vector<component_change_record> component_changes;
    std::uint64_t created_timestamp;
    std::optional<std::uint64_t> destroyed_timestamp;
};

/**
 * @brief 时间线节点
 */
struct timeline_node {
    std::uint64_t timeline_id;
    std::uint64_t parent_id;
    std::uint64_t branch_point_timestamp;
    std::string name;
    
    // 该分支的实体状态记录
    std::unordered_map<typename basic_registry<entity>::entity_type, entity_state_record> entity_records;
    
    // 该分支的实体关系记录
    std::vector<entity_relation_record> relation_records;
    
    // 引用计数，用于共享未变更的数据
    std::atomic<std::uint32_t> ref_count;
    
    timeline_node(std::uint64_t id, std::uint64_t parent, std::uint64_t branch_ts, std::string_view name)
        : timeline_id(id), parent_id(parent), branch_point_timestamp(branch_ts), name(name), ref_count(1) {}
};

/**
 * @brief 时间线管理器
 */
class timeline_manager {
    using registry_type = basic_registry<entity>;
    using entity_type = registry_type::entity_type;
    using component_type = id_type;

public:
    /**
     * @brief 构造函数
     */
    explicit timeline_manager(registry_type &main_registry)
        : main_registry_{main_registry}, next_timeline_id_{1}, current_timestamp_{0} {
        // 创建主时间线
        main_timeline_ = create_timeline_node(0, 0, 0, "main");
        current_timeline_ = main_timeline_;
    }

    /**
     * @brief 更新时间戳
     */
    void update_timestamp(std::uint64_t delta) {
        current_timestamp_ += delta;
    }

    /**
     * @brief 创建时间线分支
     */
    std::uint64_t fork_timeline(std::uint64_t parent_id = 0, std::string_view name = "") {
        if(parent_id == 0) {
            parent_id = main_timeline_->timeline_id;
        }
        
        const auto new_id = next_timeline_id_++;
        const auto node = create_timeline_node(new_id, parent_id, current_timestamp_, name);
        
        timeline_nodes_[new_id] = node;
        
        return new_id;
    }

    /**
     * @brief 切换到指定时间线
     */
    bool switch_timeline(std::uint64_t timeline_id) {
        if(auto it = timeline_nodes_.find(timeline_id); it != timeline_nodes_.end()) {
            current_timeline_ = it->second;
            return true;
        }
        return false;
    }

    /**
     * @brief 回溯到指定时间点
     */
    void rewind_to_timestamp(std::uint64_t timestamp, registry_type &target_registry) {
        // 清理目标注册表
        target_registry.clear();
        
        // 从根节点开始重建状态
        build_state_from_node(main_timeline_, timestamp, target_registry);
        
        // 应用当前分支的变更
        build_state_from_node(current_timeline_, timestamp, target_registry);
    }

    /**
     * @brief 合并时间线分支
     */
    bool merge_timeline(std::uint64_t source_timeline_id, std::uint64_t target_timeline_id, 
                       std::function<bool(const entity_type, const entity_state_record &, const entity_state_record &)> conflict_resolver = {}) {
        // 检查时间线是否存在
        auto source_it = timeline_nodes_.find(source_timeline_id);
        auto target_it = timeline_nodes_.find(target_timeline_id);
        
        if(source_it == timeline_nodes_.end() || target_it == timeline_nodes_.end()) {
            return false;
        }
        
        auto &source_node = source_it->second;
        auto &target_node = target_it->second;
        
        // 构建依赖图
        std::unordered_map<entity_type, std::unordered_set<entity_type>> dependency_graph;
        
        // 收集源时间线和目标时间线的实体状态记录
        std::unordered_map<entity_type, const entity_state_record *> source_records;
        std::unordered_map<entity_type, const entity_state_record *> target_records;
        
        for(const auto &[entt, record] : source_node->entity_records) {
            source_records[entt] = &record;
        }
        
        for(const auto &[entt, record] : target_node->entity_records) {
            target_records[entt] = &record;
        }
        
        // 检查冲突并构建依赖图
        std::unordered_map<entity_type, std::pair<const entity_state_record *, const entity_state_record *>> conflicts;
        
        for(const auto &[entt, source_record] : source_records) {
            if(auto target_record_it = target_records.find(entt); target_record_it != target_records.end()) {
                // 同一实体在两个时间线都有记录
                const auto &target_record = target_record_it->second;
                
                // 检查是否有冲突的组件变更
                bool has_conflict = false;
                
                // 比较组件变更记录
                // TODO: 实现更精细的冲突检测
                
                if(has_conflict) {
                    conflicts[entt] = {source_record, target_record};
                }
            }
        }
        
        // 解决循环依赖
        // TODO: 实现基于依赖图的自动冲突消解算法
        
        // 应用合并结果
        // TODO: 实现合并结果的应用
        
        return true;
    }

    /**
     * @brief 记录组件变更
     */
    template<typename Component>
    void record_component_change(const entity_type entt, const Component &component, timeline_snapshot_type type = timeline_snapshot_type::INCREMENTAL) {
        const auto component_type = type_hash<Component>::value();
        
        // 序列化组件数据
        std::vector<std::byte> data(sizeof(Component));
        std::memcpy(data.data(), &component, sizeof(Component));
        
        // 创建变更记录
        component_change_record record{
            component_type,
            current_timestamp_,
            std::move(data),
            type
        };
        
        // 查找或创建实体状态记录
        auto &entity_records = current_timeline_->entity_records;
        auto &entity_record = entity_records[entt];
        
        if(entity_record.created_timestamp == 0) {
            entity_record.created_timestamp = current_timestamp_;
        }
        
        entity_record.component_changes.push_back(std::move(record));
    }

    /**
     * @brief 记录实体创建
     */
    void record_entity_creation(const entity_type entt) {
        auto &entity_records = current_timeline_->entity_records;
        entity_records[entt] = {entt, {}, current_timestamp_, std::nullopt};
    }

    /**
     * @brief 记录实体销毁
     */
    void record_entity_destroy(const entity_type entt) {
        if(auto &entity_records = current_timeline_->entity_records;
           auto it = entity_records.find(entt); it != entity_records.end()) {
            it->second.destroyed_timestamp = current_timestamp_;
        }
    }

private:
    /**
     * @brief 创建时间线节点
     */
    std::shared_ptr<timeline_node> create_timeline_node(std::uint64_t id, std::uint64_t parent, std::uint64_t branch_ts, std::string_view name) {
        return std::make_shared<timeline_node>(id, parent, branch_ts, name);
    }

    /**
     * @brief 从节点构建状态
     */
    void build_state_from_node(const std::shared_ptr<timeline_node> &node, std::uint64_t timestamp, registry_type &target_registry) {
        if(!node) {
            return;
        }
        
        // 如果是分支节点，先构建父节点的状态
        if(node->parent_id != 0 && node->branch_point_timestamp <= timestamp) {
            build_state_from_node(timeline_nodes_[node->parent_id], timestamp, target_registry);
        }
        
        // 应用当前节点的实体状态
        for(const auto &[entt, record] : node->entity_records) {
            // 如果实体在目标时间点已销毁，跳过
            if(record.destroyed_timestamp && *record.destroyed_timestamp <= timestamp) {
                continue;
            }
            
            // 如果实体在目标时间点之后创建，跳过
            if(record.created_timestamp > timestamp) {
                continue;
            }
            
            // 创建实体
            const auto target_entt = target_registry.create(entt);
            
            // 应用组件变更
            for(const auto &change : record.component_changes) {
                if(change.timestamp > timestamp) {
                    continue;
                }
                
                // 反序列化并添加组件
                // TODO: 实现组件反序列化
            }
        }
        
        // 应用当前节点的实体关系
        for(const auto &relation_record : node->relation_records) {
            if(relation_record.timestamp > timestamp) {
                continue;
            }
            
            // 检查源实体和目标实体是否都存在且未销毁
            const auto source_it = node->entity_records.find(relation_record.from);
            const auto target_it = node->entity_records.find(relation_record.to);
            
            if(source_it != node->entity_records.end() && target_it != node->entity_records.end()) {
                const auto &source_record = source_it->second;
                const auto &target_record = target_it->second;
                
                // 检查实体是否在目标时间点存在
                if((!source_record.destroyed_timestamp || *source_record.destroyed_timestamp > timestamp) && 
                   (!target_record.destroyed_timestamp || *target_record.destroyed_timestamp > timestamp)) {
                    
                    if(!relation_record.is_destroyed) {
                        // 创建实体关系
                        // TODO: 实现实体关系反序列化和创建
                    } else {
                        // 销毁实体关系
                        // TODO: 实现实体关系销毁
                    }
                }
            }
        }
    }

    registry_type &main_registry_;
    std::uint64_t next_timeline_id_;
    std::uint64_t current_timestamp_;
    
    std::shared_ptr<timeline_node> main_timeline_;
    std::shared_ptr<timeline_node> current_timeline_;
    
    std::unordered_map<std::uint64_t, std::shared_ptr<timeline_node>> timeline_nodes_;
    std::unordered_map<component_type, std::function<void(registry_type &, const entity_type, const std::vector<std::byte> &)>> component_deserializers_;
};

/**
 * @brief 时间线注册表
 * 扩展EnTT注册表以支持时间线功能
 */
template<typename Registry>
class basic_timeline_registry {
public:
    using registry_type = Registry;
    using entity_type = typename registry_type::entity_type;

    /**
     * @brief 构造函数
     */
    basic_timeline_registry()
        : timeline_manager_{registry_} {}

    /**
     * @brief 获取底层注册表
     */
    registry_type &registry() {
        return registry_;
    }

    /**
     * @brief 获取底层注册表（只读）
     */
    const registry_type &registry() const {
        return registry_;
    }

    /**
     * @brief 获取时间线管理器
     */
    timeline_manager &timeline() {
        return timeline_manager_;
    }

    /**
     * @brief 获取时间线管理器（只读）
     */
    const timeline_manager &timeline() const {
        return timeline_manager_;
    }

    /**
     * @brief 创建实体并记录到时间线
     */
    entity_type create() {
        const auto entt = registry_.create();
        timeline_manager_.record_entity_creation(entt);
        return entt;
    }

    /**
     * @brief 销毁实体并记录到时间线
     */
    void destroy(const entity_type entt) {
        timeline_manager_.record_entity_destroy(entt);
        registry_.destroy(entt);
    }

    /**
     * @brief 为实体赋值组件并记录到时间线
     */
    template<typename Component, typename... Args>
    decltype(auto) emplace(Args &&...args) {
        auto &&comp = registry_.emplace<Component>(std::forward<Args>(args)...);
        // 记录组件变更
        timeline_manager_.record_component_change(std::get<0>(std::forward_as_tuple(std::forward<Args>(args)...)), comp);
        return std::forward<decltype(comp)>(comp);
    }

    /**
     * @brief 更新组件并记录到时间线
     */
    template<typename Component, typename... Args>
    void patch(const entity_type entt, Args &&...args) {
        registry_.patch<Component>(entt, std::forward<Args>(args)...);
        // 记录组件变更
        const auto &comp = registry_.get<Component>(entt);
        timeline_manager_.record_component_change(entt, comp);
    }

private:
    registry_type registry_;
    timeline_manager timeline_manager_;
};

} // namespace entt

#endif // ENTT_TIMELINE_TIMELINE_HPP