/// @file
/// @brief 루프백 리스너와 IOCP 워커의 시작 및 종료 구현.
#include "IocpServer.hpp"

#include "LobbyPackets.hpp"
#include "PacketHandlers.hpp"

#include <algorithm>
#include <iostream>
#include <utility>

namespace {

/// 논블로킹 리스너를 열고 포트 0을 포함한 실제 바인딩 주소를 반환 인수에 기록한다.
Socket open_listener(std::uint16_t port, sockaddr_in& address) {
    Socket listener(WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, nullptr, 0, WSA_FLAG_OVERLAPPED));
    address = loopback_address(port);
    if (bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR) {
        throw network_error("bind", WSAGetLastError());
    }
    if (listen(listener.get(), SOMAXCONN) == SOCKET_ERROR) {
        throw network_error("listen", WSAGetLastError());
    }
    u_long nonblocking = 1;
    if (ioctlsocket(listener.get(), FIONBIO, &nonblocking) == SOCKET_ERROR) {
        throw network_error("ioctlsocket", WSAGetLastError());
    }
    int address_size = sizeof(address);
    if (getsockname(listener.get(), reinterpret_cast<sockaddr*>(&address), &address_size) == SOCKET_ERROR) {
        throw network_error("getsockname", WSAGetLastError());
    }
    return listener;
}

} // namespace

IocpServer::IocpServer()
    : m_port(CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 0)) {
    if (!m_port) {
        throw network_error("CreateIoCompletionPort", GetLastError());
    }
}

IocpServer::~IocpServer() {
    CloseHandle(m_port);
}

void IocpServer::stop_workers() {
    {
        std::unique_lock lock(m_sessions_mutex);
        m_lobby.clear();
        for (auto& entry : m_sessions) {
            entry.second->close();
        }

        // closesocket 이후에도 취소 완료가 도착한다. 완료를 소비할 때까지 세션을 해제하지 않는다.
        m_sessions_changed.wait(lock, [this] { return m_sessions.empty(); });
    }
    for (std::size_t index = 0; index < m_workers.size(); ++index) {
        PostQueuedCompletionStatus(m_port, 0, 0, nullptr);
    }
    for (auto& worker_thread : m_workers) {
        worker_thread.join();
    }
    m_workers.clear();
}

void IocpServer::run(std::uint16_t port, HANDLE stop_event) {
    try {
        sockaddr_in address{};
        const auto listener = open_listener(port, address);
        start_workers();
        std::cout << "Listening on 127.0.0.1:" << ntohs(address.sin_port) << std::endl;
        accept_connections(listener.get(), stop_event);
    } catch (...) {
        stop_workers();
        throw;
    }
    stop_workers();
}

void IocpServer::start_workers() {
    const auto worker_count = std::clamp(std::thread::hardware_concurrency(), 2u, 8u);
    m_workers.reserve(worker_count);
    for (unsigned int index = 0; index < worker_count; ++index) {
        m_workers.emplace_back(&IocpServer::worker, this);
    }
}

void IocpServer::accept_connections(SOCKET listener, HANDLE stop_event) {
    for (;;) {
        const auto stop_status = WaitForSingleObject(stop_event, 0);
        if (stop_status == WAIT_OBJECT_0) {
            return;
        }
        if (stop_status == WAIT_FAILED) {
            throw network_error("WaitForSingleObject", GetLastError());
        }
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(listener, &readable);
        timeval timeout{0, 100000};
        const int ready = select(0, &readable, nullptr, nullptr, &timeout);
        if (ready == SOCKET_ERROR) {
            throw network_error("select", WSAGetLastError());
        }
        if (ready > 0) {
            const SOCKET accepted = accept(listener, nullptr, nullptr);
            if (accepted != INVALID_SOCKET) {
                add_session(Socket(accepted));
            } else {
                const int error = WSAGetLastError();
                if (error != WSAECONNRESET && error != WSAEWOULDBLOCK) {
                    throw network_error("accept", error);
                }
            }
        }
    }
}

void IocpServer::add_session(Socket socket) {
    std::scoped_lock lock(m_sessions_mutex);
    if (m_sessions.size() >= m_max_sessions || m_next_key == 0) {
        return;
    }
    const auto id = m_next_key++;
    auto session = std::make_unique<Session>(std::move(socket));
    session->associate(m_port, id);
    auto& active = *m_sessions.emplace(id, std::move(session)).first->second;
    active.start();
    if (active.drained()) {
        remove_session(id);
    }
}

void IocpServer::remove_session(Lobby::PlayerId id) {
    m_sessions.erase(id);
    m_sessions_changed.notify_all();
    if (m_lobby.disconnect(id)) {
        publish_lobby();
    }
}

void IocpServer::publish_lobby() {
    const auto room_list = m_lobby.room_list();
    for (const auto& [id, session] : m_sessions) {
        if (m_lobby.signed_in(id)) {
            session->enqueue(lobby_wire::encode_text(protocol::Type::lobby_snapshot,
                                                     room_list + m_lobby.member_view(id)));
        }
    }
}

void IocpServer::worker() {
    for (;;) {
        DWORD transferred{};
        ULONG_PTR key{};
        OVERLAPPED* operation{};
        const bool succeeded = GetQueuedCompletionStatus(m_port, &transferred, &key, &operation, INFINITE);
        // 종료 통지는 OVERLAPPED 없이 게시한다. 실패한 I/O도 작업 포인터가 있으면 세션에 전달한다.
        if (!operation) {
            return;
        }

        const auto id = static_cast<Lobby::PlayerId>(key);
        std::scoped_lock lock(m_sessions_mutex);
        auto& session = *m_sessions.at(id);
        session.complete(operation, succeeded, transferred, [&](auto type, auto payload) {
            protocol::LobbyContext context{m_lobby, id};
            const auto frame = protocol::respond(type, payload, &context);
            session.enqueue(frame);
            if (context.m_refresh_all) {
                publish_lobby();
            } else if (context.m_refresh_self) {
                session.enqueue(lobby_wire::encode_text(protocol::Type::lobby_snapshot,
                                                        m_lobby.room_list() + m_lobby.member_view(id)));
            }
        });
        if (session.drained()) {
            remove_session(id);
        }
    }
}
