#ifndef ENTT_ENTITY_REPLAY_ANALYZER_HPP
#define ENTT_ENTITY_REPLAY_ANALYZER_HPP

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
#include <cmath>
#include <algorithm>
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
#include "snapshot.hpp"

namespace entt {

/**
 * @brief 组件状态记录
 */
template<typename Component>
struct ComponentStateRecord {
    using value_type = Component;
    
    std::chrono::system_clock::time_point timestamp;
    entity_type entity;
    Component value;
};

/**
 * @brief 组件状态变化分析器
 */
template<typename Component, typename = void>
class ComponentAnalyzer {
public:
    /**
     * @brief 分析状态变化
     * @param records 状态记录
     * @return 分析结果
     */
    virtual std::vector<double> analyze(const std::vector<ComponentStateRecord<Component>> &records) const = 0;
    
    /**
     * @brief 检测异常值
     * @param records 状态记录
     * @param results 分析结果
     * @param threshold 异常阈值
     * @return 异常点索引
     */
    virtual std::vector<size_t> detect_anomalies(
        const std::vector<ComponentStateRecord<Component>> &records,
        const std::vector<double> &results,
        double threshold = 2.0) const = 0;
    
    /**
     * @brief 获取分析结果的标签
     * @return 标签
     */
    virtual std::string label() const = 0;
};

/**
 * @brief 标量组件分析器
 */
template<typename Component>
class ScalarComponentAnalyzer : public ComponentAnalyzer<Component,
    std::enable_if_t<std::is_arithmetic_v<Component>>>
{
public:
    /**
     * @brief 分析状态变化
     * @param records 状态记录
     * @return 分析结果
     */
    std::vector<double> analyze(const std::vector<ComponentStateRecord<Component>> &records) const override {
        std::vector<double> results;
        
        if(records.empty()) {
            return results;
        }
        
        // 计算每个时间点的变化率
        results.emplace_back(0.0);
        
        for(size_t i = 1; i < records.size(); ++i) {
            const auto &prev = records[i-1];
            const auto &curr = records[i];
            
            if(curr.timestamp <= prev.timestamp) {
                results.emplace_back(0.0);
                continue;
            }
            
            const auto time_diff = std::chrono::duration_cast<std::chrono::milliseconds>(
                curr.timestamp - prev.timestamp).count();
                
            if(time_diff == 0) {
                results.emplace_back(0.0);
                continue;
            }
            
            const double value_diff = static_cast<double>(curr.value) - static_cast<double>(prev.value);
            const double rate = value_diff / static_cast<double>(time_diff);
            
            results.emplace_back(rate);
        }
        
        return results;
    }
    
    /**
     * @brief 检测异常值
     * @param records 状态记录
     * @param results 分析结果
     * @param threshold 异常阈值
     * @return 异常点索引
     */
    std::vector<size_t> detect_anomalies(
        const std::vector<ComponentStateRecord<Component>> &records,
        const std::vector<double> &results,
        double threshold = 2.0) const override {
        std::vector<size_t> anomalies;
        
        if(records.size() < 3 || results.size() != records.size()) {
            return anomalies;
        }
        
        // 计算均值和标准差
        double sum = 0.0;
        for(const auto &result: results) {
            sum += result;
        }
        
        const double mean = sum / results.size();
        
        double std_dev = 0.0;
        for(const auto &result: results) {
            std_dev += std::pow(result - mean, 2);
        }
        
        std_dev = std::sqrt(std_dev / results.size());
        
        if(std_dev == 0.0) {
            return anomalies;
        }
        
        // 检测异常值
        for(size_t i = 0; i < results.size(); ++i) {
            const double z_score = std::abs(results[i] - mean) / std_dev;
            
            if(z_score > threshold) {
                anomalies.emplace_back(i);
            }
        }
        
        return anomalies;
    }
    
    /**
     * @brief 获取分析结果的标签
     * @return 标签
     */
    std::string label() const override {
        return "Change Rate";
    }
};

/**
 * @brief 向量组件分析器
 */
template<typename Component>
class VectorComponentAnalyzer : public ComponentAnalyzer<Component,
    std::enable_if_t<
        std::is_class_v<Component> &&
        has_member_function_size_v<Component>
    >
> {
public:
    /**
     * @brief 分析状态变化
     * @param records 状态记录
     * @return 分析结果
     */
    std::vector<double> analyze(const std::vector<ComponentStateRecord<Component>> &records) const override {
        std::vector<double> results;
        
        if(records.empty()) {
            return results;
        }
        
        // 计算每个时间点的变化率
        results.emplace_back(0.0);
        
        for(size_t i = 1; i < records.size(); ++i) {
            const auto &prev = records[i-1];
            const auto &curr = records[i];
            
            if(curr.timestamp <= prev.timestamp) {
                results.emplace_back(0.0);
                continue;
            }
            
            const auto time_diff = std::chrono::duration_cast<std::chrono::milliseconds>(
                curr.timestamp - prev.timestamp).count();
                
            if(time_diff == 0) {
                results.emplace_back(0.0);
                continue;
            }
            
            // 计算向量长度变化
            const double prev_len = vector_length(prev.value);
            const double curr_len = vector_length(curr.value);
            const double len_diff = curr_len - prev_len;
            
            const double rate = len_diff / static_cast<double>(time_diff);
            
            results.emplace_back(rate);
        }
        
        return results;
    }
    
    /**
     * @brief 检测异常值
     * @param records 状态记录
     * @param results 分析结果
     * @param threshold 异常阈值
     * @return 异常点索引
     */
    std::vector<size_t> detect_anomalies(
        const std::vector<ComponentStateRecord<Component>> &records,
        const std::vector<double> &results,
        double threshold = 2.0) const override {
        std::vector<size_t> anomalies;
        
        if(records.size() < 3 || results.size() != records.size()) {
            return anomalies;
        }
        
        // 计算均值和标准差
        double sum = 0.0;
        for(const auto &result: results) {
            sum += result;
        }
        
        const double mean = sum / results.size();
        
        double std_dev = 0.0;
        for(const auto &result: results) {
            std_dev += std::pow(result - mean, 2);
        }
        
        std_dev = std::sqrt(std_dev / results.size());
        
        if(std_dev == 0.0) {
            return anomalies;
        }
        
        // 检测异常值
        for(size_t i = 0; i < results.size(); ++i) {
            const double z_score = std::abs(results[i] - mean) / std_dev;
            
            if(z_score > threshold) {
                anomalies.emplace_back(i);
            }
        }
        
        return anomalies;
    }
    
    /**
     * @brief 获取分析结果的标签
     * @return 标签
     */
    std::string label() const override {
        return "Magnitude Change Rate";
    }
    
private:
    /**
     * @brief 计算向量长度
     * @param vec 向量
     * @return 长度
     */
    template<typename T>
    double vector_length(const T &vec) const {
        double sum = 0.0;
        
        for(size_t i = 0; i < vec.size(); ++i) {
            sum += std::pow(static_cast<double>(vec[i]), 2);
        }
        
        return std::sqrt(sum);
    }
};

/**
 * @brief 回放分析工具
 */
template<typename Registry>
class basic_replay_analyzer {
    static_assert(!std::is_const_v<Registry>, "Non-const registry type required");
    using traits_type = entt_traits<typename Registry::entity_type>;

public:
    /*! Basic registry type. */
    using registry_type = Registry;
    /*! @brief Underlying entity identifier. */
    using entity_type = typename registry_type::entity_type;
    /*! @brief Type used for timestamps. */
    using timestamp_type = std::chrono::system_clock::time_point;

