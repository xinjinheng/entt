#ifndef ENTT_ENTITY_DISTRIBUTED_REPLAY_HPP
#define ENTT_ENTITY_DISTRIBUTED_REPLAY_HPP

#include <cstddef>
#include <iterator>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>
#include <memory>
#include <unordered_map>
#include <cstdint>
#include <string>
#include <functional>
#include <optional>
#include "../config/config.h"
#include "../container/dense_map.hpp"
#include "../core/type_traits.hpp"
#include "../core/hashed_string.hpp"
#include "../core/any.hpp"
#include "../signal/delegate.hpp"
#include "entity.hpp"
#include "fwd.hpp"
#include "view.hpp"
#include "snapshot_cross_platform.hpp"

namespace entt {

/**
 * @brief 分布式回放协议的消息类型
 */
enum class DistributedMessageType {
    SNAPSHOT_REQUEST,    // 请求快照
    SNAPSHOT_RESPONSE,   // 响应快照
    SNAPSHOT_FRAGMENT,   // 快照片段
    REPLAY_START,        // 开始回放
    REPLAY_PAUSE,        // 暂停回放
    REPLAY_RESUME,       // 继续回放
    REPLAY_STOP,         // 停止回放
    REPLAY_STATUS,       // 回放状态
    ERROR,               // 错误
};

/**
 * @brief 分布式回放协议的消息头
 */
struct DistributedMessageHeader {
    DistributedMessageType type;  // 消息类型
    uint32_t size;                // 消息体大小
    uint32_t sequence;            // 消息序列号
    uint32_t fragment_id;         // 片段ID
    uint32_t total_fragments;     // 总片段数
    uint64_t snapshot_id;         // 快照ID
    uint32_t checksum;            // 校验和
};

/**
 * @brief 分布式回放协议的消息
 */
struct DistributedMessage {
    DistributedMessageHeader header;  // 消息头
    std::vector<uint8_t> body;        // 消息体
};

/**
 * @brief 网络传输接口
 * 所有网络传输实现都应该继承自这个接口
 */
class NetworkTransport {
public:
    virtual ~NetworkTransport() = default;
    
    /**
     * @brief 发送消息
     * @param message 要发送的消息
     * @param address 目标地址
     */
    virtual void send(const DistributedMessage &message, const std::string &address) = 0;
    
    /**
     * @brief 接收消息
     * @param message 接收到的消息
     * @param address 发送方地址
     * @return 是否成功接收到消息
     */
    virtual bool receive(DistributedMessage &message, std::string &address) = 0;
    
    /**
     * @brief 绑定地址
     * @param address 要绑定的地址
     * @return 是否成功绑定
     */
    virtual bool bind(const std::string &address) = 0;
};

/**
 * @brief 校验和计算接口
 * 所有校验和计算实现都应该继承自这个接口
 */
class ChecksumCalculator {
public:
    virtual ~ChecksumCalculator() = default;
    
    /**
     * @brief 计算校验和
     * @param data 数据指针
     * @param size 数据大小
     * @return 校验和值
     */
    virtual uint32_t calculate(const void *data, size_t size) = 0;
};

/**
 * @brief CRC32校验和计算器
 */
class CRC32Calculator : public ChecksumCalculator {
public:
    uint32_t calculate(const void *data, size_t size) override;
};

/**
 * @brief 分布式回放服务器
 */
template<typename Registry, typename Serializer = CrossPlatformSerializer<Archive>>
class basic_distributed_replay_server {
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
     * @brief 构造函数
     * @param registry 注册表引用
     * @param serializer 序列化器引用
     * @param transport 网络传输引用
     * @param checksum_calculator 校验和计算器引用
     */
    basic_distributed_replay_server(registry_type &registry, serializer_type &serializer, 
                                   NetworkTransport &transport, ChecksumCalculator &checksum_calculator)
        : registry{registry}, serializer{serializer}, transport{transport}, 
          checksum_calculator{checksum_calculator}, next_sequence{0}, next_snapshot_id{0} {}

    /*! @brief Default copy constructor, deleted on purpose. */
    basic_distributed_replay_server(const basic_distributed_replay_server &) = delete;

    /*! @brief Default move constructor. */
    basic_distributed_replay_server(basic_distributed_replay_server &&) noexcept = default;

    /*! @brief Default destructor. */
    ~basic_distributed_replay_server() = default;

    /**
     * @brief Default copy assignment operator, deleted on purpose.
     * @return This server.
     */
    basic_distributed_replay_server &operator=(const basic_distributed_replay_server &) = delete;

    /**
     * @brief Default move assignment operator.
     * @return This server.
     */
    basic_distributed_replay_server &operator=(basic_distributed_replay_server &&) noexcept = default;

    /**
     * @brief 启动服务器
     * @param address 服务器地址
     * @return 是否成功启动
     */
    bool start(const std::string &address) {
        return transport.bind(address);
    }

