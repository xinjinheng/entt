#include <iostream>
#include <fstream>
#include <vector>
#include <chrono>
#include <thread>
#include <random>
#include "../src/entt/entt.hpp"

// 基础组件
struct Position {
    float x, y, z;
};

struct Rotation {
    float pitch, yaw, roll;
};

// 衍生组件
struct Velocity {
    float x, y, z;
};

struct CollisionState {
    bool collided;
    entt::entity other;
};

// GPU组件
struct TextureSamplerState {
    unsigned int texture_id;
    float u, v;
};

// 游戏系统
class PhysicsSystem {
public:
    void update(entt::Registry &registry, float delta_time) {
        registry.view<Position, Velocity>().each([delta_time](entt::entity entity, Position &pos, Velocity &vel) {
            pos.x += vel.x * delta_time;
            pos.y += vel.y * delta_time;
            pos.z += vel.z * delta_time;
        });
    }
};

class CollisionSystem {
public:
    void update(entt::Registry &registry) {
        auto view = registry.view<Position>();
        
        view.each([&registry, &view](entt::entity entity, Position &pos) {
            bool collided = false;
            entt::entity other = entt::null;
            
            // 简单的碰撞检测
            view.each([&](entt::entity other_entity, Position &other_pos) {
                if(entity != other_entity) {
                    const float dx = pos.x - other_pos.x;
                    const float dy = pos.y - other_pos.y;
                    const float dz = pos.z - other_pos.z;
                    const float distance = std::sqrt(dx*dx + dy*dy + dz*dz);
                    
                    if(distance < 1.0f) {
                        collided = true;
                        other = other_entity;
                        return false; // 停止检查
                    }
                }
                
                return true;
            });
            
            // 更新碰撞状态
            if(registry.has<CollisionState>(entity)) {
                registry.get<CollisionState>(entity).collided = collided;
                registry.get<CollisionState>(entity).other = other;
            } else {
                registry.emplace<CollisionState>(entity, collided, other);
            }
        });
    }
};

class RenderSystem {
public:
    void update(entt::Registry &registry) {
        registry.view<Position, Rotation, TextureSamplerState>().each([](entt::entity entity, Position &pos, Rotation &rot, TextureSamplerState &tex) {
            // 渲染逻辑
            std::cout << "Rendering entity " << entt::to_integral(entity) 
                      << " at (" << pos.x << ", " << pos.y << ", " << pos.z << ")" << std::endl;
        });
    }
};

// 模拟游戏运行
void simulate_game(entt::Registry &registry, int duration_ms) {
    PhysicsSystem physics_system;
    CollisionSystem collision_system;
    RenderSystem render_system;
    
    const auto start_time = std::chrono::high_resolution_clock::now();
    
    while(true) {
        const auto current_time = std::chrono::high_resolution_clock::now();
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            current_time - start_time).count();
            
        if(elapsed_ms >= duration_ms) {
            break;
        }
        
        // 更新系统
        physics_system.update(registry, 0.016f); // 60fps
        collision_system.update(registry);
        render_system.update(registry);
        
        // 模拟一些随机性
        if(elapsed_ms % 500 == 0) {
            std::random_device rd;
            std::mt19937 gen(rd());
            std::uniform_int_distribution<> dis(0, 10);
            
            if(dis(gen) < 3) {
                // 创建一个新实体
                const auto entity = registry.create();
                registry.emplace<Position>(entity, 
                    static_cast<float>(dis(gen) * 10), 
                    static_cast<float>(dis(gen) * 10), 
                    0.0f);
                registry.emplace<Rotation>(entity, 0.0f, 0.0f, 0.0f);
                registry.emplace<Velocity>(entity, 
                    static_cast<float>((dis(gen) - 5) / 10.0f), 
                    static_cast<float>((dis(gen) - 5) / 10.0f), 
                    0.0f);
                registry.emplace<TextureSamplerState>(entity, 0, 0.0f, 0.0f);
                
                std::cout << "Created new entity " << entt::to_integral(entity) << std::endl;
            }
            
            if(dis(gen) < 2 && registry.size() > 0) {
                // 随机销毁一个实体
                const auto entity = registry.data().front();
                registry.destroy(entity);
                
                std::cout << "Destroyed entity " << entt::to_integral(entity) << std::endl;
            }
        }
        
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
}

