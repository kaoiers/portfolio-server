#include "Winsock.hpp"

#include <charconv>
#include <string>
#include <utility>

std::runtime_error network_error(const char* operation, int code) {
    return std::runtime_error(std::string(operation) + " failed (" + std::to_string(code) + ")");
}

Winsock::Winsock() {
    WSADATA data{};
    const int error = WSAStartup(MAKEWORD(2, 2), &data);
    if (error != 0) {
        throw network_error("WSAStartup", error);
    }
}

Winsock::~Winsock() { WSACleanup(); }

Socket::Socket(SOCKET value) : m_value(value) {
    if (value == INVALID_SOCKET) {
        throw network_error("socket", WSAGetLastError());
    }
}

Socket::~Socket() { close(); }

Socket::Socket(Socket&& other) noexcept : m_value(std::exchange(other.m_value, INVALID_SOCKET)) {}

SOCKET Socket::get() const { return m_value; }

void Socket::close() {
    if (m_value != INVALID_SOCKET) {
        closesocket(std::exchange(m_value, INVALID_SOCKET));
    }
}

std::uint16_t parse_port(std::string_view argument, bool allow_ephemeral) {
    unsigned int port{};
    const auto end = argument.data() + argument.size();
    const auto [next, error] = std::from_chars(argument.data(), end, port);
    if (error != std::errc{} || next != end || port > 65535 || (port == 0 && !allow_ephemeral)) {
        throw std::invalid_argument("Invalid TCP port");
    }
    return static_cast<std::uint16_t>(port);
}

sockaddr_in loopback_address(std::uint16_t port) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);
    return address;
}
