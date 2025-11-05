#ifndef ENTT_ENTITY_REPLAY_CORRECTION_HPP
#define ENTT_ENTITY_REPLAY_CORRECTION_HPP

#include <cstddef>
#include <iterator>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>
#include <memory>
#include <unordered_map>
#include <string>
#include <functional>
#include <optional>
#include <fstream>
#include <chrono>
#include "../config/config.h"
#include "../container/dense_map.hpp"
#include "../core/type_traits.hpp"
#include "../core/hashed_string.hpp"
#include "../core/any.hpp"
#include "../signal/delegate.hpp"
#include "entity.hpp"
#include "fwd.hpp"
#include "view.hpp"
#include "registry.hpp"

namespace entt {

/**
 * @brief 冲突类型
 */
enum class ConflictType {
    ENTITY_DESTROYED_BUT_COMPONENT_EXISTS,  // 实体已销毁但组件状态存在
    COMPONENT_STATE_MISMATCH,               // 组件状态与系统预期不符
    INVALID_ENTITY_REFERENCE,               // 实体引用无效
    DUPLICATE_ENTITY,                       // 实体重复
    MISSING_REQUIRED_COMPONENT,             // 缺少必要的组件
    OTHER                                   // 其他冲突
};

/**
 * @brief 冲突信息
 */
struct ConflictInfo {
    ConflictType type;                      // 冲突类型
    entity_type entity;                     // 相关实体
    id_type component_type;                 // 相关组件类型
    std::string description;                // 冲突描述
    std::chrono::system_clock::time_point timestamp;  // 冲突发生时间
};

/**
 * @brief 修正指令类型
 */
enum class CorrectionType {
    DESTROY_ENTITY,                         // 销毁实体
    REMOVE_COMPONENT,                       // 移除组件
    UPDATE_COMPONENT,                       // 更新组件状态
    CREATE_ENTITY,                          // 创建实体
    ADD_COMPONENT,                          // 添加组件
    RESOLVE_REFERENCE,                      // 解析实体引用
    OTHER                                   // 其他修正
};

/**
 * @brief 修正指令
 */
struct Correction {
    CorrectionType type;                    // 修正类型
    entity_type entity;                     // 相关实体
    id_type component_type;                 // 相关组件类型
    std::any data;                          // 修正数据
    std::string description;                // 修正描述
};

/**
 * @brief 冲突日志接口
 * 所有冲突日志实现都应该继承自这个接口
 */
class ConflictLogger {
public:
    virtual ~ConflictLogger() = default;
    
    /**
     * @brief 记录冲突
     * @param info 冲突信息
     */
    virtual void log_conflict(const ConflictInfo &info) = 0;
    
    /**
     * @brief 记录修正
     * @param correction 修正指令
     * @param info 相关冲突信息
     */
    virtual void log_correction(const Correction &correction, const ConflictInfo &info) = 0;
};

/**
 * @brief 文件冲突日志
 */
class FileConflictLogger : public ConflictLogger {
public:
    /**
     * @brief 构造函数
     * @param filename 日志文件名
     */
    explicit FileConflictLogger(const std::string &filename);
    
    /**
     * @brief 记录冲突
     * @param info 冲突信息
     */
    void log_conflict(const ConflictInfo &info) override;
    
    /**
     * @brief 记录修正
     * @param correction 修正指令
     * @param info 相关冲突信息
     */
    void log_correction(const Correction &correction, const ConflictInfo &info) override;
    
private:
    std::ofstream log_file;
};

/**
 * @brief 系统行为修正器接口
 * 所有系统行为修正器都应该继承自这个接口
 */
class SystemCorrector {
public:
    virtual ~SystemCorrector() = default;
    
    /**
     * @brief 检测冲突
     * @param registry 注册表
     * @param info 冲突信息
     * @return 是否检测到冲突
     */
    virtual bool detect_conflict(const Registry &registry, ConflictInfo &info) = 0;
    
