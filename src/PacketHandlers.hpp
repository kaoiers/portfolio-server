#pragma once

/// @file
/// @brief 클라이언트 요청의 등록, 길이 검증, 핸들러 호출.

#include "Lobby.hpp"
#include "Protocol.hpp"

namespace protocol {

/// 로비 요청의 발신 세션과 응답 뒤에 갱신할 상태 범위.
struct LobbyContext {
    Lobby& m_lobby;
    Lobby::PlayerId m_player_id;
    bool m_refresh_self{};
    bool m_refresh_all{};
};

/**
 * @brief 등록된 요청 핸들러를 호출해 송신할 응답 프레임을 생성한다.
 * @param type 수신 프레임의 패킷 ID.
 * @param payload 프레임의 헤더를 제외한 바이트.
 * @param context 로비 상태와 발신 세션 정보. PING/ECHO 호출에서는 생략할 수 있다.
 * @return 핸들러가 직렬화한 응답 프레임.
 * @throws std::runtime_error 요청 ID가 미등록이거나 페이로드 길이가 허용 범위를 벗어난 경우.
 */
Bytes respond(Type type, std::span<const std::uint8_t> payload, LobbyContext* context = nullptr);

} // namespace protocol
