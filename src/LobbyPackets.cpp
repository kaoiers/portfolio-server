#include "LobbyPackets.hpp"

namespace lobby_wire {

protocol::Bytes encode_text(protocol::Type type, std::string_view text) {
    return protocol::encode(type, {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
}

std::string_view text_view(std::span<const std::uint8_t> payload) {
    return payload.empty() ? std::string_view{} :
           std::string_view{reinterpret_cast<const char*>(payload.data()), payload.size()};
}

} // namespace lobby_wire
