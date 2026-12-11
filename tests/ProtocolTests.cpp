#include "PacketHandlers.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>

using protocol::Bytes;
using protocol::Type;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::logic_error(message);
    }
}

template<class Action>
void rejects(Action action) {
    try {
        action();
    } catch (const std::runtime_error&) {
        return;
    }
    throw std::logic_error("Expected request rejection");
}

int main() {
    try {
        const auto ping = protocol::encode(Type::ping);
        require(ping == Bytes{0, 0, 0, 8, 1, 1, 0, 0}, "Unexpected wire format");
        const Bytes payload{0, 1, 0xff};
        const auto echo = protocol::encode(Type::echo_request, payload);
        auto combined = ping;
        combined.insert(combined.end(), echo.begin(), echo.end());
        const std::span<const std::uint8_t> stream{combined};

        for (std::size_t split = 0; split <= stream.size(); ++split) {
            protocol::StreamDecoder decoder;
            std::vector<Bytes> responses;
            const auto handle = [&](Type type, auto body) {
                responses.push_back(protocol::respond(type, body));
            };
            decoder.append(stream.first(split), handle);
            decoder.append(stream.subspan(split), handle);
            require(responses == std::vector{protocol::encode(Type::pong),
                                             protocol::encode(Type::echo_response, payload)},
                    "Split or coalesced frame decoded incorrectly");
        }

        for (const auto& malformed : std::array{
                 Bytes{0, 0, 0, 7, 1, 1, 0, 0},
                 Bytes{0, 0, 0xf0, 9, 1, 3, 0, 0},
                 Bytes{0, 0, 0, 8, 2, 1, 0, 0},
                 Bytes{0, 0, 0, 8, 1, 1, 0, 1}}) {
            rejects([&] {
                protocol::decode_header(
                    std::span<const std::uint8_t, protocol::header_size>{malformed});
            });
        }
        rejects([&] { protocol::respond(Type::ping, payload); });
        rejects([] { protocol::respond(Type::pong, {}); });
        rejects([] { protocol::respond(Type::echo_response, {}); });
        rejects([] { protocol::respond(static_cast<Type>(255), {}); });
        require(protocol::respond(Type::echo_request, {}) == protocol::encode(Type::echo_response),
                "Empty echo payload was rejected");

        const Bytes maximum(protocol::max_payload, 0xff);
        require(protocol::respond(Type::echo_request, maximum) ==
                    protocol::encode(Type::echo_response, maximum),
                "Maximum echo payload was rejected");
        rejects([] {
            protocol::respond(Type::echo_request, Bytes(protocol::max_payload + 1));
        });
        const auto frame = protocol::encode(Type::echo_request, maximum);
        protocol::StreamDecoder decoder;
        int decoded = 0;
        decoder.append(frame, [&](Type type, auto body) {
            require(type == Type::echo_request && std::ranges::equal(body, maximum),
                    "Maximum payload changed");
            ++decoded;
        });
        require(decoded == 1, "Maximum payload was not decoded");

        try {
            protocol::encode(Type::echo_request, Bytes(protocol::max_payload + 1));
            throw std::logic_error("Oversize payload was encoded");
        } catch (const std::length_error&) {
        }
        std::cout << "Protocol tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
