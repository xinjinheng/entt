#include <entt/entt.hpp>
#include <entt/distributed/distributed.hpp>

// 定义一个测试组件
struct TestComponent {
    int id;
    float value;
    std::string name;
};

// 定义一个分布式节点接口
class TestNodeInterface : public entt::distributed::distributed_node_interface {
public:
    TestNodeInterface() : node_id_(1) {}
    
    std::uint32_t get_node_id() const override {
        return node_id_;
    }
    
    void send_message(std::uint32_t target_node_id, const std::vector<std::byte> &message) override {
        // 简单实现：打印消息
        std::cout << "Sending message to node " << target_node_id << std::endl;
    }
    
    void broadcast_message(const std::vector<std::byte> &message) override {
        // 简单实现：打印消息
        std::cout << "Broadcasting message" << std::endl;
    }
    
    void poll_messages() override {
        // 简单实现：什么都不做
    }
    
private:
    std::uint32_t node_id_;
};

int main() {
    // 创建一个分布式registry
    TestNodeInterface node_interface;
    entt::distributed::basic_distributed_registry<entt::registry, TestNodeInterface> distributed_registry(node_interface);
    
    // 注册测试组件的元数据
    entt::meta<TestComponent>()
        .type("TestComponent")
        .data<&TestComponent::id>("id")
        .data<&TestComponent::value>("value")
        .data<&TestComponent::name>("name");
    
    // 初始化组件元数据
    distributed_registry.init_component_metadata();
    
    // 创建一个实体
    entt::entity entity = distributed_registry.create();
    
    // 设置组件
    TestComponent &component = distributed_registry.emplace<TestComponent>(entity);
    component.id = 42;
    component.value = 3.14f;
    component.name = "test";
    
    // 序列化组件
    std::vector<std::byte> serialized_data;
    const entt::id_type component_type = entt::type_hash<TestComponent>::value;
    auto it = distributed_registry.component_metadata_.find(component_type);
    if(it != distributed_registry.component_metadata_.end()) {
        const component_metadata &metadata = it->second;
        metadata.serialize(&component, serialized_data);
        std::cout << "Serialized component: " << metadata.name << ", size = " << serialized_data.size() << " bytes" << std::endl;
    }
    
    // 反序列化组件
    TestComponent deserialized_component;
    it = distributed_registry.component_metadata_.find(component_type);
    if(it != distributed_registry.component_metadata_.end()) {
        const component_metadata &metadata = it->second;
        std::size_t bytes_used = metadata.deserialize(&deserialized_component, serialized_data, 0);
        std::cout << "Deserialized component: id = " << deserialized_component.id << ", value = " << deserialized_component.value << ", name = " << deserialized_component.name << " (used " << bytes_used << " bytes)" << std::endl;
    }
    
    return 0;
}