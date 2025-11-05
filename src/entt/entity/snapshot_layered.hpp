#ifndef ENTT_ENTITY_SNAPSHOT_LAYERED_HPP
#define ENTT_ENTITY_SNAPSHOT_LAYERED_HPP

#include <cstddef>
#include <iterator>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>
#include <unordered_map>
#include "../config/config.h"
#include "../container/dense_map.hpp"
#include "../core/type_traits.hpp"
#include "../core/hashed_string.hpp"
#include "entity.hpp"
#include "fwd.hpp"
#include "view.hpp"
#include "snapshot.hpp"

namespace entt {

/**
 * @brief 基础组件标记接口
 * 所有基础组件都应该继承自这个接口
 */
struct BaseComponent {
    virtual ~BaseComponent() = default;
};

/**
 * @brief 衍生组件标记接口
 * 所有衍生组件都应该继承自这个接口
 */
struct DerivedComponent {
    virtual ~DerivedComponent() = default;
    
    /**
     * @brief 获取组件的计算依赖链
     * @return 依赖的组件类型哈希值列表
     */
    virtual std::vector<id_type> dependencies() const = 0;
    
    /**
     * @brief 设置组件的计算依赖链
     * @param dependencies 依赖的组件类型哈希值列表
     */
    virtual void set_dependencies(std::vector<id_type> &&dependencies) = 0;
};

/**
 * @brief 分层快照实用类
 * 能够区分基础组件和衍生组件，对基础组件进行全量快照，对衍生组件记录计算依赖链
 */
template<typename Registry>
class basic_snapshot_layered {
    static_assert(!std::is_const_v<Registry>, "Non-const registry type required");
    using traits_type = entt_traits<typename Registry::entity_type>;

public:
    /*! Basic registry type. */
    using registry_type = Registry;
    /*! @brief Underlying entity identifier. */
    using entity_type = typename registry_type::entity_type;

    /**
     * @brief Constructs an instance that is bound to a given registry.
     * @param source A valid reference to a registry.
     */
    basic_snapshot_layered(const registry_type &source) noexcept
        : reg{&source} {}

    /*! @brief Default copy constructor, deleted on purpose. */
    basic_snapshot_layered(const basic_snapshot_layered &) = delete;

    /*! @brief Default move constructor. */
    basic_snapshot_layered(basic_snapshot_layered &&) noexcept = default;

    /*! @brief Default destructor. */
    ~basic_snapshot_layered() = default;

    /**
     * @brief Default copy assignment operator, deleted on purpose.
     * @return This snapshot.
     */
    basic_snapshot_layered &operator=(const basic_snapshot_layered &) = delete;

    /**
     * @brief Default move assignment operator.
     * @return This snapshot.
     */
    basic_snapshot_layered &operator=(basic_snapshot_layered &&) noexcept = default;

    /**
     * @brief 序列化所有基础组件
     * @tparam Archive Type of output archive.
     * @param archive A valid reference to an output archive.
     * @return An object of this type to continue creating the snapshot.
     */
    template<typename Archive>
    const basic_snapshot_layered &get_base_components(Archive &archive) const {
        // 序列化基础组件
        archive("base_components"_hs);
        
        // 获取所有组件类型
        const auto &components = reg->storage();
        
        for(auto [id, storage]: components) {
            // 检查组件是否是基础组件
            if(storage && storage->type().template is_base_of<BaseComponent>()) {
                archive(id);
                
                // 使用现有的快照功能序列化基础组件
                basic_snapshot<Registry>(*reg).get(storage->type(), archive, id);
            }
        }
        
        // 标记基础组件结束
        archive(id_type{});
        
        return *this;
    }

    /**
     * @brief 序列化所有衍生组件的依赖链
     * @tparam Archive Type of output archive.
     * @param archive A valid reference to an output archive.
     * @return An object of this type to continue creating the snapshot.
     */
    template<typename Archive>
    const basic_snapshot_layered &get_derived_components(Archive &archive) const {
        // 序列化衍生组件的依赖链
        archive("derived_components"_hs);
        
        // 获取所有组件类型
        const auto &components = reg->storage();
        
        for(auto [id, storage]: components) {
            // 检查组件是否是衍生组件
            if(storage && storage->type().template is_base_of<DerivedComponent>()) {
                archive(id);
                
                // 获取组件的依赖链
                const auto &derivedStorage = static_cast<const Storage<DerivedComponent> &>(*storage);
                
                // 序列化依赖链
                for(auto entt: derivedStorage) {
                    const auto &component = derivedStorage.get(entt);
                    const auto deps = component.dependencies();
                    
                    archive(entt);
                    archive(static_cast<typename traits_type::entity_type>(deps.size()));
                    
                    for(const auto dep: deps) {
                        archive(dep);
                    }
                }
                
                // 标记当前组件的实体结束
                archive(static_cast<entity_type>(null));
            }
        }
        
        // 标记衍生组件结束
        archive(id_type{});
        
        return *this;
    }

    /**
     * @brief 序列化所有实体
     * @tparam Archive Type of output archive.
     * @param archive A valid reference to an output archive.
     * @return An object of this type to continue creating the snapshot.
     */
    template<typename Archive>
    const basic_snapshot_layered &get_entities(Archive &archive) const {
        // 序列化实体
        basic_snapshot<Registry>(*reg).get<entity_type>(archive);
        return *this;
    }

private:
    const registry_type *reg;
};

/**
 * @brief 分层快照加载器
 * 能够加载分层快照，重建基础组件和衍生组件的状态
 */
template<typename Registry>
class basic_snapshot_layered_loader {
    static_assert(!std::is_const_v<Registry>, "Non-const registry type required");
    using traits_type = entt_traits<typename Registry::entity_type>;

public:
    /*! Basic registry type. */
    using registry_type = Registry;
    /*! @brief Underlying entity identifier. */
    using entity_type = typename registry_type::entity_type;

