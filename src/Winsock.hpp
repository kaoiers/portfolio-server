#pragma once

/// @file
/// @brief Winsock 초기화와 소켓 소유권을 관리하는 래퍼 및 주소 변환 도우미.

#include <winsock2.h>
#include <windows.h>

#include <cstdint>
#include <stdexcept>
#include <string_view>

std::runtime_error network_error(const char* operation, int code);

/// WSAStartup과 WSACleanup을 짝지어 호출한다. 소켓보다 오래 유지해야 한다.
class Winsock {
public:
    Winsock();

    ~Winsock();
    Winsock(const Winsock&) = delete;
    Winsock& operator=(const Winsock&) = delete;
};

/// 소켓 핸들을 단독 소유하는 이동 전용 객체. 소멸 시 closesocket을 호출한다.
class Socket {
public:
    explicit Socket(SOCKET value);

    ~Socket();
    Socket(Socket&& other) noexcept;
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    /// 소유권 이전 없이 Winsock 호출에 사용할 핸들을 반환한다.
    SOCKET get() const;

    /// 소유한 소켓을 닫는다. 이미 닫은 객체에도 다시 호출할 수 있다.
    void close();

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
std::uint16_t parse_port(std::string_view argument, bool allow_ephemeral = false);

/// 호스트 바이트 순서의 포트로 IPv4 루프백 주소(127.0.0.1)를 구성한다.
sockaddr_in loopback_address(std::uint16_t port);
