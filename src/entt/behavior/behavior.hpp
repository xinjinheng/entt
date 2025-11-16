#ifndef ENTT_BEHAVIOR_BEHAVIOR_HPP
#define ENTT_BEHAVIOR_BEHAVIOR_HPP

#include <cstdint>
#include <unordered_map>
#include <vector>
#include <memory>
#include <functional>
#include <variant>
#include "../entity/registry.hpp"
#include "../entity/entity.hpp"
#include "../entity/relation.hpp"
#include "../core/type_info.hpp"
#include "../container/dense_map.hpp"

namespace entt {

/**
 * @brief 行为树节点状态
 */
enum class behavior_node_status {
    RUNNING,    // 运行中
    SUCCESS,    // 成功
    FAILURE,    // 失败
    ABORTED     // 被中断
};

/**
 * @brief 行为树节点类型
 */
enum class behavior_node_type {
    CONDITION,  // 条件节点
    ACTION,     // 动作节点
    SELECTOR,   // 选择节点
    SEQUENCE,   // 序列节点
    DECORATOR,  // 装饰节点
    PARALLEL    // 并行节点
};

/**
 * @brief 行为树节点基类
 */
struct behavior_node {
    behavior_node_type type;
    std::uint32_t priority{0};
    bool active{true};
    
    // 代理实体
    entity agent{entt::null};
    
    behavior_node(behavior_node_type type)
        : type(type) {}
};

/**
 * @brief 条件节点组件
 * 条件节点返回布尔值，决定行为树的执行路径
 */
template<typename Condition>
struct condition_node : behavior_node {
    using condition_func = std::function<bool(const Condition &, const entity)>;
    
    condition_func condition;
    
    condition_node(condition_func cond)
        : behavior_node(behavior_node_type::CONDITION), condition(std::move(cond)) {}
};

/**
 * @brief 动作节点组件
 * 动作节点执行具体的操作
 */
template<typename Action>
struct action_node : behavior_node {
    using action_func = std::function<behavior_node_status(Action &, entity)>;
    
    action_func action;
    behavior_node_status status{behavior_node_status::RUNNING};
    
    action_node(action_func act)
        : behavior_node(behavior_node_type::ACTION), action(std::move(act)) {}
};

/**
 * @brief 选择节点组件
 * 选择节点依次执行子节点，直到找到一个成功的节点
 */
struct selector_node : behavior_node {
    std::size_t current_child{0};
    
    selector_node()
        : behavior_node(behavior_node_type::SELECTOR) {}
};

/**
 * @brief 序列节点组件
 * 序列节点依次执行子节点，直到找到一个失败的节点
 */
struct sequence_node : behavior_node {
    std::size_t current_child{0};
    
    sequence_node()
        : behavior_node(behavior_node_type::SEQUENCE) {}
};

/**
 * @brief 并行节点组件
 * 并行节点同时执行所有子节点
 */
struct parallel_node : behavior_node {
    enum class policy {
        REQUIRE_ALL,   // 所有子节点成功才算成功
        REQUIRE_ONE    // 至少一个子节点成功就算成功
    };
    
    policy success_policy{policy::REQUIRE_ALL};
    policy failure_policy{policy::REQUIRE_ONE};
    
    parallel_node(policy success_pol = policy::REQUIRE_ALL, policy failure_pol = policy::REQUIRE_ONE)
        : behavior_node(behavior_node_type::PARALLEL), success_policy(success_pol), failure_policy(failure_pol) {}
};

/**
 * @brief 行为树根节点组件
 * 每个智能实体有一个行为树根节点
 */
struct behavior_tree_root {
    entity root_node;
    behavior_node_status status{behavior_node_status::RUNNING};
};

/**
 * @brief 行为树子节点关系
 * 用于表示节点间的父子关系
 */
struct behavior_child_node {};

/**
 * @brief 行为树管理器
 * 负责管理和执行所有实体的行为树
 */
class behavior_tree_manager {
    using registry_type = basic_registry<entity>;
    using entity_type = registry_type::entity_type;
    using relation_type = relation<behavior_child_node>;

public:
    /**
     * @brief 构造函数
     */
    explicit behavior_tree_manager(registry_type &registry)
        : registry_{registry} {}

