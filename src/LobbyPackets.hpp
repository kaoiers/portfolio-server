#pragma once

/// @file
/// @brief 로비 콘솔에서 사용하는 텍스트 페이로드 인코딩.

#include "Protocol.hpp"

#include <string_view>

namespace lobby_wire {

protocol::Bytes encode_text(protocol::Type type, std::string_view text);

std::string_view text_view(std::span<const std::uint8_t> payload);

} // namespace lobby_wire