int main() {
    // 创建注册表
    entt::Registry registry;
    
    // 创建一些初始实体
    for(int i = 0; i < 5; ++i) {
        const auto entity = registry.create();
        registry.emplace<Position>(entity, static_cast<float>(i * 2), static_cast<float>(i * 2), 0.0f);
        registry.emplace<Rotation>(entity, 0.0f, 0.0f, 0.0f);
        registry.emplace<Velocity>(entity, 0.1f, 0.1f, 0.0f);
        registry.emplace<TextureSamplerState>(entity, 0, 0.0f, 0.0f);
    }
    
    // 创建回放分析器
    entt::basic_replay_analyzer analyzer(registry);
    
    // 模拟游戏运行并记录状态
    std::cout << "Simulating game..." << std::endl;
    
    const auto start_time = std::chrono::high_resolution_clock::now();
    
    while(true) {
        const auto current_time = std::chrono::high_resolution_clock::now();
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            current_time - start_time).count();
            
        if(elapsed_ms >= 5000) { // 运行5秒
            break;
        }
        
        // 记录组件状态
        analyzer.record_all_components_state<Position>();
        analyzer.record_all_components_state<Velocity>();
        
        // 更新游戏
        PhysicsSystem physics_system;
        CollisionSystem collision_system;
        RenderSystem render_system;
        
        physics_system.update(registry, 0.016f);
        collision_system.update(registry);
        render_system.update(registry);
        
        // 模拟一些随机性
        if(elapsed_ms % 500 == 0) {
            std::random_device rd;
            std::mt19937 gen(rd());
            std::uniform_int_distribution<> dis(0, 10);
            
            if(dis(gen) < 3 && registry.size() < 15) {
                // 创建一个新实体
                const auto entity = registry.create();
                registry.emplace<Position>(entity, 
                    static_cast<float>(dis(gen) * 10), 
                    static_cast<float>(dis(gen) * 10), 
                    0.0f);
                registry.emplace<Rotation>(entity, 0.0f, 0.0f, 0.0f);
                registry.emplace<Velocity>(entity, 
                    static_cast<float>((dis(gen) - 5) / 10.0f), 
                    static_cast<float>((dis(gen) - 5) / 10.0f), 
                    0.0f);
                registry.emplace<TextureSamplerState>(entity, 0, 0.0f, 0.0f);
                
                std::cout << "Created new entity " << entt::to_integral(entity) << std::endl;
            }
            
            if(dis(gen) < 2 && registry.size() > 0) {
                // 随机销毁一个实体
                const auto entity = registry.data().front();
                registry.destroy(entity);
                
                std::cout << "Destroyed entity " << entt::to_integral(entity) << std::endl;
            }
        }
        
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    
    // 分析组件状态
    std::cout << "\nAnalyzing component states..." << std::endl;
    
    const auto position_results = analyzer.analyze_component_state<Position>();
    const auto position_anomalies = analyzer.detect_component_anomalies<Position>();
    
    std::cout << "Position component analysis results: " << position_results.size() << " points" << std::endl;
    std::cout << "Position component anomalies detected: " << position_anomalies.size() << std::endl;
    
    const auto velocity_results = analyzer.analyze_component_state<Velocity>();
    const auto velocity_anomalies = analyzer.detect_component_anomalies<Velocity>();
    
    std::cout << "Velocity component analysis results: " << velocity_results.size() << " points" << std::endl;
    std::cout << "Velocity component anomalies detected: " << velocity_anomalies.size() << std::endl;
    
    // 导出分析结果
    if(analyzer.export_analysis("replay_analysis.csv")) {
        std::cout << "Analysis exported to replay_analysis.csv" << std::endl;
    } else {
        std::cerr << "Failed to export analysis" << std::endl;
    }
    
    // 创建分层快照
    std::cout << "\nCreating layered snapshot..." << std::endl;
    
    std::ofstream snapshot_file("game_snapshot.dat", std::ios::binary);
    
    if(!snapshot_file.is_open()) {
        std::cerr << "Failed to open snapshot file" << std::endl;
        return 1;
    }
    
    entt::basic_snapshot_layered snapshot{registry};
    
    // 保存基础组件（全量快照）
    snapshot.entities()
        .component<Position>()
        .component<Rotation>()
        .component<TextureSamplerState>();
    
    // 保存衍生组件（依赖链记录）
    snapshot.dependent_entities()
        .component<Velocity>([](const Velocity &vel, auto &archive) {
            // 记录速度依赖于位置组件
            archive("depends_on", "Position");
            archive("value", vel);
        })
        .component<CollisionState>([](const CollisionState &col, auto &archive) {
            // 记录碰撞状态依赖于位置组件
            archive("depends_on", "Position");
            archive("value", col);
        });
    
    // 序列化到文件
    snapshot.serialize(snapshot_file);
    snapshot_file.close();
    
    std::cout << "Snapshot created successfully" << std::endl;
    
    // 模拟一些时间流逝
    std::this_thread::sleep_for(std::chrono::seconds(2));
    
    // 创建一个新的注册表用于回放
    entt::Registry replay_registry;
    
    // 创建冲突日志
    entt::FileConflictLogger conflict_logger("replay_conflicts.log");
    
    // 创建回放修正管理器
    entt::basic_replay_correction_manager correction_manager(replay_registry, conflict_logger);
    
    // 加载快照
    std::cout << "\nLoading snapshot for replay..." << std::endl;
    
    std::ifstream load_snapshot_file("game_snapshot.dat", std::ios::binary);
    
    if(!load_snapshot_file.is_open()) {
        std::cerr << "Failed to open snapshot file" << std::endl;
        return 1;
    }
    
    entt::basic_snapshot_layered_loader loader{replay_registry};
    loader.deserialize(load_snapshot_file);
    load_snapshot_file.close();
    
    std::cout << "Snapshot loaded successfully" << std::endl;
    
    // 检测并修复冲突
    std::cout << "\nDetecting and fixing conflicts..." << std::endl;
    const auto fixed_conflicts = correction_manager.detect_and_fix_conflicts();
    std::cout << "Fixed " << fixed_conflicts << " conflicts" << std::endl;
    
    // 回放游戏状态
    std::cout << "\nReplaying game..." << std::endl;
    simulate_game(replay_registry, 5000);
    
    std::cout << "\nReplay completed" << std::endl;
    
    return 0;
}