    /**
     * @brief 执行行为树更新
     */
    void update() {
        // 获取所有行为树实体
        auto view = registry_.view<behavior_tree_root>();
        
        for(auto entt : view) {
            auto &root = view.get<behavior_tree_root>(entt);
            root.status = execute_node(entt, root.root_node);
        }
    }

    /**
     * @brief 执行单个节点（迭代版本）
     */
    behavior_node_status execute_node(const entity_type agent, const entity_type node) {
        if(!registry_.valid(node) || !registry_.all_of<behavior_node>(node)) {
            return behavior_node_status::FAILURE;
        }
        
        // 使用栈来模拟递归调用
        std::stack<std::pair<entity_type, bool>> node_stack;
        node_stack.emplace(node, false); // false 表示未执行
        
        while(!node_stack.empty()) {
            auto &[current_node, executed] = node_stack.top();
            
            if(!registry_.valid(current_node) || !registry_.all_of<behavior_node>(current_node)) {
                node_stack.pop();
                continue;
            }
            
            const auto &base_node = registry_.get<behavior_node>(current_node);
            
            if(!base_node.active) {
                node_stack.pop();
                continue;
            }
            
            if(!executed) {
                switch(base_node.type) {
                    case behavior_node_type::CONDITION:
                        // 直接执行条件节点
                        node_stack.pop();
                        return execute_condition_node(agent, current_node);
                    case behavior_node_type::ACTION:
                        // 直接执行动作节点
                        node_stack.pop();
                        return execute_action_node(agent, current_node);
                    case behavior_node_type::SELECTOR:
                    case behavior_node_type::SEQUENCE:
                    case behavior_node_type::PARALLEL:
                        // 标记为已执行，将执行结果压入栈中
                        executed = true;
                        break;
                    default:
                        node_stack.pop();
                        continue;
                }
            } else {
                // 执行已标记的节点
                node_stack.pop();
                
                switch(base_node.type) {
                    case behavior_node_type::SELECTOR:
                        return execute_selector_node(agent, current_node);
                    case behavior_node_type::SEQUENCE:
                        return execute_sequence_node(agent, current_node);
                    case behavior_node_type::PARALLEL:
                        return execute_parallel_node(agent, current_node);
                    default:
                        continue;
                }
            }
        }
        
        return behavior_node_status::FAILURE;
    }

    /**
     * @brief 创建行为树
     */
    entity_type create_behavior_tree(const entity_type root_node) {
        const auto entt = registry_.create();
        registry_.emplace<behavior_tree_root>(entt, root_node);
        return entt;
    }

    /**
     * @brief 添加子节点
     */
    void add_child_node(const entity_type parent, const entity_type child) {
        registry_.emplace<relation_type>(parent, child);
    }

    /**
     * @brief 移除子节点
     */
    void remove_child_node(const entity_type parent, const entity_type child) {
        registry_.erase<relation_type>(parent, child);
    }

    /**
     * @brief 获取子节点列表
     */
    std::vector<entity_type> get_children(const entity_type parent) const {
        std::vector<entity_type> children;
        
        if(auto *rel = registry_.try_get<relation_type>(parent); rel != nullptr) {
            for(auto child : *rel) {
                children.push_back(child);
            }
        }
        
        return children;
    }

private:
    /**
     * @brief 执行条件节点
     */
    behavior_node_status execute_condition_node(const entity_type agent, const entity_type node) {
        // 动态调用条件节点的执行函数
        // TODO: 实现基于元编程的条件节点执行
        (void)agent;
        (void)node;
        return behavior_node_status::FAILURE;
    }

    /**
     * @brief 执行动作节点
     */
    behavior_node_status execute_action_node(const entity_type agent, const entity_type node) {
        // 动态调用动作节点的执行函数
        // TODO: 实现基于元编程的动作节点执行
        (void)agent;
        (void)node;
        return behavior_node_status::RUNNING;
    }

