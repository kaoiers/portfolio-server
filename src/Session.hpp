#pragma once

#include "Protocol.hpp"
#include "Winsock.hpp"

#include <array>
#include <memory>
#include <mutex>

class Session {
public:
    explicit Session(Socket socket);

    void associate(HANDLE port, ULONG_PTR key);
    bool start();
    bool complete(bool succeeded, DWORD transferred);
    void close();

private:
    bool receive();
    bool send();
    bool fail();

    Socket socket_;
    std::mutex mutex_;
    OVERLAPPED operation_{};
    WSABUF buffer_{};
    DWORD receive_flags_{};
    std::array<std::uint8_t, 8192> input_{};
    protocol::StreamDecoder decoder_;
    protocol::Bytes output_;
    std::size_t sent_{};
    bool sending_{};
    bool closing_{};
};
