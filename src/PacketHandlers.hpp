#pragma once

/// @file
/// @brief 클라이언트 요청의 등록, 길이 검증, 핸들러 호출.

#include "Lobby.hpp"
#include "LobbyPackets.hpp"

#include <array>
#include <charconv>

namespace protocol {

/// 로비 요청의 발신 세션과 응답 뒤에 갱신할 상태 범위.
struct LobbyContext {
    Lobby& m_lobby;
    Lobby::PlayerId m_player_id;
    bool m_refresh_self{};
    bool m_refresh_all{};
};

namespace detail {

using Payload = std::span<const std::uint8_t>;
using RequestHandler = Bytes (*)(Payload, LobbyContext*);
enum class Access { connection, sign_in, signed_in };

/// 클라이언트 요청 한 종류에 적용되는 길이 규칙과 처리 함수.
struct Request {
    Type m_type;
    std::size_t m_min_payload;
    std::size_t m_max_payload;
    RequestHandler m_handle;
    Access m_access = Access::connection;
};

inline Bytes handle_ping(Payload, LobbyContext*) {
    return encode(Type::pong);
}

inline Bytes handle_echo(Payload payload, LobbyContext*) {
    return encode(Type::echo_response, payload);
}

inline Bytes lobby_result(std::string_view error) {
    if (error.empty()) {
        return lobby_wire::encode_text(Type::lobby_result, "OK");
    }
    return lobby_wire::encode_text(Type::lobby_result, "ERR " + std::string(error));
}

inline Bytes handle_login(Payload payload, LobbyContext* context) {
    const auto error = context->m_lobby.login(context->m_player_id, lobby_wire::text_view(payload));
    context->m_refresh_self = error.empty();
    return lobby_result(error);
}

inline Bytes handle_list(Payload, LobbyContext* context) {
    auto& lobby = context->m_lobby;
    return lobby_wire::encode_text(Type::lobby_snapshot,
                                   lobby.room_list() + lobby.member_view(context->m_player_id));
}

inline Bytes handle_create(Payload payload, LobbyContext* context) {
    const auto error = context->m_lobby.create(context->m_player_id, lobby_wire::text_view(payload));
    context->m_refresh_all = error.empty();
    return lobby_result(error);
}

inline Bytes handle_join(Payload payload, LobbyContext* context) {
    const auto text = lobby_wire::text_view(payload);
    Lobby::RoomId id{};
    const auto end = text.data() + text.size();
    const auto [next, error] = std::from_chars(text.data(), end, id);
    if (error != std::errc{} || next != end || id == 0) {
        return lobby_result("invalid_room_id");
    }
    const auto result = context->m_lobby.join(context->m_player_id, id);
    context->m_refresh_all = result.empty();
    return lobby_result(result);
}

template<auto Action>
Bytes handle_room_action(Payload, LobbyContext* context) {
    const auto error = (context->m_lobby.*Action)(context->m_player_id);
    context->m_refresh_all = error.empty();
    return lobby_result(error);
}

/// 각 클라이언트 요청을 한 번씩 등록한다. 허용 크기 범위에는 양 끝값이 포함된다.
inline constexpr std::array requests{
    Request{Type::ping, 0, 0, handle_ping},
    Request{Type::echo_request, 0, max_payload, handle_echo},
    Request{Type::lobby_login, 1, Lobby::m_max_name, handle_login, Access::sign_in},
    Request{Type::list_rooms, 0, 0, handle_list, Access::signed_in},
    Request{Type::create_room, 1, Lobby::m_max_name, handle_create, Access::signed_in},
    Request{Type::join_room, 1, 10, handle_join, Access::signed_in},
    Request{Type::toggle_ready, 0, 0, handle_room_action<&Lobby::ready>, Access::signed_in},
    Request{Type::start_room, 0, 0, handle_room_action<&Lobby::start>, Access::signed_in},
    Request{Type::leave_room, 0, 0, handle_room_action<&Lobby::leave>, Access::signed_in},
};

/// 등록 정보를 1바이트 ID로 조회할 수 있게 변환하고 등록 누락과 구성 오류를 검사한다.
consteval auto index_requests() {
    std::array<const Request*, directions_by_id.size()> by_id{};
    for (const auto& request : requests) {
        const auto id = static_cast<std::uint8_t>(request.m_type);
        if (by_id[id]) {
            throw "Duplicate request packet ID";
        }
        if (directions_by_id[id] != Direction::request) {
            throw "Only client requests can have request handlers";
        }
        if (!request.m_handle || request.m_min_payload > request.m_max_payload ||
            request.m_max_payload > max_payload) {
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
 * @param context 로비 상태와 발신 세션 정보. PING/ECHO 호출에서는 생략할 수 있다.
 * @return 핸들러가 직렬화한 응답 프레임.
 * @throws std::runtime_error 요청 ID가 미등록이거나 페이로드 길이가 허용 범위를 벗어난 경우.
 */
inline Bytes respond(Type type, std::span<const std::uint8_t> payload, LobbyContext* context = nullptr) {
    const auto* request = detail::requests_by_id[static_cast<std::uint8_t>(type)];
    if (!request || payload.size() < request->m_min_payload ||
        payload.size() > request->m_max_payload) {
        throw std::runtime_error("Invalid request packet");
    }
    if (request->m_access != detail::Access::connection) {
        if (!context) {
            throw std::runtime_error("Lobby context required");
        }
        if (request->m_access == detail::Access::signed_in && !context->m_lobby.signed_in(context->m_player_id)) {
            return detail::lobby_result("sign_in_required");
        }
    }
    return request->m_handle(payload, context);
}

} // namespace protocol
