#include <entt/entt.hpp>
#include <iostream>

struct position {
    float x, y;
};

struct velocity {
    float dx, dy;
};

int main() {
    // 创建时间线注册表
    entt::basic_timeline_registry<entt::registry> timeline_registry;
    
    // 创建实体
    const auto entt = timeline_registry.create();
    timeline_registry.registry().emplace<position>(entt, 10.0f, 20.0f);
    timeline_registry.registry().emplace<velocity>(entt, 1.0f, 2.0f);
    
    // 更新时间戳
    timeline_registry.timeline().update_timestamp(100);
    
    // 修改组件
    timeline_registry.patch<position>(entt, [](auto &pos) {
        pos.x += 5.0f;
        pos.y += 5.0f;
    });
    
    // 更新时间戳
    timeline_registry.timeline().update_timestamp(200);
    
    // 创建分支
    const auto branch_id = timeline_registry.timeline().fork_timeline(0, "test_branch");
    
    // 切换到分支
    timeline_registry.timeline().switch_timeline(branch_id);
    
    // 在分支上修改组件
    timeline_registry.patch<position>(entt, [](auto &pos) {
        pos.x += 10.0f;
    });
    
    // 更新时间戳
    timeline_registry.timeline().update_timestamp(300);
    
    // 创建另一个分支
    const auto branch_id2 = timeline_registry.timeline().fork_timeline(branch_id, "test_branch_2");
    
    // 打印时间线信息
    std::cout << "Created timeline branches: " << branch_id << " and " << branch_id2 << std::endl;
    std::cout << "Current timestamp: " << timeline_registry.timeline().current_timestamp_ << std::endl;
    
    // 创建一个新的注册表用于回溯
    entt::registry rewind_registry;
    
    // 回溯到时间点150
    timeline_registry.timeline().rewind_to_timestamp(150, rewind_registry);
    
    if(rewind_registry.valid(entt) && rewind_registry.all_of<position>(entt)) {
        const auto &pos = rewind_registry.get<position>(entt);
        std::cout << "Rewound position at timestamp 150: x=" << pos.x << ", y=" << pos.y << std::endl;
    }
    
    std::cout << "Timeline example completed" << std::endl;
    
    return 0;
}