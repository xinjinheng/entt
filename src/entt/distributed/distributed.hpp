#ifndef ENTT_DISTRIBUTED_DISTRIBUTED_HPP
#define ENTT_DISTRIBUTED_DISTRIBUTED_HPP

#include <cstdint>
#include <unordered_map>
#include <vector>
#include <functional>
#include <optional>
#include "../entity/registry.hpp"
#include "../entity/entity.hpp"
#include "../core/type_info.hpp"
#include "../signal/dispatcher.hpp"

namespace entt {

/**
 * @brief 分布式节点接口
 * 定义节点间通信的基本操作
 */
class distributed_node_interface {
public:
    virtual ~distributed_node_interface() = default;

    /**
     * @brief 获取节点ID
     */
    virtual std::uint32_t node_id() const = 0;

    /**
     * @brief 发送消息到指定节点
     */
    virtual void send_message(std::uint32_t target_node, const void *data, std::size_t size) = 0;

    /**
     * @brief 广播消息到所有节点
     */
    virtual void broadcast_message(const void *data, std::size_t size) = 0;

    /**
     * @brief 注册消息处理函数
     */
    using message_handler = std::function<void(std::uint32_t sender, const void *data, std::size_t size)>;
    virtual void register_message_handler(std::uint32_t message_type, message_handler handler) = 0;
};

/**
 * @brief 实体ID映射器
 * 解决不同节点本地实体ID冲突问题
 */
template<typename Entity>
class entity_id_mapper {
    static constexpr auto node_id_bits = 10;
    static constexpr auto local_id_bits = 22;
    static constexpr auto version_bits = 32;
    static constexpr auto node_id_mask = (1ULL << node_id_bits) - 1;
    static constexpr auto local_id_mask = (1ULL << local_id_bits) - 1;
    static constexpr auto version_mask = (1ULL << version_bits) - 1;

public:
    using entity_type = Entity;
    using traits_type = entt_traits<Entity>;
    using global_id_type = std::uint64_t;
    using node_id_type = std::uint16_t;

    /**
     * @brief 构造函数
     */
    explicit entity_id_mapper(std::uint32_t node_id)
        : node_id_{node_id} {}

    /**
     * @brief 将本地实体转换为全局实体ID
     */
    [[nodiscard]] global_id_type to_global(const entity_type local_entt) const {
        const auto local = to_integral(local_entt);
        const auto local_id = (local >> version_bits) & local_id_mask;
        const auto version = local & version_mask;
        return (static_cast<global_id_type>(node_id_) << (local_id_bits + version_bits)) |
               (static_cast<global_id_type>(local_id) << version_bits) |
               static_cast<global_id_type>(version);
    }

    /**
     * @brief 将全局实体ID转换为本地实体
     */
    [[nodiscard]] std::pair<entity_type, std::uint32_t> to_local(const global_id_type global_id) const {
        const auto remote_node_id = static_cast<std::uint32_t>((global_id >> (local_id_bits + version_bits)) & node_id_mask);
        const auto local_id = static_cast<typename traits_type::entity_type>((global_id >> version_bits) & local_id_mask);
        const auto version = static_cast<typename traits_type::version_type>(global_id & version_mask);
        return {traits_type::construct(local_id, version), remote_node_id};
    }

    /**
     * @brief 获取节点ID
     */
    [[nodiscard]] std::uint32_t node_id() const {
        return node_id_;
    }

private:
    std::uint32_t node_id_;
};

/**
 * @brief 可序列化组件标记
 * 用于标记需要跨节点同步的组件
 */
template<typename Component>
struct is_serializable : std::false_type {};

/**
 * @brief 分布式注册表
 * 扩展EnTT注册表以支持分布式功能
 */
template<typename Registry>
class basic_distributed_registry {
public:
    using registry_type = Registry;
    using entity_type = typename registry_type::entity_type;
    using global_id_type = typename entity_id_mapper<entity_type>::global_id_type;

    /**
     * @brief 构造函数
     */
    explicit basic_distributed_registry(distributed_node_interface &node_interface)
        : node_interface_{node_interface},
          id_mapper_{node_interface.node_id()} {
        // 初始化组件类型元数据
        init_component_metadata();
    }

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
     * @brief 创建实体并生成全局ID
     */
    entity_type create() {
        const auto entt = registry_.create();
        const auto global_id = id_mapper_.to_global(entt);
        global_to_local_[global_id] = entt;
        local_to_global_[entt] = global_id;
        
        // 广播实体创建消息
        broadcast_entity_creation(entt, global_id);
        
        return entt;
    }

    /**
     * @brief 销毁实体
     */
    void destroy(const entity_type entt) {
        if(auto it = local_to_global_.find(entt); it != local_to_global_.end()) {
            const auto global_id = it->second;
            
            // 广播实体销毁消息
            broadcast_entity_destroy(global_id);
            
            global_to_local_.erase(global_id);
            local_to_global_.erase(entt);
            registry_.destroy(entt);
        }
    }

    /**
     * @brief 注册可序列化组件
     */
    template<typename Component>
    void register_serializable_component() {
        if constexpr(is_serializable<Component>::value) {
            const auto type_hash = type_hash<Component>::value();
            component_metadata_[type_hash] = {
                type_name<Component>::value(),
                sizeof(Component),
                [](const void *comp) { /* TODO: 实现基于元数据的序列化 */ },
                [](void *comp) { /* TODO: 实现基于元数据的反序列化 */ }
            };
        }
    }

