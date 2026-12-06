#pragma once

#include "Protocol.hpp"

#include <array>

namespace protocol {
namespace detail {

using Payload = std::span<const std::uint8_t>;
using RequestHandler = Bytes (*)(Payload);

struct Request {
    Type type;
    std::size_t min_payload;
    std::size_t max_payload;
    RequestHandler handle;
};

inline Bytes handle_ping(Payload) {
    return encode(Type::pong);
}

inline Bytes handle_echo(Payload payload) {
    return encode(Type::echo_response, payload);
}

// Register client-to-server packet types here, with their allowed payload sizes.
inline constexpr std::array requests{
    Request{Type::ping, 0, 0, handle_ping},
    Request{Type::echo_request, 0, max_payload, handle_echo},
};

consteval auto index_requests() {
    std::array<const Request*, directions_by_id.size()> by_id{};
    for (const auto& request : requests) {
        const auto id = static_cast<std::uint8_t>(request.type);
        if (by_id[id]) {
            throw "Duplicate request packet ID";
        }
        if (directions_by_id[id] != Direction::request) {
            throw "Only client requests can have request handlers";
        }
        if (!request.handle || request.min_payload > request.max_payload ||
            request.max_payload > max_payload) {
            throw "Invalid request packet registration";
        }
        by_id[id] = &request;
    }
    for (std::size_t id = 0; id < by_id.size(); ++id) {
        if (directions_by_id[id] == Direction::request && !by_id[id]) {
            throw "Missing request packet handler";
        }
    }
    return by_id;
}

inline constexpr auto requests_by_id = index_requests();

} // namespace detail

inline Bytes respond(Type type, std::span<const std::uint8_t> payload) {
    const auto* request = detail::requests_by_id[static_cast<std::uint8_t>(type)];
    if (!request || payload.size() < request->min_payload ||
        payload.size() > request->max_payload) {
        throw std::runtime_error("Invalid request packet");
    }
    return request->handle(payload);
}

} // namespace protocol
