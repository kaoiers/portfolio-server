#include "Protocol.hpp"
#include "Winsock.hpp"

#include <algorithm>
#include <array>
#include <iostream>

namespace {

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

void verify_response(SOCKET socket, protocol::Type expected, std::span<const std::uint8_t> payload) {
    std::array<std::uint8_t, protocol::header_size> bytes{};
    receive_exactly(socket, bytes);
    const auto header = protocol::decode_header(bytes);
    if (header.type != expected || header.size != bytes.size() + payload.size()) {
        throw std::runtime_error("Unexpected response header");
    }
    protocol::Bytes body(payload.size());
    receive_exactly(socket, body);
    if (!std::ranges::equal(body, payload)) {
        throw std::runtime_error("Unexpected response payload");
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc > 3) {
            throw std::invalid_argument("Usage: packet_client [port] [message]");
        }
        const auto port = parse_port(argc > 1 ? argv[1] : "9000");
        const std::string_view message = argc == 3 ? argv[2] : "Hello IOCP";
        const std::span payload(reinterpret_cast<const std::uint8_t*>(message.data()), message.size());
        Winsock winsock;
        Socket socket(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
        const auto address = loopback_address(port);
        if (connect(socket.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR) {
            throw network_error("connect", WSAGetLastError());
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