    /**
     * @brief 构造函数
     * @param registry 注册表引用
     */
    explicit basic_replay_analyzer(registry_type &registry) : registry{registry} {}

    /*! @brief Default copy constructor, deleted on purpose. */
    basic_replay_analyzer(const basic_replay_analyzer &) = delete;

    /*! @brief Default move constructor. */
    basic_replay_analyzer(basic_replay_analyzer &&) noexcept = default;

    /*! @brief Default destructor. */
    ~basic_replay_analyzer() = default;

    /**
     * @brief Default copy assignment operator, deleted on purpose.
     * @return This analyzer.
     */
    basic_replay_analyzer &operator=(const basic_replay_analyzer &) = delete;

    /**
     * @brief Default move assignment operator.
     * @return This analyzer.
     */
    basic_replay_analyzer &operator=(basic_replay_analyzer &&) noexcept = default;

    /**
     * @brief 记录组件状态
     * @tparam Component 组件类型
     * @param entity 实体
     * @return 记录是否成功
     */
    template<typename Component>
    bool record_component_state(entity_type entity) {
        if(!registry.valid(entity) || !registry.template has<Component>(entity)) {
            return false;
        }
        
        const auto &component = registry.template get<Component>(entity);
        
        ComponentStateRecord<Component> record;
        record.timestamp = std::chrono::system_clock::now();
        record.entity = entity;
        record.value = component;
        
        component_records<Component>().emplace_back(std::move(record));
        
        return true;
    }
    
