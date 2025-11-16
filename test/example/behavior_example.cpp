#include <entt/entt.hpp>
#include <iostream>
#include <thread>
#include <chrono>

// 定义组件
struct enemy {
    float health;
};

struct player {
    float x, y;
    float health;
};

struct weapon {
    float damage;
    float range;
};

int main() {
    // 创建行为树注册表
    entt::basic_behavior_registry<entt::registry> behavior_registry;
    
    // 创建智能实体（敌人）
    const auto enemy_entt = behavior_registry.create();
    behavior_registry.registry().emplace<enemy>(enemy_entt, 100.0f);
    behavior_registry.registry().emplace<position>(enemy_entt, 50.0f, 50.0f);
    behavior_registry.registry().emplace<weapon>(enemy_entt, 10.0f, 20.0f);
    
    // 创建行为树节点
    // 创建条件节点：检查是否有玩家在范围内
    const auto cond_node = behavior_registry.create();
    // 创建动作节点：攻击玩家
    const auto act_node = behavior_registry.create();
    // 创建选择节点
    const auto selector_node = behavior_registry.create();
    behavior_registry.registry().emplace<entt::selector_node>(selector_node);
    
    // 创建行为树
    const auto tree = behavior_registry.behavior().create_behavior_tree(selector_node);
    
    // 添加子节点
    behavior_registry.behavior().add_child_node(selector_node, cond_node);
    behavior_registry.behavior().add_child_node(selector_node, act_node);
    
    // 执行行为树更新
    for(int i = 0; i < 10; ++i) {
        std::cout << "Frame " << i << ": Executing behavior tree..." << std::endl;
        behavior_registry.behavior().update();
        
        // 简单模拟游戏循环延迟
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    
    std::cout << "Behavior tree example completed" << std::endl;
    
    return 0;
}