    /**
     * @brief 停止服务器
     */
    void stop() {
        // 停止所有回放会话
        for(auto &session: replay_sessions) {
            session.second->stop();
        }
        replay_sessions.clear();
    }

    /**
     * @brief 更新服务器状态
     * @param delta_time 时间增量
     */
    void update(float delta_time) {
        // 处理接收到的消息
        DistributedMessage message;
        std::string address;
        
        while(transport.receive(message, address)) {
            process_message(message, address);
        }
        
        // 更新所有回放会话
        for(auto it = replay_sessions.begin(); it != replay_sessions.end();) {
            it->second->update(delta_time);
            
            if(it->second->is_finished()) {
                it = replay_sessions.erase(it);
            } else {
                ++it;
            }
        }
    }

    /**
     * @brief 创建快照
     * @return 快照ID
     */
    uint64_t create_snapshot() {
        const uint64_t snapshot_id = next_snapshot_id++;
        
        // 创建快照并序列化
        std::vector<uint8_t> serialized_data;
        
        // 这里需要实现快照的序列化
        // 由于我们还没有实际的归档实现，这里先预留位置
        
        // 将快照分成片段
        const size_t fragment_size = 1024 * 1024; // 1MB片段大小
        const size_t total_fragments = (serialized_data.size() + fragment_size - 1) / fragment_size;
        
        // 存储快照片段
        auto &snapshot = snapshots[snapshot_id];
        snapshot.total_fragments = total_fragments;
        snapshot.fragments.resize(total_fragments);
        
        for(size_t i = 0; i < total_fragments; ++i) {
            const size_t start = i * fragment_size;
            const size_t end = std::min(start + fragment_size, serialized_data.size());
            
            snapshot.fragments[i] = std::vector<uint8_t>(serialized_data.begin() + start, serialized_data.begin() + end);
            snapshot.fragment_checksums[i] = checksum_calculator.calculate(snapshot.fragments[i].data(), snapshot.fragments[i].size());
        }
        
        return snapshot_id;
    }

private:
    /**
     * @brief 快照信息
     */
    struct SnapshotInfo {
        size_t total_fragments;
        std::vector<std::vector<uint8_t>> fragments;
        std::unordered_map<size_t, uint32_t> fragment_checksums;
    };

    /**
     * @brief 回放会话
     */
    class ReplaySession {
    public:
        ReplaySession(registry_type &registry, serializer_type &serializer, 
                     NetworkTransport &transport, ChecksumCalculator &checksum_calculator, 
                     const std::string &client_address, uint64_t snapshot_id)
            : registry{registry}, serializer{serializer}, transport{transport}, 
              checksum_calculator{checksum_calculator}, client_address{client_address}, 
              snapshot_id{snapshot_id}, current_fragment{0}, state{State::IDLE} {}
        
        void start() {
            state = State::PLAYING;
        }
        
        void pause() {
            state = State::PAUSED;
        }
        
        void resume() {
            state = State::PLAYING;
        }
        
        void stop() {
            state = State::STOPPED;
        }
        
        bool is_finished() const {
            return state == State::STOPPED;
        }
        
        void update(float delta_time) {
            if(state != State::PLAYING) {
                return;
            }
            
            // 这里实现回放逻辑
            // 由于我们还没有实际的归档实现，这里先预留位置
        }
        
    private:
        enum class State {
            IDLE,
            PLAYING,
            PAUSED,
            STOPPED
        };
        
        registry_type &registry;
        serializer_type &serializer;
        NetworkTransport &transport;
        ChecksumCalculator &checksum_calculator;
        std::string client_address;
        uint64_t snapshot_id;
        size_t current_fragment;
        State state;
    };

    /**
     * @brief 处理接收到的消息
     * @param message 消息
     * @param address 发送方地址
     */
    void process_message(const DistributedMessage &message, const std::string &address) {
        switch(message.header.type) {
            case DistributedMessageType::SNAPSHOT_REQUEST:
                process_snapshot_request(message, address);
                break;
            case DistributedMessageType::SNAPSHOT_RESPONSE:
                process_snapshot_response(message, address);
                break;
            case DistributedMessageType::SNAPSHOT_FRAGMENT:
                process_snapshot_fragment(message, address);
                break;
            case DistributedMessageType::REPLAY_START:
                process_replay_start(message, address);
                break;
            case DistributedMessageType::REPLAY_PAUSE:
                process_replay_pause(message, address);
                break;
            case DistributedMessageType::REPLAY_RESUME:
                process_replay_resume(message, address);
                break;
            case DistributedMessageType::REPLAY_STOP:
                process_replay_stop(message, address);
                break;
            case DistributedMessageType::REPLAY_STATUS:
                process_replay_status(message, address);
                break;
            case DistributedMessageType::ERROR:
                process_error(message, address);
                break;
            default:
                break;
        }
    }

