#pragma once

/// @file
/// @brief 로비 콘솔에서 사용하는 텍스트 페이로드 인코딩.

#include "Protocol.hpp"

#include <string_view>

namespace lobby_wire {

inline protocol::Bytes encode_text(protocol::Type type, std::string_view text) {
    return protocol::encode(type, {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
}

inline std::string_view text_view(std::span<const std::uint8_t> payload) {
    return payload.empty() ? std::string_view{} :
           std::string_view{reinterpret_cast<const char*>(payload.data()), payload.size()};
}

} // namespace lobby_wire
