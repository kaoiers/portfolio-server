#pragma once

/// @file
/// @brief 연결별 수신 작업과 서버 발신을 위한 송신 큐 관리.

#include "Protocol.hpp"
#include "Winsock.hpp"

#include <array>
#include <deque>
#include <functional>

/**
 * @brief 한 연결에서 수신과 송신을 각각 하나씩 등록한다.
 * @details 서버가 완료 처리, 큐 삽입 및 종료 호출을 직렬화한다.
 * 소켓 종료 후에도 두 작업의 완료 통지가 모두 소비될 때까지 세션을 유지해야 한다.
 */
class Session {
public:
    using PacketHandler = std::function<void(protocol::Type, std::span<const std::uint8_t>)>;

    /// 연결 소켓의 소유권을 인수한다.
    explicit Session(Socket socket);
    /// 첫 I/O를 등록하기 전에 소켓을 서버의 IOCP 및 완료 키와 연결한다.
    void associate(HANDLE port, ULONG_PTR key);
    /// 첫 비동기 수신을 등록한다.
    void start();
    /// 완료된 작업을 식별하고 수신 프레임 처리 또는 부분 송신 재등록을 진행한다.
    void complete(OVERLAPPED* operation, bool succeeded, DWORD transferred, const PacketHandler& handle);
    /// 프레임을 FIFO에 추가한다. 큐 한도 초과나 송신 등록 실패 시 연결을 닫는다.
    void enqueue(std::span<const std::uint8_t> frame) noexcept;
    /// 소켓을 닫아 대기 중인 작업의 취소를 요청한다.
    void close();
    /// 닫힌 세션에서 더 이상 받을 완료 통지가 없는지 확인한다.
    bool drained() const;

private:
    struct Operation {
        OVERLAPPED m_overlapped{};
        WSABUF m_buffer{};
        bool m_pending{};
    };

    void receive();
    void send();
    void complete_send(DWORD transferred);

    static constexpr std::size_t m_max_queued_bytes = 256 * 1024;
    Socket m_socket;
    Operation m_read;
    Operation m_write;
    DWORD m_receive_flags{};
    std::array<std::uint8_t, 8192> m_input{};
    protocol::StreamDecoder m_decoder;
    std::deque<protocol::Bytes> m_output;
    std::size_t m_queued_bytes{};
    std::size_t m_sent{};
    bool m_closing{};
};