    /**
     * @brief 处理快照请求
     * @param message 消息
     * @param address 发送方地址
     */
    void process_snapshot_request(const DistributedMessage &message, const std::string &address) {
        // 创建新的快照
        const uint64_t snapshot_id = create_snapshot();
        
        // 发送快照响应
        DistributedMessage response;
        response.header.type = DistributedMessageType::SNAPSHOT_RESPONSE;
        response.header.size = sizeof(snapshot_id);
        response.header.sequence = next_sequence++;
        response.header.fragment_id = 0;
        response.header.total_fragments = 1;
        response.header.snapshot_id = snapshot_id;
        
        // 复制快照ID到消息体
        response.body.resize(sizeof(snapshot_id));
        std::memcpy(response.body.data(), &snapshot_id, sizeof(snapshot_id));
        
        // 计算校验和
        response.header.checksum = checksum_calculator.calculate(response.body.data(), response.body.size());
        
        // 发送响应
        transport.send(response, address);
    }

    /**
     * @brief 处理快照响应
     * @param message 消息
     * @param address 发送方地址
     */
    void process_snapshot_response(const DistributedMessage &message, const std::string &address) {
        // 服务器通常不需要处理快照响应
        // 这个方法主要是为了对称性而存在
    }

    /**
     * @brief 处理快照片段
     * @param message 消息
     * @param address 发送方地址
     */
    void process_snapshot_fragment(const DistributedMessage &message, const std::string &address) {
        // 服务器通常不需要处理快照片段
        // 这个方法主要是为了对称性而存在
    }

    /**
     * @brief 处理回放开始请求
     * @param message 消息
     * @param address 发送方地址
     */
    void process_replay_start(const DistributedMessage &message, const std::string &address) {
        if(message.body.size() != sizeof(uint64_t)) {
            send_error(address, "Invalid replay start message");
            return;
        }
        
        // 解析快照ID
        uint64_t snapshot_id;
        std::memcpy(&snapshot_id, message.body.data(), sizeof(snapshot_id));
        
        // 检查快照是否存在
        if(snapshots.find(snapshot_id) == snapshots.end()) {
            send_error(address, "Snapshot not found");
            return;
        }
        
        // 创建新的回放会话
        auto session = std::make_unique<ReplaySession>(registry, serializer, transport, 
                                                      checksum_calculator, address, snapshot_id);
        session->start();
        
        // 存储回放会话
        replay_sessions[address] = std::move(session);
        
        // 发送回放状态响应
        send_replay_status(address, true, "Replay started");
    }

    /**
     * @brief 处理回放暂停请求
     * @param message 消息
     * @param address 发送方地址
     */
    void process_replay_pause(const DistributedMessage &message, const std::string &address) {
        auto it = replay_sessions.find(address);
        
        if(it == replay_sessions.end()) {
            send_error(address, "No active replay session");
            return;
        }
        
        it->second->pause();
        
        // 发送回放状态响应
        send_replay_status(address, true, "Replay paused");
    }

    /**
     * @brief 处理回放继续请求
     * @param message 消息
     * @param address 发送方地址
     */
    void process_replay_resume(const DistributedMessage &message, const std::string &address) {
        auto it = replay_sessions.find(address);
        
        if(it == replay_sessions.end()) {
            send_error(address, "No active replay session");
            return;
        }
        
        it->second->resume();
        
        // 发送回放状态响应
        send_replay_status(address, true, "Replay resumed");
    }

    /**
     * @brief 处理回放停止请求
     * @param message 消息
     * @param address 发送方地址
     */
    void process_replay_stop(const DistributedMessage &message, const std::string &address) {
        auto it = replay_sessions.find(address);
        
        if(it == replay_sessions.end()) {
            send_error(address, "No active replay session");
            return;
        }
        
        it->second->stop();
        replay_sessions.erase(it);
        
        // 发送回放状态响应
        send_replay_status(address, true, "Replay stopped");
    }

    /**
     * @brief 处理回放状态请求
     * @param message 消息
     * @param address 发送方地址
     */
    void process_replay_status(const DistributedMessage &message, const std::string &address) {
        auto it = replay_sessions.find(address);
        
        if(it == replay_sessions.end()) {
            send_error(address, "No active replay session");
            return;
        }
        
        // 发送回放状态响应
        send_replay_status(address, true, "Replay in progress");
    }

    /**
     * @brief 处理错误消息
     * @param message 消息
     * @param address 发送方地址
     */
    void process_error(const DistributedMessage &message, const std::string &address) {
        // 处理错误消息
        std::string error(message.body.begin(), message.body.end());
        ENTT_ERROR("Received error from {}: {}", address, error);
    }