    /**
     * @brief 记录所有实体的组件状态
     * @tparam Component 组件类型
     * @return 记录的实体数量
     */
    template<typename Component>
    size_t record_all_components_state() {
        size_t count = 0;
        
        registry.template view<Component>().each([this, &count](entity_type entity, const Component &) {
            if(record_component_state<Component>(entity)) {
                count++;
            }
        });
        
        return count;
    }
    
    /**
     * @brief 分析组件状态变化
     * @tparam Component 组件类型
     * @return 分析结果
     */
    template<typename Component>
    std::vector<double> analyze_component_state() const {
        const auto &records = component_records<Component>();
        
        if(records.empty()) {
            return {};
        }
        
        const auto &analyzer = get_analyzer<Component>();
        return analyzer->analyze(records);
    }
    
    /**
     * @brief 检测组件状态异常
     * @tparam Component 组件类型
     * @param threshold 异常阈值
     * @return 异常点索引
     */
    template<typename Component>
    std::vector<size_t> detect_component_anomalies(double threshold = 2.0) const {
        const auto &records = component_records<Component>();
        const auto results = analyze_component_state<Component>();
        
        if(records.empty() || results.empty()) {
            return {};
        }
        
        const auto &analyzer = get_analyzer<Component>();
        return analyzer->detect_anomalies(records, results, threshold);
    }
    
    /**
     * @brief 获取组件状态记录
     * @tparam Component 组件类型
     * @return 状态记录
     */
    template<typename Component>
    const std::vector<ComponentStateRecord<Component>> &component_states() const {
        return component_records<Component>();
    }
    
    /**
     * @brief 清除所有组件状态记录
     */
    void clear_all_records() {
        component_records_storage.clear();
    }
    
    /**
     * @brief 导出分析结果到文件
     * @param filename 文件名
     * @return 导出是否成功
     */
    bool export_analysis(const std::string &filename) const {
        std::ofstream out_file(filename);
        
        if(!out_file.is_open()) {
            return false;
        }
        
        // 写入文件头
        out_file << "Entity,Component,Timestamp,Value,AnalysisResult,IsAnomaly" << std::endl;
        
        // 遍历所有组件类型的记录
        for(auto &[type_id, any_records]: component_records_storage) {
            const auto &type = resolve(type_id);
            
            if(!type) {
                continue;
            }
            
            // 调用类型擦除的导出函数
            any_records.visit([&](auto &&records) {
                using Component = typename std::decay_t<decltype(records)>::value_type::value_type;
                
                const auto results = analyze_component_state<Component>();
                const auto anomalies = detect_component_anomalies<Component>();
                
                for(size_t i = 0; i < records.size(); ++i) {
                    const auto &record = records[i];
                    const auto &result = (i < results.size()) ? results[i] : 0.0;
                    const bool is_anomaly = std::find(anomalies.begin(), anomalies.end(), i) != anomalies.end();
                    
                    // 转换时间戳为字符串
                    const auto time = std::chrono::system_clock::to_time_t(record.timestamp);
                    const std::string time_str = std::ctime(&time);
                    
                    // 写入记录
                    out_file << to_integral(record.entity) << ",";
                    out_file << type.name() << ",";
                    out_file << time_str.substr(0, time_str.size()-1) << ",";
                    out_file << component_to_string(record.value) << ",";
                    out_file << result << ",";
                    out_file << (is_anomaly ? "1" : "0") << std::endl;
                }
            });
        }
        
        out_file.close();
        
        return true;
    }
    