    /**
     * @brief Constructs an instance that is bound to a given registry.
     * @param source A valid reference to a registry.
     */
    basic_snapshot_layered_loader(registry_type &source) noexcept
        : reg{&source} {}

    /*! @brief Default copy constructor, deleted on purpose. */
    basic_snapshot_layered_loader(const basic_snapshot_layered_loader &) = delete;

    /*! @brief Default move constructor. */
    basic_snapshot_layered_loader(basic_snapshot_layered_loader &&) noexcept = default;

    /*! @brief Default destructor. */
    ~basic_snapshot_layered_loader() = default;

    /**
     * @brief Default copy assignment operator, deleted on purpose.
     * @return This loader.
     */
    basic_snapshot_layered_loader &operator=(const basic_snapshot_layered_loader &) = delete;

    /**
     * @brief Default move assignment operator.
     * @return This loader.
     */
    basic_snapshot_layered_loader &operator=(basic_snapshot_layered_loader &&) noexcept = default;

    /**
     * @brief 加载基础组件
     * @tparam Archive Type of input archive.
     * @param archive A valid reference to an input archive.
     * @return A valid loader to continue restoring data.
     */
    template<typename Archive>
    basic_snapshot_layered_loader &get_base_components(Archive &archive) {
        hashed_string tag;
        archive(tag);
        
        if(tag != "base_components"_hs) {
            ENTT_ASSERT(false, "Invalid snapshot format");
            return *this;
        }
        
        id_type id;
        
        while(archive(id) && id != id_type{}) {
            // 获取组件类型
            const auto &type = resolve(id);
            
            if(!type) {
                ENTT_ASSERT(false, "Unknown component type");
                continue;
            }
            
            // 使用现有的快照加载器加载基础组件
            basic_snapshot_loader<Registry>(*reg).get(type, archive, id);
        }
        
        return *this;
    }

    /**
     * @brief 加载衍生组件的依赖链
     * @tparam Archive Type of input archive.
     * @param archive A valid reference to an input archive.
     * @return A valid loader to continue restoring data.
     */
    template<typename Archive>
    basic_snapshot_layered_loader &get_derived_components(Archive &archive) {
        hashed_string tag;
        archive(tag);
        
        if(tag != "derived_components"_hs) {
            ENTT_ASSERT(false, "Invalid snapshot format");
            return *this;
        }
        
        id_type id;
        
        while(archive(id) && id != id_type{}) {
            // 获取组件类型
            const auto &type = resolve(id);
            
            if(!type || !type.template is_base_of<DerivedComponent>()) {
                ENTT_ASSERT(false, "Unknown or invalid derived component type");
                continue;
            }
            
            // 获取组件存储
            auto &storage = reg->template storage<DerivedComponent>(id);
            
            entity_type entt;
            
            while(archive(entt) && entt != null) {
                // 检查实体是否存在
                if(!reg->valid(entt)) {
                    ENTT_ASSERT(false, "Invalid entity");
                    continue;
                }
                
                // 创建衍生组件实例
                auto component = type.template create<DerivedComponent>();
                
                // 加载依赖链
                typename traits_type::entity_type depCount;
                archive(depCount);
                
                std::vector<id_type> dependencies;
                dependencies.reserve(depCount);
                
                for(typename traits_type::entity_type i = 0; i < depCount; ++i) {
                    id_type depId;
                    archive(depId);
                    dependencies.emplace_back(depId);
                }
                
                // 设置组件的依赖链
                component->set_dependencies(std::move(dependencies));
                
                // 把组件添加到存储中
                storage.emplace(entt, std::move(component));
            }
        }
        
        return *this;
    }

    /**
     * @brief 加载实体
     * @tparam Archive Type of input archive.
     * @param archive A valid reference to an input archive.
     * @return A valid loader to continue restoring data.
     */
    template<typename Archive>
    basic_snapshot_layered_loader &get_entities(Archive &archive) {
        // 加载实体
        basic_snapshot_loader<Registry>(*reg).get<entity_type>(archive);
        return *this;
    }

    /**
     * @brief Destroys those entities that have no elements.
     * @return A valid loader to continue restoring data.
     */
    basic_snapshot_layered_loader &orphans() {
        internal::orphans(*reg);
        return *this;
    }

private:
    registry_type *reg;
};

/**
 * @brief Utility function to create a layered snapshot for a given registry.
 * @tparam Registry Type of registry to create a snapshot for.
 * @param registry A valid reference to a registry.
 * @return A properly initialized layered snapshot.
 */
template<typename Registry>
basic_snapshot_layered<Registry> snapshot_layered(const Registry &registry) {
    return basic_snapshot_layered<Registry>{registry};
}

/**
 * @brief Utility function to create a layered snapshot loader for a given registry.
 * @tparam Registry Type of registry to restore a snapshot into.
 * @param registry A valid reference to a registry.
 * @return A properly initialized layered snapshot loader.
 */
template<typename Registry>
basic_snapshot_layered_loader<Registry> snapshot_layered_loader(Registry &registry) {
    return basic_snapshot_layered_loader<Registry>{registry};
}

} // namespace entt

#endif // ENTT_ENTITY_SNAPSHOT_LAYERED_HPP
