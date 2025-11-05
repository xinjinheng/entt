#ifndef ENTT_ENTITY_SNAPSHOT_SERIALIZATION_HPP
#define ENTT_ENTITY_SNAPSHOT_SERIALIZATION_HPP

#include <cstddef>
#include <iterator>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>
#include <memory>
#include <unordered_map>
#include "../config/config.h"
#include "../container/dense_map.hpp"
#include "../core/type_traits.hpp"
#include "../core/hashed_string.hpp"
#include "../core/any.hpp"
#include "entity.hpp"
#include "fwd.hpp"
#include "view.hpp"
#include "snapshot_layered.hpp"

namespace entt {

/**
 * @brief GPU数据序列化接口
 * 所有需要序列化的GPU数据都应该实现这个接口
 */
class GPUSerializable {
public:
    virtual ~GPUSerializable() = default;
    
    /**
     * @brief 将GPU数据序列化到CPU内存
     * @return 指向序列化后CPU内存数据的指针
     */
    virtual std::unique_ptr<uint8_t[]> serialize_gpu() const = 0;
    
    /**
     * @brief 获取序列化后GPU数据的大小
     * @return 序列化后数据的大小（字节）
     */
    virtual size_t serialized_size() const = 0;
    
    /**
     * @brief 从CPU内存数据反序列化到GPU
     * @param data 指向CPU内存数据的指针
     * @param size 数据大小（字节）
     */
    virtual void deserialize_gpu(const uint8_t *data, size_t size) = 0;
};

/**
 * @brief GPU组件标记接口
 * 所有包含GPU数据的组件都应该继承自这个接口
 */
struct GPUComponent : public GPUSerializable {
    virtual ~GPUComponent() = default;
};

/**
 * @brief 跨平台序列化器接口
 * 所有跨平台序列化器都应该实现这个接口
 */
template<typename Archive>
class CrossPlatformSerializer {
public:
    virtual ~CrossPlatformSerializer() = default;
    
    /**
     * @brief 序列化基础组件
     * @tparam Type 组件类型
     * @param archive 归档对象
     * @param component 组件实例
     */
    template<typename Type>
    void serialize_base(Archive &archive, const Type &component) {
        archive(component);
    }
    
    /**
     * @brief 序列化GPU组件
     * @tparam Type GPU组件类型
     * @param archive 归档对象
     * @param component GPU组件实例
     */
    template<typename Type>
    void serialize_gpu(Archive &archive, const Type &component) {
        static_assert(std::is_base_of_v<GPUComponent, Type>, "Type must be a GPUComponent");
        
        // 将GPU数据序列化到CPU内存
        const auto data = component.serialize_gpu();
        const size_t size = component.serialized_size();
        
        // 序列化数据大小和数据内容
        archive(size);
        archive(reinterpret_cast<const char *>(data.get()), size);
    }
    
    /**
     * @brief 反序列化基础组件
     * @tparam Type 组件类型
     * @param archive 归档对象
     * @param component 组件实例
     */
    template<typename Type>
    void deserialize_base(Archive &archive, Type &component) {
        archive(component);
    }
    
    /**
     * @brief 反序列化GPU组件
     * @tparam Type GPU组件类型
     * @param archive 归档对象
     * @param component GPU组件实例
     */
    template<typename Type>
    void deserialize_gpu(Archive &archive, Type &component) {
        static_assert(std::is_base_of_v<GPUComponent, Type>, "Type must be a GPUComponent");
        
        // 反序列化数据大小和数据内容
        size_t size;
        archive(size);
        
        std::vector<uint8_t> data(size);
        archive(reinterpret_cast<char *>(data.data()), size);
        
        // 将数据反序列化到GPU
        component.deserialize_gpu(data.data(), size);
    }
};

/**
 * @brief 跨平台快照序列化实用类
 * 支持CPU端内存数据与GPU显存数据的联合序列化
 */
template<typename Registry, typename Serializer = CrossPlatformSerializer<>>
class basic_snapshot_cross_platform {
    static_assert(!std::is_const_v<Registry>, "Non-const registry type required");
    using traits_type = entt_traits<typename Registry::entity_type>;

public:
    /*! Basic registry type. */
    using registry_type = Registry;
    /*! @brief Underlying entity identifier. */
    using entity_type = typename registry_type::entity_type;
    /*! @brief Serializer type. */
    using serializer_type = Serializer;