    /**
     * @brief 发送错误消息
     * @param address 目标地址
     * @param error 错误信息
     */
    void send_error(const std::string &address, const std::string &error) {
        DistributedMessage message;
        message.header.type = DistributedMessageType::ERROR;
        message.header.size = error.size();
        message.header.sequence = next_sequence++;
        message.header.fragment_id = 0;
        message.header.total_fragments = 1;
        message.header.snapshot_id = 0;
        
        // 复制错误信息到消息体
        message.body.resize(error.size());
        std::memcpy(message.body.data(), error.c_str(), error.size());
        
        // 计算校验和
        message.header.checksum = checksum_calculator.calculate(message.body.data(), message.body.size());
        
        // 发送消息
        transport.send(message, address);
    }

    /**
     * @brief 发送回放状态消息
     * @param address 目标地址
     * @param success 是否成功
     * @param message 状态消息
     */
    void send_replay_status(const std::string &address, bool success, const std::string &message) {
        DistributedMessage status_message;
        status_message.header.type = DistributedMessageType::REPLAY_STATUS;
        status_message.header.size = sizeof(bool) + message.size();
        status_message.header.sequence = next_sequence++;
        status_message.header.fragment_id = 0;
        status_message.header.total_fragments = 1;
        status_message.header.snapshot_id = 0;
        
        // 复制成功标志和消息到消息体
        status_message.body.resize(status_message.header.size);
        size_t offset = 0;
        std::memcpy(status_message.body.data() + offset, &success, sizeof(bool));
        offset += sizeof(bool);
        std::memcpy(status_message.body.data() + offset, message.c_str(), message.size());
        
        // 计算校验和
        status_message.header.checksum = checksum_calculator.calculate(status_message.body.data(), status_message.body.size());
        
        // 发送消息
        transport.send(status_message, address);
    }

    registry_type &registry;
    serializer_type &serializer;
    NetworkTransport &transport;
    ChecksumCalculator &checksum_calculator;
    uint32_t next_sequence;
    uint64_t next_snapshot_id;
    std::unordered_map<uint64_t, SnapshotInfo> snapshots;
    std::unordered_map<std::string, std::unique_ptr<ReplaySession>> replay_sessions;
};

/**
 * @brief 分布式回放客户端
 */
template<typename Registry, typename Serializer = CrossPlatformSerializer<Archive>>
class basic_distributed_replay_client {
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
     * @brief 构造函数
     * @param registry 注册表引用
     * @param serializer 序列化器引用
     * @param transport 网络传输引用
     * @param checksum_calculator 校验和计算器引用
     */
    basic_distributed_replay_client(registry_type &registry, serializer_type &serializer, 
                                   NetworkTransport &transport, ChecksumCalculator &checksum_calculator)
        : registry{registry}, serializer{serializer}, transport{transport}, 
          checksum_calculator{checksum_calculator}, next_sequence{0}, current_snapshot_id{0}, 
          total_fragments{0}, received_fragments{0}, state{State::IDLE} {}

    /*! @brief Default copy constructor, deleted on purpose. */
    basic_distributed_replay_client(const basic_distributed_replay_client &) = delete;

    /*! @brief Default move constructor. */
    basic_distributed_replay_client(basic_distributed_replay_client &&) noexcept = default;

    /*! @brief Default destructor. */
    ~basic_distributed_replay_client() = default;

    /**
     * @brief Default copy assignment operator, deleted on purpose.
     * @return This client.
     */
    basic_distributed_replay_client &operator=(const basic_distributed_replay_client &) = delete;

    /**
     * @brief Default move assignment operator.
     * @return This client.
     */
    basic_distributed_replay_client &operator=(basic_distributed_replay_client &&) noexcept = default;

    /**
     * @brief 连接到服务器
     * @param address 服务器地址
     * @return 是否成功连接
     */
    bool connect(const std::string &address) {
        server_address = address;
        return true;
    }

    /**
     * @brief 断开连接
     */
    void disconnect() {
        stop_replay();
        server_address.clear();
    }

    /**
     * @brief 更新客户端状态
     * @param delta_time 时间增量
     */
    void update(float delta_time) {
        // 处理接收到的消息
        DistributedMessage message;
        std::string address;
        
        while(transport.receive(message, address)) {
            process_message(message, address);
        }
        
        // 更新回放状态
        if(state == State::PLAYING) {
            // 这里实现回放逻辑
            // 由于我们还没有实际的归档实现，这里先预留位置
        }
    }

    /**
     * @brief 请求快照
     * @return 是否成功发送请求
     */
    bool request_snapshot() {
        if(server_address.empty()) {
            return false;
        }
        
        // 发送快照请求
        DistributedMessage message;
        message.header.type = DistributedMessageType::SNAPSHOT_REQUEST;
        message.header.size = 0;
        message.header.sequence = next_sequence++;
        message.header.fragment_id = 0;
        message.header.total_fragments = 1;
        message.header.snapshot_id = 0;
        message.header.checksum = 0;
        
        transport.send(message, server_address);
        
        return true;
    }

