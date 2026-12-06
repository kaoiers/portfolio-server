#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace protocol {

using Bytes = std::vector<std::uint8_t>;
inline constexpr std::size_t header_size = 8;
inline constexpr std::size_t max_payload = 60 * 1024;
inline constexpr std::uint8_t version = 1;

enum class Type : std::uint8_t {
#define PACKET_TYPE(name, id, direction) name = id,
#include "PacketTypes.inc"
#undef PACKET_TYPE
};

namespace detail {

enum class Direction { unassigned, request, response };

inline constexpr auto directions_by_id = []() consteval {
    std::array<Direction, 256> directions{};
    const auto add = [&directions](Type type, Direction direction) {
        auto& slot = directions[static_cast<std::uint8_t>(type)];
        if (slot != Direction::unassigned) {
            throw "Duplicate packet ID";
        }
        slot = direction;
    };
#define PACKET_TYPE(name, id, direction) add(Type::name, Direction::direction);
#include "PacketTypes.inc"
#undef PACKET_TYPE
    return directions;
}();

} // namespace detail

struct Header {
    std::size_t size;
    Type type;
};

inline Bytes encode(Type type, std::span<const std::uint8_t> payload = {}) {
    if (payload.size() > max_payload) {
        throw std::length_error("Packet payload exceeds limit");
    }

    const auto size = header_size + payload.size();
    Bytes frame{
        static_cast<std::uint8_t>(size >> 24),
        static_cast<std::uint8_t>(size >> 16),
        static_cast<std::uint8_t>(size >> 8),
        static_cast<std::uint8_t>(size),
        version, static_cast<std::uint8_t>(type), 0, 0,
    };
    frame.insert(frame.end(), payload.begin(), payload.end());
    return frame;
}

inline Header decode_header(std::span<const std::uint8_t, header_size> bytes) {
    const auto size = (std::uint32_t{bytes[0]} << 24) |
                      (std::uint32_t{bytes[1]} << 16) |
                      (std::uint32_t{bytes[2]} << 8) | bytes[3];
    if (size < header_size || size > header_size + max_payload ||
        bytes[4] != version || bytes[6] != 0 || bytes[7] != 0) {
        throw std::runtime_error("Invalid packet header");
    }
    return {size, static_cast<Type>(bytes[5])};
}

class StreamDecoder {
public:
    // 입력 청크 안의 완성된 프레임만 전달하고, 마지막 미완성 프레임은 다음 수신까지 보존한다.
    template<class Handler>
    void append(std::span<const std::uint8_t> received, Handler&& handle) {
        pending_.insert(pending_.end(), received.begin(), received.end());
        std::span<const std::uint8_t> remaining{pending_};
        while (remaining.size() >= header_size) {
            const auto header = decode_header(remaining.first<header_size>());
            if (remaining.size() < header.size) {
                break;
            }
            handle(header.type, remaining.subspan(header_size, header.size - header_size));
            remaining = remaining.subspan(header.size);
        }
        const auto consumed = pending_.size() - remaining.size();
        pending_.erase(pending_.begin(), pending_.begin() + consumed);
    }

private:
    Bytes pending_;
};

} // namespace protocol