    /**
     * @brief 注册自定义分析器
     * @tparam Component 组件类型
     * @param analyzer 分析器指针
     */
    template<typename Component>
    void register_analyzer(std::unique_ptr<ComponentAnalyzer<Component>> analyzer) {
        analyzers.try_emplace(
            type_id<Component>(),
            std::move(analyzer)
        );
    }

private:
    registry_type &registry;
    
    // 存储组件状态记录
    using component_records_type = poly_variant<std::vector<ComponentStateRecord<auto>>...>;
    dense_map<id_type, component_records_type> component_records_storage;
    
    // 存储分析器
    dense_map<id_type, any> analyzers;
    
    /**
     * @brief 获取指定组件类型的记录
     * @tparam Component 组件类型
     * @return 记录向量
     */
    template<typename Component>
    std::vector<ComponentStateRecord<Component>> &component_records() {
        const auto type = type_id<Component>();
        
        if(!component_records_storage.contains(type)) {
            component_records_storage.emplace(
                type,
                std::vector<ComponentStateRecord<Component>>{}
            );
        }
        
        return component_records_storage[type].template get<std::vector<ComponentStateRecord<Component>>>();
    }
    
    /**
     * @brief 获取指定组件类型的记录（常量版本）
     * @tparam Component 组件类型
     * @return 记录向量
     */
    template<typename Component>
    const std::vector<ComponentStateRecord<Component>> &component_records() const {
        const auto type = type_id<Component>();
        
        if(!component_records_storage.contains(type)) {
            static const std::vector<ComponentStateRecord<Component>> empty;
            return empty;
        }
        
        return component_records_storage[type].template get<std::vector<ComponentStateRecord<Component>>>();
    }
    
    /**
     * @brief 获取指定组件类型的分析器
     * @tparam Component 组件类型
     * @return 分析器引用
     */
    template<typename Component>
    const ComponentAnalyzer<Component> &get_analyzer() const {
        const auto type = type_id<Component>();
        
        if(analyzers.contains(type)) {
            return any_cast<const ComponentAnalyzer<Component> &>(analyzers.at(type));
        }
        
        // 创建默认分析器
        static const auto default_analyzer = []() {
            if constexpr(std::is_arithmetic_v<Component>) {
                return ScalarComponentAnalyzer<Component>{};
            } else if constexpr(std::is_class_v<Component> && has_member_function_size_v<Component>) {
                return VectorComponentAnalyzer<Component>{};
            } else {
                throw std::runtime_error("No analyzer available for this component type");
            }
        }();
        
        return default_analyzer;
    }
    
    /**
     * @brief 将组件转换为字符串
     * @tparam Component 组件类型
     * @param component 组件
     * @return 字符串表示
     */
    template<typename Component>
    std::string component_to_string(const Component &component) const {
        if constexpr(std::is_arithmetic_v<Component>) {
            return std::to_string(component);
        } else if constexpr(std::is_class_v<Component> && has_member_function_size_v<Component>) {
            std::string str = "[";
            
            for(size_t i = 0; i < component.size(); ++i) {
                if(i > 0) {
                    str += ", ";
                }
                
                str += std::to_string(component[i]);
            }
            
            str += "]";
            
            return str;
        } else {
            return "[Unsupported Type]";
        }
    }
};

/**
 * @brief Utility function to create a replay analyzer.
 * @tparam Registry Type of registry to use.
 * @param registry A valid reference to a registry.
 * @return A properly initialized replay analyzer.
 */
template<typename Registry>
basic_replay_analyzer<Registry> replay_analyzer(Registry &registry) {
    return basic_replay_analyzer<Registry>{registry};
}

} // namespace entt

#endif // ENTT_ENTITY_REPLAY_ANALYZER_HPP
