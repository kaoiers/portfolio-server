#pragma once

/// @file
/// @brief 클라이언트 요청의 등록, 길이 검증, 핸들러 호출.

#include "Protocol.hpp"

#include <array>

namespace protocol {
namespace detail {

using Payload = std::span<const std::uint8_t>;
using RequestHandler = Bytes (*)(Payload);

/// 클라이언트 요청 한 종류에 적용되는 길이 규칙과 처리 함수.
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

/// 각 클라이언트 요청을 한 번씩 등록한다. 허용 크기 범위에는 양 끝값이 포함된다.
inline constexpr std::array requests{
    Request{Type::ping, 0, 0, handle_ping},
    Request{Type::echo_request, 0, max_payload, handle_echo},
};

/// 등록 정보를 1바이트 ID로 조회할 수 있게 변환하고 등록 누락과 구성 오류를 검사한다.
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

/**
 * @brief 등록된 요청 핸들러를 호출해 송신할 응답 프레임을 생성한다.
 * @param type 수신 프레임의 패킷 ID.
 * @param payload 프레임의 헤더를 제외한 바이트.
 * @return 핸들러가 직렬화한 응답 프레임.
 * @throws std::runtime_error 요청 ID가 미등록이거나 페이로드 길이가 허용 범위를 벗어난 경우.
 */
inline Bytes respond(Type type, std::span<const std::uint8_t> payload) {
    const auto* request = detail::requests_by_id[static_cast<std::uint8_t>(type)];
    if (!request || payload.size() < request->min_payload ||
        payload.size() > request->max_payload) {
        throw std::runtime_error("Invalid request packet");
    }
    return request->handle(payload);
}

} // namespace protocol
