#pragma once

/// @file
/// @brief 연결별 소켓, 프레임 디코더, 비동기 작업의 수명 관리.

#include "Protocol.hpp"
#include "Winsock.hpp"

#include <array>
#include <memory>
#include <mutex>

/**
 * @brief 연결 하나의 요청 수신과 응답 송신을 순차적으로 처리한다.
 * @details 수신으로 생성한 응답을 모두 보낸 뒤 다음 수신을 등록한다.
 * 동시에 등록된 작업은 하나이므로 동일한 OVERLAPPED와 WSABUF를 재사용한다.
 * 등록된 작업이 취소된 경우에도 워커가 완료 통지를 처리할 때까지 객체를 유지해야 한다.
 */
class Session {
public:
    /// 연결 소켓의 소유권을 인수한다.
    explicit Session(Socket socket);

    /**
     * @brief 소켓을 기존 IOCP에 연결한다. 첫 작업을 등록하기 전에 호출한다.
     * @param port 서버의 IOCP 핸들.
     * @param key 완료 통지에서 이 세션을 식별하는 키.
     */
    void associate(HANDLE port, ULONG_PTR key);
    /// 첫 비동기 수신을 등록한다. 등록에 실패하면 소켓을 닫고 false를 반환한다.
    bool start();
    /**
     * @brief 완료된 작업을 처리하고 다음 송수신을 등록한다.
     * @param succeeded IOCP가 전달한 작업 성공 여부.
     * @param transferred 해당 작업에서 전송된 바이트 수.
     * @return 세션을 계속 유지하면 true, 서버가 세션을 제거해야 하면 false.
     */
    bool complete(bool succeeded, DWORD transferred);
    /// 소켓을 닫아 대기 중인 I/O의 취소를 요청한다.
    void close();

private:
    enum class State { receiving, sending, closing };

    /// 완성된 요청의 응답을 순서대로 모아 송신하거나 다음 수신을 등록한다.
    bool complete_receive(DWORD transferred);
    /// 부분 송신이면 남은 바이트를 등록하고, 모두 전송했으면 수신으로 전환한다.
    bool complete_send(DWORD transferred);
    bool receive();
    bool send();
    bool fail();

    Socket socket_;
    std::mutex mutex_; ///< 워커의 완료 처리와 종료 요청이 상태를 동시에 수정하지 못하게 한다.
    OVERLAPPED operation_{};
    WSABUF buffer_{};
    DWORD receive_flags_{};
    std::array<std::uint8_t, 8192> input_{};
    protocol::StreamDecoder decoder_;
    protocol::Bytes output_;
    std::size_t sent_{}; ///< 현재 응답 묶음에서 이미 송신한 바이트 수.
    State state_{State::receiving};
};