    /**
     * @brief 获取组件所有者
     */
    template<typename Component>
    std::optional<std::uint32_t> get_component_owner(const entity_type entt) const {
        const auto type_hash = type_hash<Component>::value();
        if(auto entity_it = component_owners_.find(entt); entity_it != component_owners_.end()) {
            if(auto comp_it = entity_it->second.find(type_hash); comp_it != entity_it->second.end()) {
                return comp_it->second;
            }
        }
        return std::nullopt;
    }
    
    /**
     * @brief 设置组件所有者
     */
    template<typename Component>
    void set_component_owner(const entity_type entt, std::uint32_t owner_node_id) {
        const auto type_hash = type_hash<Component>::value();
        component_owners_[entt][type_hash] = owner_node_id;
    }
    
    /**
     * @brief 同步组件变更
     */
    template<typename Component>
    void sync_component(const entity_type entt, const Component &component) {
        if constexpr(is_serializable<Component>::value) {
            if(auto it = local_to_global_.find(entt); it != local_to_global_.end()) {
                const auto global_id = it->second;
                // 只允许所有者节点发送组件更新
                const auto owner = get_component_owner<Component>(entt);
                if(owner && *owner == node_interface_.node_id()) {
                    // 发送组件变更消息
                    send_component_update(global_id, type_hash<Component>::value(), &component, sizeof(component));
                }
            }
        }
    }

private:
    /**
     * @brief 组件元数据
     */
    struct component_metadata {
        std::string_view name;
        std::size_t size;
        std::function<void(const void *, std::vector<std::byte> &)> serialize;
        std::function<std::size_t(void *, const std::vector<std::byte> &, std::size_t)> deserialize;
    };

    /**
     * @brief 初始化组件类型元数据
     */
    void init_component_metadata() {
        // 获取所有已注册的元类型
        auto &meta_ctx = entt::locator<entt::meta_ctx>::value_or();
        const auto &meta_types = entt::internal::meta_context::from(meta_ctx).types;
        
        for(auto *const type: meta_types) {
            const entt::meta_type meta_type{meta_ctx, type};
            
            // 只处理组件类型（通常是类类型）
            if(!meta_type.is_class()) {
                continue;
            }
            
            const entt::id_type type_hash = meta_type.id();
            component_metadata &metadata = component_metadata_[type_hash];
            
            // 设置组件名称和大小
            metadata.name = meta_type.name();
            metadata.size = meta_type.size_of();
            
            // 使用元数据系统实现序列化函数
            metadata.serialize = [type_hash](const void *component_data, std::vector<std::byte> &output) {
                const entt::meta_type meta_type = entt::resolve(type_hash);
                const entt::meta_any instance = meta_type.from_void(component_data);
                
                // 遍历所有字段并序列化
                for(auto &&field: meta_type.data()) {
                    if(field.traits<entt::meta_data::is_readonly>()) {
                        continue; // 跳过只读字段
                    }
                    
                    const entt::meta_any value = field.get(instance);
                    // 简单示例：直接复制原始数据
                    // 实际项目中应该使用更高效的序列化方式
                    const void *data = value.data();
                    const std::size_t size = value.type().size_of();
                    
                    output.insert(output.end(), static_cast<const std::byte *>(data), static_cast<const std::byte *>(data) + size);
                }
            };
            
            // 使用元数据系统实现反序列化函数
            metadata.deserialize = [type_hash](void *component_data, const std::vector<std::byte> &input, std::size_t offset) -> std::size_t {
                const entt::meta_type meta_type = entt::resolve(type_hash);
                entt::meta_any instance = meta_type.from_void(component_data);
                
                std::size_t current_offset = offset;
                
                // 遍历所有字段并反序列化
                for(auto &&field: meta_type.data()) {
                    if(field.traits<entt::meta_data::is_readonly>()) {
                        continue; // 跳过只读字段
                    }
                    
                    const entt::meta_type field_type = field.type();
                    const std::size_t field_size = field_type.size_of();
                    
                    if(current_offset + field_size > input.size()) {
                        break; // 数据不足
                    }
                    
                    // 简单示例：直接复制原始数据
                    // 实际项目中应该使用更高效的反序列化方式
                    void *field_data = field.get(instance).data();
                    std::memcpy(field_data, input.data() + current_offset, field_size);
                    
                    current_offset += field_size;
                }
                
                return current_offset;
            };
        }
    }

    /**
     * @brief 广播实体创建消息
     */
    void broadcast_entity_creation(const entity_type entt, const global_id_type global_id) {
        // 实现实体创建广播
        (void)entt;
        (void)global_id;
    }

    /**
     * @brief 广播实体销毁消息
     */
    void broadcast_entity_destroy(const global_id_type global_id) {
        // 实现实体销毁广播
        (void)global_id;
    }

    /**
     * @brief 发送组件更新消息
     */
    void send_component_update(const global_id_type global_id, const id_type component_type, const void *data, std::size_t size) {
        // 实现组件更新发送
        (void)global_id;
        (void)component_type;
        (void)data;
        (void)size;
    }

    distributed_node_interface &node_interface_;
    entity_id_mapper<entity_type> id_mapper_;
    registry_type registry_;
    
    std::unordered_map<global_id_type, entity_type> global_to_local_;
    std::unordered_map<entity_type, global_id_type> local_to_global_;
    std::unordered_map<id_type, component_metadata> component_metadata_;
    
    // 组件所有权映射 (entity -> component_type -> owner_node_id)
    std::unordered_map<entity_type, std::unordered_map<id_type, std::uint32_t>> component_owners_;
};

} // namespace entt

#endif // ENTT_DISTRIBUTED_DISTRIBUTED_HPP