#include "PacketHandlers.hpp"

#include "LobbyPackets.hpp"

#include <array>
#include <charconv>
#include <stdexcept>

namespace protocol {

namespace {

enum class Direction { unassigned, request, response };

/// 패킷 ID별 방향을 컴파일 시점에 결정하고 요청과 응답 사이의 ID 충돌도 검사한다.
constexpr auto directions_by_id = []() consteval {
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

Bytes handle_ping(Payload, LobbyContext*) {
    return encode(Type::pong);
}

Bytes handle_echo(Payload payload, LobbyContext*) {
    return encode(Type::echo_response, payload);
}

Bytes lobby_result(std::string_view error) {
    if (error.empty()) {
        return lobby_wire::encode_text(Type::lobby_result, "OK");
    }
    return lobby_wire::encode_text(Type::lobby_result, "ERR " + std::string(error));
}

Bytes handle_login(Payload payload, LobbyContext* context) {
    const auto error = context->m_lobby.login(context->m_player_id, lobby_wire::text_view(payload));
    context->m_refresh_self = error.empty();
    return lobby_result(error);
}

Bytes handle_list(Payload, LobbyContext* context) {
    auto& lobby = context->m_lobby;
    return lobby_wire::encode_text(Type::lobby_snapshot,
                                   lobby.room_list() + lobby.member_view(context->m_player_id));
}

Bytes handle_create(Payload payload, LobbyContext* context) {
    const auto error = context->m_lobby.create(context->m_player_id, lobby_wire::text_view(payload));
    context->m_refresh_all = error.empty();
    return lobby_result(error);
}

Bytes handle_join(Payload payload, LobbyContext* context) {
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
constexpr std::array requests{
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

constexpr auto requests_by_id = index_requests();

} // namespace

Bytes respond(Type type, std::span<const std::uint8_t> payload, LobbyContext* context) {
    const auto* request = requests_by_id[static_cast<std::uint8_t>(type)];
    if (!request || payload.size() < request->m_min_payload ||
        payload.size() > request->m_max_payload) {
        throw std::runtime_error("Invalid request packet");
    }
    if (request->m_access != Access::connection) {
        if (!context) {
            throw std::runtime_error("Lobby context required");
        }
        if (request->m_access == Access::signed_in && !context->m_lobby.signed_in(context->m_player_id)) {
            return lobby_result("sign_in_required");
        }
    }
    return request->m_handle(payload, context);
}

} // namespace protocol
