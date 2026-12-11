#pragma once

/// @file
/// @brief Winsock 초기화와 소켓 소유권을 관리하는 래퍼 및 주소 변환 도우미.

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

/// WSAStartup과 WSACleanup을 짝지어 호출한다. 소켓보다 오래 유지해야 한다.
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

/// 소켓 핸들을 단독 소유하는 이동 전용 객체. 소멸 시 closesocket을 호출한다.
class Socket {
public:
    explicit Socket(SOCKET value) : m_value(value) {
        if (value == INVALID_SOCKET) {
            throw network_error("socket", WSAGetLastError());
        }
    }

    ~Socket() { close(); }
    Socket(Socket&& other) noexcept : m_value(std::exchange(other.m_value, INVALID_SOCKET)) {}
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    /// 소유권 이전 없이 Winsock 호출에 사용할 핸들을 반환한다.
    SOCKET get() const { return m_value; }

    /// 소유한 소켓을 닫는다. 이미 닫은 객체에도 다시 호출할 수 있다.
    void close() {
        if (m_value != INVALID_SOCKET) {
            closesocket(std::exchange(m_value, INVALID_SOCKET));
        }
    }

private:
    SOCKET m_value;
};

/**
 * @brief 명령줄 인수를 TCP 포트로 변환한다.
 * @param argument 10진수 포트 문자열.
 * @param allow_ephemeral 운영체제가 포트를 선택하는 값 0의 허용 여부.
 * @return 검증된 16비트 포트 번호.
 * @throws std::invalid_argument 문자열이 숫자가 아니거나 허용 범위를 벗어난 경우.
 */
inline std::uint16_t parse_port(std::string_view argument, bool allow_ephemeral = false) {
    unsigned int port{};
    const auto end = argument.data() + argument.size();
    const auto [next, error] = std::from_chars(argument.data(), end, port);
    if (error != std::errc{} || next != end || port > 65535 || (port == 0 && !allow_ephemeral)) {
        throw std::invalid_argument("Invalid TCP port");
    }
    return static_cast<std::uint16_t>(port);
}

/// 호스트 바이트 순서의 포트로 IPv4 루프백 주소(127.0.0.1)를 구성한다.
inline sockaddr_in loopback_address(std::uint16_t port) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);
    return address;
}