    /**
     * @brief 生成修正指令
     * @param registry 注册表
     * @param info 冲突信息
     * @return 修正指令
     */
    virtual Correction generate_correction(const Registry &registry, const ConflictInfo &info) = 0;
    
    /**
     * @brief 应用修正指令
     * @param registry 注册表
     * @param correction 修正指令
     * @return 是否成功应用修正
     */
    virtual bool apply_correction(Registry &registry, const Correction &correction) = 0;
};

/**
 * @brief 实体销毁但组件存在的修正器
 */
class EntityDestroyedCorrector : public SystemCorrector {
public:
    /**
     * @brief 检测冲突
     * @param registry 注册表
     * @param info 冲突信息
     * @return 是否检测到冲突
     */
    bool detect_conflict(const Registry &registry, ConflictInfo &info) override;
    
    /**
     * @brief 生成修正指令
     * @param registry 注册表
     * @param info 冲突信息
     * @return 修正指令
     */
    Correction generate_correction(const Registry &registry, const ConflictInfo &info) override;
    
    /**
     * @brief 应用修正指令
     * @param registry 注册表
     * @param correction 修正指令
     * @return 是否成功应用修正
     */
    bool apply_correction(Registry &registry, const Correction &correction) override;
};

/**
 * @brief 回放修正管理器
 */
template<typename Registry>
class basic_replay_correction_manager {
    static_assert(!std::is_const_v<Registry>, "Non-const registry type required");
    using traits_type = entt_traits<typename Registry::entity_type>;

public:
    /*! Basic registry type. */
    using registry_type = Registry;
    /*! @brief Underlying entity identifier. */
    using entity_type = typename registry_type::entity_type;

    /**
     * @brief 构造函数
     * @param registry 注册表引用
     * @param logger 冲突日志引用
     */
    basic_replay_correction_manager(registry_type &registry, ConflictLogger &logger)
        : registry{registry}, logger{logger} {
        // 添加默认的修正器
        add_corrector(std::make_unique<EntityDestroyedCorrector>());
    }

    /*! @brief Default copy constructor, deleted on purpose. */
    basic_replay_correction_manager(const basic_replay_correction_manager &) = delete;

    /*! @brief Default move constructor. */
    basic_replay_correction_manager(basic_replay_correction_manager &&) noexcept = default;

    /*! @brief Default destructor. */
    ~basic_replay_correction_manager() = default;

    /**
     * @brief Default copy assignment operator, deleted on purpose.
     * @return This manager.
     */
    basic_replay_correction_manager &operator=(const basic_replay_correction_manager &) = delete;

    /**
     * @brief Default move assignment operator.
     * @return This manager.
     */
    basic_replay_correction_manager &operator=(basic_replay_correction_manager &&) noexcept = default;

    /**
     * @brief 添加修正器
     * @param corrector 修正器指针
     */
    void add_corrector(std::unique_ptr<SystemCorrector> corrector) {
        correctors.emplace_back(std::move(corrector));
    }

    /**
     * @brief 检测并修复冲突
     * @return 修复的冲突数量
     */
    size_t detect_and_fix_conflicts() {
        size_t fixed_count = 0;
        
        // 检测冲突
        std::vector<ConflictInfo> conflicts;
        
        for(auto &corrector: correctors) {
            ConflictInfo info;
            
            while(corrector->detect_conflict(registry, info)) {
                conflicts.emplace_back(info);
            }
        }
        
        // 修复冲突
        for(const auto &info: conflicts) {
            // 找到合适的修正器
            for(auto &corrector: correctors) {
                // 尝试生成修正指令
                Correction correction;
                
                try {
                    correction = corrector->generate_correction(registry, info);
                } catch(const std::exception &) {
                    continue;
                }
                
                // 尝试应用修正
                if(corrector->apply_correction(registry, correction)) {
                    // 记录日志
                    logger.log_conflict(info);
                    logger.log_correction(correction, info);
                    
                    fixed_count++;
                    break;
                }
            }
        }
        
        return fixed_count;
    }