    /**
     * @brief 开始回放
     * @param snapshot_id 快照ID
     * @return 是否成功发送请求
     */
    bool start_replay(uint64_t snapshot_id) {
        if(server_address.empty() || state != State::IDLE) {
            return false;
        }
        
        // 发送回放开始请求
        DistributedMessage message;
        message.header.type = DistributedMessageType::REPLAY_START;
        message.header.size = sizeof(snapshot_id);
        message.header.sequence = next_sequence++;
        message.header.fragment_id = 0;
        message.header.total_fragments = 1;
        message.header.snapshot_id = 0;
        
        // 复制快照ID到消息体
        message.body.resize(sizeof(snapshot_id));
        std::memcpy(message.body.data(), &snapshot_id, sizeof(snapshot_id));
        
        // 计算校验和
        message.header.checksum = checksum_calculator.calculate(message.body.data(), message.body.size());
        
        transport.send(message, server_address);
        
        return true;
    }

    /**
     * @brief 暂停回放
     * @return 是否成功发送请求
     */
    bool pause_replay() {
        if(server_address.empty() || state != State::PLAYING) {
            return false;
        }
        
        // 发送回放暂停请求
        DistributedMessage message;
        message.header.type = DistributedMessageType::REPLAY_PAUSE;
        message.header.size = 0;
        message.header.sequence = next_sequence++;
        message.header.fragment_id = 0;
        message.header.total_fragments = 1;
        message.header.snapshot_id = 0;
        message.header.checksum = 0;
        
        transport.send(message, server_address);
        
        return true;
    }

    /**
     * @brief 继续回放
     * @return 是否成功发送请求
     */
    bool resume_replay() {
        if(server_address.empty() || state != State::PAUSED) {
            return false;
        }
        
        // 发送回放继续请求
        DistributedMessage message;
        message.header.type = DistributedMessageType::REPLAY_RESUME;
        message.header.size = 0;
        message.header.sequence = next_sequence++;
        message.header.fragment_id = 0;
        message.header.total_fragments = 1;
        message.header.snapshot_id = 0;
        message.header.checksum = 0;
        
        transport.send(message, server_address);
        
        return true;
    }

    /**
     * @brief 停止回放
     * @return 是否成功发送请求
     */
    bool stop_replay() {
        if(server_address.empty() || (state != State::PLAYING && state != State::PAUSED)) {
            return false;
        }
        
        // 发送回放停止请求
        DistributedMessage message;
        message.header.type = DistributedMessageType::REPLAY_STOP;
        message.header.size = 0;
        message.header.sequence = next_sequence++;
        message.header.fragment_id = 0;
        message.header.total_fragments = 1;
        message.header.snapshot_id = 0;
        message.header.checksum = 0;
        
        transport.send(message, server_address);
        
        // 重置状态
        state = State::IDLE;
        current_snapshot_id = 0;
        total_fragments = 0;
        received_fragments = 0;
        snapshot_fragments.clear();
        
        return true;
    }

    /**
     * @brief 请求回放状态
     * @return 是否成功发送请求
     */
    bool request_replay_status() {
        if(server_address.empty()) {
            return false;
        }
        
        // 发送回放状态请求
        DistributedMessage message;
        message.header.type = DistributedMessageType::REPLAY_STATUS;
        message.header.size = 0;
        message.header.sequence = next_sequence++;
        message.header.fragment_id = 0;
        message.header.total_fragments = 1;
        message.header.snapshot_id = 0;
        message.header.checksum = 0;
        
        transport.send(message, server_address);
        
        return true;
    }

private:
    /**
     * @brief 客户端状态
     */
    enum class State {
        IDLE,
        PLAYING,
        PAUSED,
        STOPPED
    };

    /**
     * @brief 处理接收到的消息
     * @param message 消息
     * @param address 发送方地址
     */
    void process_message(const DistributedMessage &message, const std::string &address) {
        // 检查消息是否来自服务器
        if(address != server_address) {
            return;
        }
        
        // 检查校验和
        if(message.header.checksum != checksum_calculator.calculate(message.body.data(), message.body.size())) {
            send_error("Invalid checksum");
            return;
        }
        
        switch(message.header.type) {
            case DistributedMessageType::SNAPSHOT_REQUEST:
                process_snapshot_request(message, address);
                break;
            case DistributedMessageType::SNAPSHOT_RESPONSE:
                process_snapshot_response(message, address);
                break;
            case DistributedMessageType::SNAPSHOT_FRAGMENT:
                process_snapshot_fragment(message, address);
                break;
            case DistributedMessageType::REPLAY_START:
                process_replay_start(message, address);
                break;
            case DistributedMessageType::REPLAY_PAUSE:
                process_replay_pause(message, address);
                break;
            case DistributedMessageType::REPLAY_RESUME:
                process_replay_resume(message, address);
                break;
            case DistributedMessageType::REPLAY_STOP:
                process_replay_stop(message, address);
                break;
            case DistributedMessageType::REPLAY_STATUS:
                process_replay_status(message, address);
                break;
            case DistributedMessageType::ERROR:
                process_error(message, address);
                break;
            default:
                break;
        }
    }

