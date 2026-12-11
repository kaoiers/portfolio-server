#include "Protocol.hpp"

#include <stdexcept>

namespace protocol {

Bytes encode(Type type, std::span<const std::uint8_t> payload) {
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

Header decode_header(std::span<const std::uint8_t, header_size> bytes) {
    const auto size = (std::uint32_t{bytes[0]} << 24) |
                      (std::uint32_t{bytes[1]} << 16) |
                      (std::uint32_t{bytes[2]} << 8) | bytes[3];
    if (size < header_size || size > header_size + max_payload ||
        bytes[4] != version || bytes[6] != 0 || bytes[7] != 0) {
        throw std::runtime_error("Invalid packet header");
    }
    return {size, static_cast<Type>(bytes[5])};
}

void StreamDecoder::append(std::span<const std::uint8_t> received, const FrameHandler& handle) {
    m_pending.insert(m_pending.end(), received.begin(), received.end());
    std::span<const std::uint8_t> remaining{m_pending};
    while (remaining.size() >= header_size) {
        const auto header = decode_header(remaining.first<header_size>());
        if (remaining.size() < header.m_size) {
            break;
        }
        handle(header.m_type, remaining.subspan(header_size, header.m_size - header_size));
        remaining = remaining.subspan(header.m_size);
    }
    const auto consumed = m_pending.size() - remaining.size();
    m_pending.erase(m_pending.begin(), m_pending.begin() + consumed);
}

} // namespace protocol
