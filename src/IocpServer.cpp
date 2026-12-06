#include "IocpServer.hpp"

#include <algorithm>
#include <iostream>

IocpServer::IocpServer()
    : port_(CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 0)) {
    if (!port_) {
        throw network_error("CreateIoCompletionPort", GetLastError());
    }
}

IocpServer::~IocpServer() {
    {
        std::unique_lock lock(sessions_mutex_);
        for (auto& entry : sessions_) {
            entry.second->close();
        }

        // closesocket 이후에도 취소 완료가 도착한다. 완료를 소비할 때까지 세션을 해제하지 않는다.
        sessions_changed_.wait(lock, [this] { return sessions_.empty(); });
    }
    for (std::size_t index = 0; index < workers_.size(); ++index) {
        PostQueuedCompletionStatus(port_, 0, 0, nullptr);
    }
    for (auto& worker_thread : workers_) {
        worker_thread.join();
    }
    CloseHandle(port_);
}

void IocpServer::run(std::uint16_t port, HANDLE stop_event) {
    Socket listener(WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, nullptr, 0, WSA_FLAG_OVERLAPPED));
    auto address = loopback_address(port);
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

    const auto worker_count = std::clamp(std::thread::hardware_concurrency(), 2u, 8u);
    for (unsigned int index = 0; index < worker_count; ++index) {
        workers_.emplace_back(&IocpServer::worker, this);
    }
    std::cout << "Listening on 127.0.0.1:" << ntohs(address.sin_port) << std::endl;

    while (WaitForSingleObject(stop_event, 0) == WAIT_TIMEOUT) {
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(listener.get(), &readable);
        timeval timeout{0, 100000};
        const int ready = select(0, &readable, nullptr, nullptr, &timeout);
        if (ready == SOCKET_ERROR) {
            throw network_error("select", WSAGetLastError());
        }
        if (ready > 0) {
            const SOCKET accepted = accept(listener.get(), nullptr, nullptr);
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
    auto session = std::make_shared<Session>(std::move(socket));
    ULONG_PTR key{};
    {
        std::scoped_lock lock(sessions_mutex_);
        if (sessions_.size() >= max_sessions) {
            return;
        }
        key = next_key_++;
        session->associate(port_, key);
        sessions_.emplace(key, session);
    }

    if (!session->start()) {
        remove_session(key);
    }
}

void IocpServer::remove_session(ULONG_PTR key) {
    std::scoped_lock lock(sessions_mutex_);
    sessions_.erase(key);
    sessions_changed_.notify_all();
}

void IocpServer::worker() {
    for (;;) {
        DWORD transferred{};
        ULONG_PTR key{};
        OVERLAPPED* operation{};
        const bool succeeded = GetQueuedCompletionStatus(port_, &transferred, &key, &operation, INFINITE);
        if (!operation) {
            return;
        }

        std::shared_ptr<Session> session;
        {
            std::scoped_lock lock(sessions_mutex_);
            session = sessions_.at(key);
        }
        if (!session->complete(succeeded, transferred)) {
            remove_session(key);
        }
    }
}