    /**
     * @brief 处理快照请求
     * @param message 消息
     * @param address 发送方地址
     */
    void process_snapshot_request(const DistributedMessage &message, const std::string &address) {
        // 客户端通常不需要处理快照请求
        // 这个方法主要是为了对称性而存在
    }

    /**
     * @brief 处理快照响应
     * @param message 消息
     * @param address 发送方地址
     */
    void process_snapshot_response(const DistributedMessage &message, const std::string &address) {
        if(message.body.size() != sizeof(uint64_t)) {
            send_error("Invalid snapshot response message");
            return;
        }
        
        // 解析快照ID
        uint64_t snapshot_id;
        std::memcpy(&snapshot_id, message.body.data(), sizeof(snapshot_id));
        
        // 存储快照ID
        current_snapshot_id = snapshot_id;
        
        // 这里可以添加逻辑来请求快照片段
    }

    /**
     * @brief 处理快照片段
     * @param message 消息
     * @param address 发送方地址
     */
    void process_snapshot_fragment(const DistributedMessage &message, const std::string &address) {
        if(message.header.snapshot_id != current_snapshot_id) {
            return;
        }
        
        // 检查片段ID是否有效
        if(message.header.fragment_id >= message.header.total_fragments) {
            send_error("Invalid fragment ID");
            return;
        }
        
        // 存储片段
        if(snapshot_fragments.size() < message.header.total_fragments) {
            snapshot_fragments.resize(message.header.total_fragments);
        }
        
        snapshot_fragments[message.header.fragment_id] = message.body;
        received_fragments++;
        
        // 检查是否已经收到所有片段
        if(received_fragments == message.header.total_fragments) {
            // 合并所有片段
            std::vector<uint8_t> serialized_data;
            
            for(const auto &fragment: snapshot_fragments) {
                serialized_data.insert(serialized_data.end(), fragment.begin(), fragment.end());
            }
            
            // 这里需要实现快照的反序列化
            // 由于我们还没有实际的归档实现，这里先预留位置
            
            // 重置状态
            received_fragments = 0;
            total_fragments = 0;
            snapshot_fragments.clear();
        }
    }

    /**
     * @brief 处理回放开始请求
     * @param message 消息
     * @param address 发送方地址
     */
    void process_replay_start(const DistributedMessage &message, const std::string &address) {
        // 客户端通常不需要处理回放开始请求
        // 这个方法主要是为了对称性而存在
    }

    /**
     * @brief 处理回放暂停请求
     * @param message 消息
     * @param address 发送方地址
     */
    void process_replay_pause(const DistributedMessage &message, const std::string &address) {
        // 客户端通常不需要处理回放暂停请求
        // 这个方法主要是为了对称性而存在
    }

    /**
     * @brief 处理回放继续请求
     * @param message 消息
     * @param address 发送方地址
     */
    void process_replay_resume(const DistributedMessage &message, const std::string &address) {
        // 客户端通常不需要处理回放继续请求
        // 这个方法主要是为了对称性而存在
    }

    /**
     * @brief 处理回放停止请求
     * @param message 消息
     * @param address 发送方地址
     */
    void process_replay_stop(const DistributedMessage &message, const std::string &address) {
        // 客户端通常不需要处理回放停止请求
        // 这个方法主要是为了对称性而存在
    }

    /**
     * @brief 处理回放状态响应
     * @param message 消息
     * @param address 发送方地址
     */
    void process_replay_status(const DistributedMessage &message, const std::string &address) {
        if(message.body.size() < sizeof(bool)) {
            send_error("Invalid replay status message");
            return;
        }
        
        // 解析成功标志
        bool success;
        std::memcpy(&success, message.body.data(), sizeof(bool));
        
        // 解析状态消息
        std::string status_message(message.body.begin() + sizeof(bool), message.body.end());
        
        // 更新状态
        if(success) {
            if(status_message == "Replay started") {
                state = State::PLAYING;
            } else if(status_message == "Replay paused") {
                state = State::PAUSED;
            } else if(status_message == "Replay resumed") {
                state = State::PLAYING;
            } else if(status_message == "Replay stopped") {
                state = State::IDLE;
            }
        }
        
        // 这里可以添加逻辑来通知用户状态变化
    }