    /**
     * @brief Constructs an instance that is bound to a given registry.
     * @param source A valid reference to a registry.
     * @param serializer A valid reference to a serializer.
     */
    basic_snapshot_cross_platform(const registry_type &source, serializer_type &serializer) noexcept
        : reg{&source}, serializer{&serializer} {}

    /*! @brief Default copy constructor, deleted on purpose. */
    basic_snapshot_cross_platform(const basic_snapshot_cross_platform &) = delete;

    /*! @brief Default move constructor. */
    basic_snapshot_cross_platform(basic_snapshot_cross_platform &&) noexcept = default;

    /*! @brief Default destructor. */
    ~basic_snapshot_cross_platform() = default;

    /**
     * @brief Default copy assignment operator, deleted on purpose.
     * @return This snapshot.
     */
    basic_snapshot_cross_platform &operator=(const basic_snapshot_cross_platform &) = delete;

    /**
     * @brief Default move assignment operator.
     * @return This snapshot.
     */
    basic_snapshot_cross_platform &operator=(basic_snapshot_cross_platform &&) noexcept = default;

    /**
     * @brief 序列化所有实体和组件
     * @tparam Archive Type of output archive.
     * @param archive A valid reference to an output archive.
     * @return An object of this type to continue creating the snapshot.
     */
    template<typename Archive>
    const basic_snapshot_cross_platform &serialize(Archive &archive) const {
        // 序列化实体
        snapshot_layered<registry_type>(*reg).get_entities(archive);
        
        // 序列化基础组件
        archive("base_components"_hs);
        
        // 获取所有组件类型
        const auto &components = reg->storage();
        
        for(auto [id, storage]: components) {
            if(storage) {
                const auto &type = storage->type();
                
                // 检查组件是否是基础组件
                if(type.template is_base_of<BaseComponent>()) {
                    archive(id);
                    
                    // 序列化组件数据
                    const typename registry_type::common_type &base = *storage;
                    archive(static_cast<typename traits_type::entity_type>(storage->size()));
                    
                    for(auto it = base.rbegin(), last = base.rend(); it != last; ++it) {
                        const auto entt = *it;
                        
                        if(entt == tombstone) {
                            archive(static_cast<entity_type>(null));
                        } else {
                            archive(entt);
                            
                            // 使用序列化器序列化基础组件
                            const auto &component = storage->get(entt);
                            serializer->serialize_base(archive, component);
                        }
                    }
                }
                // 检查组件是否是GPU组件
                else if(type.template is_base_of<GPUComponent>()) {
                    archive(id);
                    
                    // 序列化组件数据
                    const typename registry_type::common_type &base = *storage;
                    archive(static_cast<typename traits_type::entity_type>(storage->size()));
                    
                    for(auto it = base.rbegin(), last = base.rend(); it != last; ++it) {
                        const auto entt = *it;
                        
                        if(entt == tombstone) {
                            archive(static_cast<entity_type>(null));
                        } else {
                            archive(entt);
                            
                            // 使用序列化器序列化GPU组件
                            const auto &component = storage->get(entt);
                            serializer->serialize_gpu(archive, component);
                        }
                    }
                }
            }
        }
        
        // 标记组件结束
        archive(id_type{});
        
        // 序列化衍生组件的依赖链
        snapshot_layered<registry_type>(*reg).get_derived_components(archive);
        
        return *this;
    }

private:
    const registry_type *reg;
    serializer_type *serializer;
};

/**
 * @brief 跨平台快照反序列化实用类
 * 支持CPU端内存数据与GPU显存数据的联合反序列化
 */
template<typename Registry, typename Serializer = CrossPlatformSerializer<Archive>>
class basic_snapshot_cross_platform_loader {
    static_assert(!std::is_const_v<Registry>, "Non-const registry type required");
    using traits_type = entt_traits<typename Registry::entity_type>;

public:
    /*! Basic registry type. */
    using registry_type = Registry;
    /*! @brief Underlying entity identifier. */
    using entity_type = typename registry_type::entity_type;
    /*! @brief Serializer type. */
    using serializer_type = Serializer;

