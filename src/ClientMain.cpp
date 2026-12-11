/// @file
/// @brief PING/ECHO 검증과 로비 명령을 지원하는 콘솔 클라이언트.
#include "LobbyPackets.hpp"
#include "Winsock.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <exception>
#include <iostream>
#include <string>
#include <syncstream>
#include <thread>
#include <utility>

namespace {

/// 부분 송신을 고려해 주어진 바이트를 모두 보낼 때까지 send를 반복한다.
void send_all(SOCKET socket, std::span<const std::uint8_t> bytes) {
    while (!bytes.empty()) {
        const int count = send(socket, reinterpret_cast<const char*>(bytes.data()),
                               static_cast<int>(bytes.size()), 0);
        if (count == SOCKET_ERROR) {
            throw network_error("send", WSAGetLastError());
        }
        if (count == 0) {
            throw std::runtime_error("Connection closed during send");
        }
        bytes = bytes.subspan(count);
    }
}

/// 주어진 버퍼가 채워질 때까지 recv를 반복한다. 중간에 연결이 닫히면 예외를 던진다.
void receive_exactly(SOCKET socket, std::span<std::uint8_t> bytes) {
    while (!bytes.empty()) {
        const int count = recv(socket, reinterpret_cast<char*>(bytes.data()),
                               static_cast<int>(bytes.size()), 0);
        if (count == SOCKET_ERROR) {
            throw network_error("recv", WSAGetLastError());
        }
        if (count == 0) {
            throw std::runtime_error("Connection closed during receive");
        }
        bytes = bytes.subspan(count);
    }
}

/// 헤더의 타입과 길이를 먼저 확인한 뒤 본문을 읽어 예상 바이트와 비교한다.
void verify_response(SOCKET socket, protocol::Type expected, std::span<const std::uint8_t> payload) {
    std::array<std::uint8_t, protocol::header_size> bytes{};
    receive_exactly(socket, bytes);
    const auto header = protocol::decode_header(bytes);
    if (header.m_type != expected || header.m_size != bytes.size() + payload.size()) {
        throw std::runtime_error("Unexpected response header");
    }
    protocol::Bytes body(payload.size());
    receive_exactly(socket, body);
    if (!std::ranges::equal(body, payload)) {
        throw std::runtime_error("Unexpected response payload");
    }
}

struct LobbyMessage {
    protocol::Type m_type;
    protocol::Bytes m_payload;
};

LobbyMessage read_lobby_message(SOCKET socket) {
    std::array<std::uint8_t, protocol::header_size> header_bytes{};
    receive_exactly(socket, header_bytes);
    const auto header = protocol::decode_header(header_bytes);
    protocol::Bytes payload(header.m_size - header_bytes.size());
    receive_exactly(socket, payload);
    return {header.m_type, std::move(payload)};
}

/// 명령 입력과 독립적으로 방 목록과 참가자 상태를 출력한다.
void read_lobby_events(SOCKET socket) {
    using protocol::Type;
    for (;;) {
        const auto message = read_lobby_message(socket);
        const auto text = lobby_wire::text_view(message.m_payload);
        std::osyncstream output(std::cout);
        switch (message.m_type) {
        case Type::lobby_result:
            output << text << '\n';
            break;
        case Type::lobby_snapshot:
            output << text;
            break;
        default:
            throw std::runtime_error("Unexpected lobby packet");
        }
        output << std::flush;
    }
}

bool send_lobby_command(SOCKET socket, std::string_view line) {
    using protocol::Type;
    struct Command {
        std::string_view m_name;
        Type m_type;
        std::size_t m_max_argument;
    };
    constexpr std::array commands{
        Command{"list", Type::list_rooms, 0},
        Command{"create", Type::create_room, 20},
        Command{"join", Type::join_room, 10},
        Command{"ready", Type::toggle_ready, 0},
        Command{"start", Type::start_room, 0},
        Command{"leave", Type::leave_room, 0},
    };
    const auto space = line.find(' ');
    const auto name = line.substr(0, space);
    const auto argument = space == std::string_view::npos ? std::string_view{} : line.substr(space + 1);
    for (const auto& command : commands) {
        if (command.m_name == name && argument.size() <= command.m_max_argument &&
            (command.m_max_argument == 0 || !argument.empty())) {
            send_all(socket, lobby_wire::encode_text(command.m_type, argument));
            return true;
        }
    }
    return false;
}

void run_lobby(SOCKET socket, std::string_view nickname) {
    using protocol::Type;
    if (nickname.empty() || nickname.size() > 20) {
        throw std::invalid_argument("Nickname must contain 1 to 20 characters");
    }
    send_all(socket, lobby_wire::encode_text(Type::lobby_login, nickname));
    const auto login = read_lobby_message(socket);
    const auto result = lobby_wire::text_view(login.m_payload);
    if (login.m_type != Type::lobby_result || result != "OK") {
        throw std::runtime_error("Login failed: " + std::string(result));
    }

    constexpr auto help = "Commands: list | create NAME | join ID | ready | start | leave | quit\n";
    std::cout << "Signed in as " << nickname << '\n' << help << std::flush;
    std::atomic_bool stopping{};
    std::exception_ptr read_error;
    std::thread reader([&] {
        try {
            read_lobby_events(socket);
        } catch (const std::exception& error) {
            if (!stopping.load()) {
                read_error = std::current_exception();
                std::osyncstream(std::cerr) << error.what() << '\n';
            }
        }
    });
    std::exception_ptr write_error;
    try {
        std::string command;
        while (std::getline(std::cin, command) && command != "quit") {
            if (!send_lobby_command(socket, command)) {
                std::osyncstream(std::cout) << help << std::flush;
            }
        }
    } catch (...) {
        write_error = std::current_exception();
    }
    stopping = true;
    shutdown(socket, SD_BOTH);
    reader.join();
    if (write_error) {
        std::rethrow_exception(write_error);
    }
    if (read_error) {
        throw std::runtime_error("Lobby connection ended");
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        const bool lobby = argc > 1 && std::string_view(argv[1]) == "--lobby";
        if ((!lobby && argc > 3) || (lobby && (argc < 3 || argc > 4))) {
            throw std::invalid_argument("Usage: packet_client [port] [message] | --lobby NICKNAME [port]");
        }
        const char* port_argument = lobby ? (argc == 4 ? argv[3] : "9000") : (argc > 1 ? argv[1] : "9000");
        const auto port = parse_port(port_argument);
        const std::string_view message = argc == 3 ? argv[2] : "Hello IOCP";
        const std::span payload(reinterpret_cast<const std::uint8_t*>(message.data()), message.size());
        Winsock winsock;
        Socket socket(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
        const auto address = loopback_address(port);
        if (connect(socket.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR) {
            throw network_error("connect", WSAGetLastError());
        }
        if (lobby) {
            run_lobby(socket.get(), argv[2]);
            return 0;
        }
        const DWORD timeout = 5000;
        if (setsockopt(socket.get(), SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout),
                       sizeof(timeout)) == SOCKET_ERROR) {
            throw network_error("setsockopt", WSAGetLastError());
        }

        send_all(socket.get(), protocol::encode(protocol::Type::ping));
        verify_response(socket.get(), protocol::Type::pong, {});
        std::cout << "PING -> PONG\n";

        send_all(socket.get(), protocol::encode(protocol::Type::echo_request, payload));
        verify_response(socket.get(), protocol::Type::echo_response, payload);
        std::cout << "ECHO -> " << message << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