    /**
     * @brief 处理错误消息
     * @param message 消息
     * @param address 发送方地址
     */
    void process_error(const DistributedMessage &message, const std::string &address) {
        // 处理错误消息
        std::string error(message.body.begin(), message.body.end());
        ENTT_ERROR("Received error from server: {}", error);
    }

    /**
     * @brief 发送错误消息
     * @param error 错误信息
     */
    void send_error(const std::string &error) {
        DistributedMessage message;
        message.header.type = DistributedMessageType::ERROR;
        message.header.size = error.size();
        message.header.sequence = next_sequence++;
        message.header.fragment_id = 0;
        message.header.total_fragments = 1;
        message.header.snapshot_id = 0;
        
        // 复制错误信息到消息体
        message.body.resize(error.size());
        std::memcpy(message.body.data(), error.c_str(), error.size());
        
        // 计算校验和
        message.header.checksum = checksum_calculator.calculate(message.body.data(), message.body.size());
        
        // 发送消息
        transport.send(message, server_address);
    }

    registry_type &registry;
    serializer_type &serializer;
    NetworkTransport &transport;
    ChecksumCalculator &checksum_calculator;
    std::string server_address;
    uint32_t next_sequence;
    uint64_t current_snapshot_id;
    size_t total_fragments;
    size_t received_fragments;
    std::vector<std::vector<uint8_t>> snapshot_fragments;
    State state;
};

/**
 * @brief CRC32校验和计算器实现
 */
uint32_t CRC32Calculator::calculate(const void *data, size_t size) {
    static const uint32_t crc_table[256] = {
        0x00000000, 0x77073096, 0xee0e612c, 0x990951ba, 0x076dc419, 0x706af48f, 0xe963a535, 0x9e6495a3,
        0x0edb8832, 0x79dcb8a4, 0xe0d5e91e, 0x97d2d988, 0x09b64c2b, 0x7eb17cbd, 0xe7b82d07, 0x90bf1d91,
        0x1db71064, 0x6ab020f2, 0xf3b97148, 0x84be41de, 0x1adad47d, 0x6ddde4eb, 0xf4d4b551, 0x83d385c7,
        0x136c9856, 0x646ba8c0, 0xfd62f97a, 0x8a65c9ec, 0x14015c4f, 0x63066cd9, 0xfa0f3d63, 0x8d080df5,
        0x3b6e20c8, 0x4c69105e, 0xd56041e4, 0xa2677172, 0x3c03e4d1, 0x4b04d447, 0xd20d85fd, 0xa50ab56b,
        0x35b5a8fa, 0x42b2986c, 0xdbbbc9d6, 0xacbcf940, 0x32d86ce3, 0x45df5c75, 0xdcd60dcf, 0xabd13d59,
        0x26d930ac, 0x51de003a, 0xc8d75180, 0xbfd06116, 0x21b4f4b5, 0x56b3c423, 0xcfba9599, 0xb8bda50f,
        0x2802b89e, 0x5f058808, 0xc60cd9b2, 0xb10be924, 0x2f6f7c87, 0x58684c11, 0xc1611dab, 0xb6662d3d,
        0x76dc4190, 0x01db7106, 0x98d220bc, 0xefd5102a, 0x71b18589, 0x06b6b51f, 0x9fbfe4a5, 0xe8b8d433,
        0x7807c9a2, 0x0f00f934, 0x9609a88e, 0xe10e9818, 0x7f6a0dbb, 0x086d3d2d, 0x91646c97, 0xe6635c01,
        0x6b6b51f4, 0x1c6c6162, 0x856530d8, 0xf262004e, 0x6c0695ed, 0x1b01a57b, 0x8208f4c1, 0xf50fc457,
        0x65b0d9c6, 0x12b7e950, 0x8bbeb8ea, 0xfcb9887c, 0x62dd1ddf, 0x15da2d49, 0x8cd37cf3, 0xfbd44c65,
        0x4db26158, 0x3ab551ce, 0xa3bc0074, 0xd4bb30e2, 0x4adfa541, 0x3dd895d7, 0xa4d1c46d, 0xd3d6f4fb,
        0x4369e96a, 0x346ed9fc, 0xad678846, 0xda60b8d0, 0x44042d73, 0x33031de5, 0xaa0a4c5f, 0xdd0d7cc9,
        0x5005713c, 0x270241aa, 0xbe0b1010, 0xc90c2086, 0x5768b525, 0x206f85b3, 0xb966d409, 0xce61e49f,
        0x5edef90e, 0x29d9c998, 0xb0d09822, 0xc7d7a8b4, 0x59b33d17, 0x2eb40d81, 0xb7bd5c3b, 0xc0ba6cad,
        0xedb88320, 0x9abfb3b6, 0x03b6e20c, 0x74b1d29a, 0xead54739, 0x9dd277af, 0x04db2615, 0x73dc1683,
        0xe3630b12, 0x94643b84, 0x0d6d6a3e, 0x7a6a5aa8, 0xe40ecf0b, 0x9309ff9d, 0x0a00ae27, 0x7d079eb1,
        0xf00f9344, 0x8708a3d2, 0x1e01f268, 0x6906c2fe, 0xf762575d, 0x806567cb, 0x196c3671, 0x6e6b06e7,
        0xfed41b76, 0x89d32be0, 0x10da7a5a, 0x67dd4acc, 0xf9b9df6f, 0x8ebeeff9, 0x17b7be43, 0x60b08ed5,
        0xd6d6a3e8, 0xa1d1937e, 0x38d8c2c4, 0x4fdff252, 0xd1bb67f1, 0xa6bc5767, 0x3fb506dd, 0x48b2364b,
        0xd80d2bda, 0xaf0a1b4c, 0x36034af6, 0x41047a60, 0xdf60efc3, 0xa867df55, 0x316e8eef, 0x4669be79,
        0xcb61b38c, 0xbc66831a, 0x256fd2a0, 0x5268e236, 0xcc0c7795, 0xbb0b4703, 0x220216b9, 0x5505262f,
        0xc5ba3bbe, 0xb2bd0b28, 0x2bb45a92, 0x5cb36a04, 0xc2d7ffa7, 0xb5d0cf31, 0x2cd99e8b, 0x5bdeae1d,
        0x9b64c2b0, 0xec63f226, 0x756aa39c, 0x026d930a, 0x9c0906a9, 0xeb0e363f, 0x72076785, 0x05005713,
        0x95bf4a82, 0xe2b87a14, 0x7bb12bae, 0x0cb61b38, 0x92d28e9b, 0xe5d5be0d, 0x7cdcefb7, 0x0bdbdf21,
        0x86d3d2d4, 0xf1d4e242, 0x68ddb3f8, 0x1fda836e, 0x81be16cd, 0xf6b9265b, 0x6fb077e1, 0x18b74777,
        0x88085ae6, 0xff0f6a70, 0x66063bca, 0x11010b5c, 0x8f659eff, 0xf862ae69, 0x616bffd3, 0x166ccf45,
        0xa00ae278, 0xd70dd2ee, 0x4e048354, 0x3903b3c2, 0xa7672661, 0xd06016f7, 0x4969474d, 0x3e6e77db,
        0xaed16a4a, 0xd9d65adc, 0x40df0b66, 0x37d83bf0, 0xa9bcae53, 0xdebb9ec5, 0x47b2cf7f, 0x30b5ffe9,
        0xbdbdf21c, 0xcabac28a, 0x53b39330, 0x24b4a3a6, 0xbad03605, 0xcdd70693, 0x54de5729, 0x23d967bf,
        0xb3667a2e, 0xc4614ab8, 0x5d681b02, 0x2a6f2b94, 0xb40bbe37, 0xc30c8ea1, 0x5a05df1b, 0x2d02ef8d
    };
    
    uint32_t crc = 0xffffffff;
    const uint8_t *byte_data = static_cast<const uint8_t *>(data);
    
    for(size_t i = 0; i < size; ++i) {
        crc = (crc >> 8) ^ crc_table[(crc & 0xff) ^ byte_data[i]];
    }
    
    return ~crc;
}

/**
 * @brief Utility function to create a distributed replay server.
 * @tparam Registry Type of registry to use.
 * @tparam Serializer Type of serializer to use.
 * @param registry A valid reference to a registry.
 * @param serializer A valid reference to a serializer.
 * @param transport A valid reference to a network transport.
 * @param checksum_calculator A valid reference to a checksum calculator.
 * @return A properly initialized distributed replay server.
 */
template<typename Registry, typename Serializer>
basic_distributed_replay_server<Registry, Serializer> distributed_replay_server(
    Registry &registry, Serializer &serializer, NetworkTransport &transport, ChecksumCalculator &checksum_calculator) {
    return basic_distributed_replay_server<Registry, Serializer>{registry, serializer, transport, checksum_calculator};
}

/**
 * @brief Utility function to create a distributed replay client.
 * @tparam Registry Type of registry to use.
 * @tparam Serializer Type of serializer to use.
 * @param registry A valid reference to a registry.
 * @param serializer A valid reference to a serializer.
 * @param transport A valid reference to a network transport.
 * @param checksum_calculator A valid reference to a checksum calculator.
 * @return A properly initialized distributed replay client.
 */
template<typename Registry, typename Serializer>
basic_distributed_replay_client<Registry, Serializer> distributed_replay_client(
    Registry &registry, Serializer &serializer, NetworkTransport &transport, ChecksumCalculator &checksum_calculator) {
    return basic_distributed_replay_client<Registry, Serializer>{registry, serializer, transport, checksum_calculator};
}

} // namespace entt

#endif // ENTT_ENTITY_DISTRIBUTED_REPLAY_HPP
