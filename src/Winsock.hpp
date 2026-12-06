#pragma once

#include <winsock2.h>
#include <windows.h>

#include <charconv>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

inline std::runtime_error network_error(const char* operation, int code) {
    return std::runtime_error(std::string(operation) + " failed (" + std::to_string(code) + ")");
}

class Winsock {
public:
    Winsock() {
        WSADATA data{};
        const int error = WSAStartup(MAKEWORD(2, 2), &data);
        if (error != 0) {
            throw network_error("WSAStartup", error);
        }
    }

    ~Winsock() { WSACleanup(); }
    Winsock(const Winsock&) = delete;
    Winsock& operator=(const Winsock&) = delete;
};

class Socket {
public:
    explicit Socket(SOCKET value) : value_(value) {
        if (value == INVALID_SOCKET) {
            throw network_error("socket", WSAGetLastError());
        }
    }

    ~Socket() { close(); }
    Socket(Socket&& other) noexcept : value_(std::exchange(other.value_, INVALID_SOCKET)) {}
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    SOCKET get() const { return value_; }

    void close() {
        if (value_ != INVALID_SOCKET) {
            closesocket(std::exchange(value_, INVALID_SOCKET));
        }
    }

private:
    SOCKET value_;
};

inline std::uint16_t parse_port(std::string_view argument, bool allow_ephemeral = false) {
    unsigned int port{};
    const auto end = argument.data() + argument.size();
    const auto [next, error] = std::from_chars(argument.data(), end, port);
    if (error != std::errc{} || next != end || port > 65535 || (port == 0 && !allow_ephemeral)) {
        throw std::invalid_argument("Invalid TCP port");
    }
    return static_cast<std::uint16_t>(port);
}

inline sockaddr_in loopback_address(std::uint16_t port) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);
    return address;
}
