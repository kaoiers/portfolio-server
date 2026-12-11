#pragma once

/// @file
/// @brief TCP 연결 수락과 IOCP 워커 관리를 제공하는 서버 인터페이스.

#include "Lobby.hpp"
#include "Session.hpp"

#include <condition_variable>
#include <memory>
#include <thread>
#include <unordered_map>
#include <vector>

/// 루프백 리스너, 완료 통지 워커, 연결별 세션을 관리한다.
class IocpServer {
public:
    /// 세션 소켓과 워커가 공유할 IOCP를 생성한다.
    IocpServer();
    /// run()이 반환한 뒤 IOCP 핸들을 해제한다.
    ~IocpServer();

    /**
     * @brief 리스닝을 시작하고 종료 이벤트가 신호 상태가 될 때까지 접속을 수락한다.
     * @param port TCP 포트. 0을 지정하면 운영체제가 포트를 선택한다.
     * @param stop_event 호출자가 소유하는 종료 이벤트. run()이 반환할 때까지 유효해야 한다.
     * @details 정상 종료와 예외 경로에서 세션과 워커를 정리한다.
     * 같은 인스턴스의 run()은 동시에 호출하지 않는다.
     */
    void run(std::uint16_t port, HANDLE stop_event);

private:
    void start_workers();
    void accept_connections(SOCKET listener, HANDLE stop_event);
    /// 세션의 I/O 취소 완료를 모두 처리한 뒤 종료 통지를 게시하고 워커에 합류한다.
    void stop_workers();
    /// 접속 한도를 확인하고 첫 수신을 등록하기 전에 세션을 완료 키로 조회할 수 있게 한다.
    void add_session(Socket socket);
    void remove_session(Lobby::PlayerId id);
    /// 로그인한 세션마다 공개 방 목록과 자신이 속한 방의 상태를 전송한다.
    void publish_lobby();
    /// 완료 통지를 세션에 전달하고, 세션이 닫혔으면 소유 목록에서 제거한다.
    void worker();

    static constexpr std::size_t m_max_sessions = 256;
    HANDLE m_port{};
    std::vector<std::thread> m_workers;
    std::mutex m_sessions_mutex; ///< 세션 I/O 완료 및 로비 상태 변경과 발신 순서를 직렬화한다.
    std::condition_variable m_sessions_changed;
    std::unordered_map<Lobby::PlayerId, std::unique_ptr<Session>> m_sessions;
    Lobby m_lobby;
    Lobby::PlayerId m_next_key = 1;
};
