#include <entt/entt.hpp>
#include <iostream>

// 定义可序列化组件
struct position {
    float x, y;
};

struct velocity {
    float dx, dy;
};

// 标记position为可序列化组件
template<>
struct entt::is_serializable<position> : std::true_type {};

// 实现一个简单的节点接口
class simple_node : public entt::distributed_node_interface {
public:
    simple_node(std::uint32_t node_id)
        : node_id_{node_id} {
        std::cout << "Node " << node_id_ << " created" << std::endl;
    }

    std::uint32_t node_id() const override {
        return node_id_;
    }

    void send_message(std::uint32_t target_node, const void *data, std::size_t size) override {
        std::cout << "Node " << node_id_ << " sending message to node " << target_node 
                  << " (size: " << size << " bytes)" << std::endl;
        // 简单打印消息内容
        const auto *msg = static_cast<const char *>(data);
        std::cout << "Message: " << std::string(msg, size) << std::endl;
    }

    void broadcast_message(const void *data, std::size_t size) override {
        std::cout << "Node " << node_id_ << " broadcasting message (size: " << size << " bytes)" << std::endl;
        const auto *msg = static_cast<const char *>(data);
        std::cout << "Message: " << std::string(msg, size) << std::endl;
    }

    void register_message_handler(std::uint32_t message_type, message_handler handler) override {
        handlers_[message_type] = std::move(handler);
        std::cout << "Node " << node_id_ << " registered handler for message type " << message_type << std::endl;
    }

private:
    std::uint32_t node_id_;
    std::unordered_map<std::uint32_t, message_handler> handlers_;
};

int main() {
    // 创建两个节点
    simple_node node1(1);
    simple_node node2(2);
    
    // 创建分布式注册表
    entt::basic_distributed_registry<entt::registry> distributed_registry1(node1);
    entt::basic_distributed_registry<entt::registry> distributed_registry2(node2);
    
    // 注册可序列化组件
    distributed_registry1.register_serializable_component<position>();
    distributed_registry2.register_serializable_component<position>();
    
    // 在节点1上创建实体
    const auto entt1 = distributed_registry1.create();
    distributed_registry1.registry().emplace<position>(entt1, 10.0f, 20.0f);
    distributed_registry1.registry().emplace<velocity>(entt1, 1.0f, 2.0f);
    
    // 同步position组件
    distributed_registry1.sync_component(entt1, distributed_registry1.registry().get<position>(entt1));
    
    // 销毁实体
    distributed_registry1.destroy(entt1);
    
    std::cout << "Distributed ECS example completed" << std::endl;
    
    return 0;
}