    /**
     * @brief 执行选择节点
     */
    behavior_node_status execute_selector_node(const entity_type agent, const entity_type node) {
        auto &selector = registry_.get<selector_node>(node);
        auto children = get_children(node);
        
        if(children.empty()) {
            return behavior_node_status::FAILURE;
        }
        
        // 执行当前子节点
        while(selector.current_child < children.size()) {
            const auto status = execute_node(agent, children[selector.current_child]);
            
            if(status == behavior_node_status::SUCCESS) {
                selector.current_child = 0;
                return behavior_node_status::SUCCESS;
            } else if(status == behavior_node_status::RUNNING) {
                return behavior_node_status::RUNNING;
            } else {
                // 失败，尝试下一个子节点
                ++selector.current_child;
            }
        }
        
        // 所有子节点都失败
        selector.current_child = 0;
        return behavior_node_status::FAILURE;
    }

    /**
     * @brief 执行序列节点
     */
    behavior_node_status execute_sequence_node(const entity_type agent, const entity_type node) {
        auto &sequence = registry_.get<sequence_node>(node);
        auto children = get_children(node);
        
        if(children.empty()) {
            return behavior_node_status::SUCCESS;
        }
        
        // 执行当前子节点
        while(sequence.current_child < children.size()) {
            const auto status = execute_node(agent, children[sequence.current_child]);
            
            if(status == behavior_node_status::FAILURE) {
                sequence.current_child = 0;
                return behavior_node_status::FAILURE;
            } else if(status == behavior_node_status::RUNNING) {
                return behavior_node_status::RUNNING;
            } else {
                // 成功，尝试下一个子节点
                ++sequence.current_child;
            }
        }
        
        // 所有子节点都成功
        sequence.current_child = 0;
        return behavior_node_status::SUCCESS;
    }

    /**
     * @brief 执行并行节点
     */
    behavior_node_status execute_parallel_node(const entity_type agent, const entity_type node) {
        auto &parallel = registry_.get<parallel_node>(node);
        auto children = get_children(node);
        
        if(children.empty()) {
            return behavior_node_status::SUCCESS;
        }
        
        std::size_t success_count = 0;
        std::size_t failure_count = 0;
        
        for(auto child : children) {
            const auto status = execute_node(agent, child);
            
            if(status == behavior_node_status::SUCCESS) {
                ++success_count;
            } else if(status == behavior_node_status::FAILURE) {
                ++failure_count;
            }
        }
        
        // 检查失败策略
        if(parallel.failure_policy == parallel_node::policy::REQUIRE_ONE && failure_count > 0) {
            return behavior_node_status::FAILURE;
        } else if(parallel.failure_policy == parallel_node::policy::REQUIRE_ALL && failure_count == children.size()) {
            return behavior_node_status::FAILURE;
        }
        
        // 检查成功策略
        if(parallel.success_policy == parallel_node::policy::REQUIRE_ONE && success_count > 0) {
            return behavior_node_status::SUCCESS;
        } else if(parallel.success_policy == parallel_node::policy::REQUIRE_ALL && success_count == children.size()) {
            return behavior_node_status::SUCCESS;
        }
        
        // 仍在运行
        return behavior_node_status::RUNNING;
    }

    registry_type &registry_;
};

/**
 * @brief 行为树注册表
 * 扩展EnTT注册表以支持行为树功能
 */
template<typename Registry>
class basic_behavior_registry {
public:
    using registry_type = Registry;
    using entity_type = typename registry_type::entity_type;

    /**
     * @brief 构造函数
     */
    basic_behavior_registry()
        : behavior_manager_{registry_} {}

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
     * @brief 获取行为树管理器
     */
    behavior_tree_manager &behavior() {
        return behavior_manager_;
    }

    /**
     * @brief 获取行为树管理器（只读）
     */
    const behavior_tree_manager &behavior() const {
        return behavior_manager_;
    }

private:
    registry_type registry_;
    behavior_tree_manager behavior_manager_;
};

} // namespace entt

#endif // ENTT_BEHAVIOR_BEHAVIOR_HPP