    /**
     * @brief 手动添加冲突
     * @param info 冲突信息
     * @return 是否成功添加
     */
    bool add_conflict(const ConflictInfo &info) {
        // 记录日志
        logger.log_conflict(info);
        
        // 尝试修复冲突
        for(auto &corrector: correctors) {
            // 尝试生成修正指令
            Correction correction;
            
            try {
                correction = corrector->generate_correction(registry, info);
            } catch(const std::exception &) {
                continue;
            }
            
            // 尝试应用修正
            if(corrector->apply_correction(registry, correction)) {
                // 记录日志
                logger.log_correction(correction, info);
                
                return true;
            }
        }
        
        return false;
    }

    /**
     * @brief 手动应用修正
     * @param correction 修正指令
     * @return 是否成功应用
     */
    bool apply_correction(const Correction &correction) {
        // 找到合适的修正器
        for(auto &corrector: correctors) {
            // 尝试应用修正
            if(corrector->apply_correction(registry, correction)) {
                // 记录日志
                ConflictInfo info;
                info.type = ConflictType::OTHER;
                info.entity = correction.entity;
                info.component_type = correction.component_type;
                info.description = "Manual correction applied";
                info.timestamp = std::chrono::system_clock::now();
                
                logger.log_conflict(info);
                logger.log_correction(correction, info);
                
                return true;
            }
        }
        
        return false;
    }

private:
    registry_type &registry;
    ConflictLogger &logger;
    std::vector<std::unique_ptr<SystemCorrector>> correctors;
};

/**
 * @brief 文件冲突日志实现
 */
FileConflictLogger::FileConflictLogger(const std::string &filename) {
    log_file.open(filename, std::ios::out | std::ios::app);
    
    if(!log_file.is_open()) {
        ENTT_ERROR("Failed to open conflict log file: {}", filename);
    }
}

/**
 * @brief 记录冲突
 * @param info 冲突信息
 */
void FileConflictLogger::log_conflict(const ConflictInfo &info) {
    if(!log_file.is_open()) {
        return;
    }
    
    const auto now = std::chrono::system_clock::to_time_t(info.timestamp);
    
    log_file << "[" << std::ctime(&now) << "] Conflict - Type: ";
    
    switch(info.type) {
        case ConflictType::ENTITY_DESTROYED_BUT_COMPONENT_EXISTS:
            log_file << "ENTITY_DESTROYED_BUT_COMPONENT_EXISTS";
            break;
        case ConflictType::COMPONENT_STATE_MISMATCH:
            log_file << "COMPONENT_STATE_MISMATCH";
            break;
        case ConflictType::INVALID_ENTITY_REFERENCE:
            log_file << "INVALID_ENTITY_REFERENCE";
            break;
        case ConflictType::DUPLICATE_ENTITY:
            log_file << "DUPLICATE_ENTITY";
            break;
        case ConflictType::MISSING_REQUIRED_COMPONENT:
            log_file << "MISSING_REQUIRED_COMPONENT";
            break;
        case ConflictType::OTHER:
            log_file << "OTHER";
            break;
    }
    
    log_file << ", Entity: " << to_integral(info.entity);
    
    if(info.component_type != id_type{}) {
        const auto &type = resolve(info.component_type);
        log_file << ", Component: " << (type ? type.name() : std::to_string(info.component_type));
    }
    
    log_file << ", Description: " << info.description << std::endl;
}

/**
 * @brief 记录修正
 * @param correction 修正指令
 * @param info 相关冲突信息
 */
void FileConflictLogger::log_correction(const Correction &correction, const ConflictInfo &info) {
    if(!log_file.is_open()) {
        return;
    }
    
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    
    log_file << "[" << std::ctime(&now) << "] Correction - Type: ";
    
    switch(correction.type) {
        case CorrectionType::DESTROY_ENTITY:
            log_file << "DESTROY_ENTITY";
            break;
        case CorrectionType::REMOVE_COMPONENT:
            log_file << "REMOVE_COMPONENT";
            break;
        case CorrectionType::UPDATE_COMPONENT:
            log_file << "UPDATE_COMPONENT";
            break;
        case CorrectionType::CREATE_ENTITY:
            log_file << "CREATE_ENTITY";
            break;
        case CorrectionType::ADD_COMPONENT:
            log_file << "ADD_COMPONENT";
            break;
        case CorrectionType::RESOLVE_REFERENCE:
            log_file << "RESOLVE_REFERENCE";
            break;
        case CorrectionType::OTHER:
            log_file << "OTHER";
            break;
    }
    
    log_file << ", Entity: " << to_integral(correction.entity);
    
    if(correction.component_type != id_type{}) {
        const auto &type = resolve(correction.component_type);
        log_file << ", Component: " << (type ? type.name() : std::to_string(correction.component_type));
    }
    
    log_file << ", Description: " << correction.description << std::endl;
}

/**
 * @brief 检测冲突
 * @param registry 注册表
 * @param info 冲突信息
 * @return 是否检测到冲突
 */
bool EntityDestroyedCorrector::detect_conflict(const Registry &registry, ConflictInfo &info) {
    // 检查所有组件存储
    const auto &components = registry.storage();
    
    for(auto [id, storage]: components) {
        if(!storage) {
            continue;
        }
        
        // 检查存储中的所有实体
        const typename Registry::common_type &base = *storage;
        
        for(auto it = base.rbegin(), last = base.rend(); it != last; ++it) {
            const auto entt = *it;
            
            if(entt != tombstone && !registry.valid(entt)) {
                // 发现冲突
                info.type = ConflictType::ENTITY_DESTROYED_BUT_COMPONENT_EXISTS;
                info.entity = entt;
                info.component_type = id;
                info.description = "Entity has been destroyed but component still exists";
                info.timestamp = std::chrono::system_clock::now();
                
                return true;
            }
        }
    }
    
    return false;
}

/**
 * @brief 生成修正指令
 * @param registry 注册表
 * @param info 冲突信息
 * @return 修正指令
 */
Correction EntityDestroyedCorrector::generate_correction(const Registry &registry, const ConflictInfo &info) {
    if(info.type != ConflictType::ENTITY_DESTROYED_BUT_COMPONENT_EXISTS) {
        throw std::invalid_argument("Invalid conflict type for this corrector");
    }
    
    Correction correction;
    correction.type = CorrectionType::REMOVE_COMPONENT;
    correction.entity = info.entity;
    correction.component_type = info.component_type;
    correction.description = "Remove component from destroyed entity";
    
    return correction;
}

/**
 * @brief 应用修正指令
 * @param registry 注册表
 * @param correction 修正指令
 * @return 是否成功应用修正
 */
bool EntityDestroyedCorrector::apply_correction(Registry &registry, const Correction &correction) {
    if(correction.type != CorrectionType::REMOVE_COMPONENT) {
        return false;
    }
    
    // 检查实体是否存在
    if(registry.valid(correction.entity)) {
        return false;
    }
    
    // 检查组件是否存在
    auto *storage = registry.template storage<typename decltype(resolve(correction.component_type))::element_type>(correction.component_type);
    
    if(!storage || !storage->contains(correction.entity)) {
        return false;
    }
    
    // 移除组件
    storage->erase(correction.entity);
    
    return true;
}

/**
 * @brief Utility function to create a replay correction manager.
 * @tparam Registry Type of registry to use.
 * @param registry A valid reference to a registry.
 * @param logger A valid reference to a conflict logger.
 * @return A properly initialized replay correction manager.
 */
template<typename Registry>
basic_replay_correction_manager<Registry> replay_correction_manager(
    Registry &registry, ConflictLogger &logger) {
    return basic_replay_correction_manager<Registry>{registry, logger};
}

/**
 * @brief Utility function to create a file conflict logger.
 * @param filename The name of the log file.
 * @return A properly initialized file conflict logger.
 */
FileConflictLogger file_conflict_logger(const std::string &filename) {
    return FileConflictLogger{filename};
}

} // namespace entt

#endif // ENTT_ENTITY_REPLAY_CORRECTION_HPP
