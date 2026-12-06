#pragma once

#include "Session.hpp"

#include <condition_variable>
#include <thread>
#include <unordered_map>
#include <vector>

class IocpServer {
public:
    IocpServer();
    ~IocpServer();

    void run(std::uint16_t port, HANDLE stop_event);

private:
    void start_workers();
    void accept_connections(SOCKET listener, HANDLE stop_event);
    void stop_workers();
    void add_session(Socket socket);
    void remove_session(ULONG_PTR key);
    void worker();

    static constexpr std::size_t max_sessions = 256;
    HANDLE port_{};
    std::vector<std::thread> workers_;
    std::mutex sessions_mutex_;
    std::condition_variable sessions_changed_;
    std::unordered_map<ULONG_PTR, std::shared_ptr<Session>> sessions_;
    ULONG_PTR next_key_ = 1;
};