    /**
     * @brief Constructs an instance that is bound to a given registry.
     * @param source A valid reference to a registry.
     * @param serializer A valid reference to a serializer.
     */
    basic_snapshot_cross_platform_loader(registry_type &source, serializer_type &serializer) noexcept
        : reg{&source}, serializer{&serializer} {}

    /*! @brief Default copy constructor, deleted on purpose. */
    basic_snapshot_cross_platform_loader(const basic_snapshot_cross_platform_loader &) = delete;

    /*! @brief Default move constructor. */
    basic_snapshot_cross_platform_loader(basic_snapshot_cross_platform_loader &&) noexcept = default;

    /*! @brief Default destructor. */
    ~basic_snapshot_cross_platform_loader() = default;

    /**
     * @brief Default copy assignment operator, deleted on purpose.
     * @return This loader.
     */
    basic_snapshot_cross_platform_loader &operator=(const basic_snapshot_cross_platform_loader &) = delete;

    /**
     * @brief Default move assignment operator.
     * @return This loader.
     */
    basic_snapshot_cross_platform_loader &operator=(basic_snapshot_cross_platform_loader &&) noexcept = default;

    /**
     * @brief 反序列化所有实体和组件
     * @tparam Archive Type of input archive.
     * @param archive A valid reference to an input archive.
     * @return A valid loader to continue restoring data.
     */
    template<typename Archive>
    basic_snapshot_cross_platform_loader &deserialize(Archive &archive) {
        // 反序列化实体
        snapshot_layered_loader<registry_type>(*reg).get_entities(archive);
        
        // 反序列化组件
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
            
            // 获取组件存储
            auto &storage = reg->template storage<typename decltype(type)::element_type>(id);
            
            typename traits_type::entity_type length;
            archive(length);
            
            entity_type entt;
            
            while(length--) {
                archive(entt);
                
                if(entt == null) {
                    continue;
                }
                
                // 检查实体是否存在
                if(!reg->valid(entt)) {
                    ENTT_ASSERT(false, "Invalid entity");
                    continue;
                }
                
                // 创建组件实例
                auto component = type.template create<typename decltype(type)::element_type>();
                
                // 反序列化组件数据
                if(type.template is_base_of<BaseComponent>()) {
                    serializer->deserialize_base(archive, *component);
                } else if(type.template is_base_of<GPUComponent>()) {
                    serializer->deserialize_gpu(archive, *component);
                } else {
                    ENTT_ASSERT(false, "Unknown component type");
                    continue;
                }
                
                // 把组件添加到存储中
                storage.emplace(entt, std::move(component));
            }
        }
        
        // 反序列化衍生组件的依赖链
        snapshot_layered_loader<registry_type>(*reg).get_derived_components(archive);
        
        return *this;
    }

    /**
     * @brief Destroys those entities that have no elements.
     * @return A valid loader to continue restoring data.
     */
    basic_snapshot_cross_platform_loader &orphans() {
        internal::orphans(*reg);
        return *this;
    }

private:
    registry_type *reg;
    serializer_type *serializer;
};

/**
 * @brief Utility function to create a cross-platform snapshot for a given registry.
 * @tparam Registry Type of registry to create a snapshot for.
 * @tparam Serializer Type of serializer to use.
 * @param registry A valid reference to a registry.
 * @param serializer A valid reference to a serializer.
 * @return A properly initialized cross-platform snapshot.
 */
template<typename Registry, typename Serializer>
basic_snapshot_cross_platform<Registry, Serializer> snapshot_cross_platform(const Registry &registry, Serializer &serializer) {
    return basic_snapshot_cross_platform<Registry, Serializer>{registry, serializer};
}

/**
 * @brief Utility function to create a cross-platform snapshot loader for a given registry.
 * @tparam Registry Type of registry to restore a snapshot into.
 * @tparam Serializer Type of serializer to use.
 * @param registry A valid reference to a registry.
 * @param serializer A valid reference to a serializer.
 * @return A properly initialized cross-platform snapshot loader.
 */
template<typename Registry, typename Serializer>
basic_snapshot_cross_platform_loader<Registry, Serializer> snapshot_cross_platform_loader(Registry &registry, Serializer &serializer) {
    return basic_snapshot_cross_platform_loader<Registry, Serializer>{registry, serializer};
}

} // namespace entt

#endif // ENTT_ENTITY_SNAPSHOT_SERIALIZATION_HPP
