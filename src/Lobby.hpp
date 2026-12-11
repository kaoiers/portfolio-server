#pragma once

/// @file
/// @brief 닉네임, 방, 참가자, 준비 상태와 방장 권한을 관리한다.

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

/// 호출자가 로비 요청과 연결 종료 처리를 직렬화한다.
class Lobby {
public:
    using PlayerId = std::uint32_t;
    using RoomId = std::uint32_t;
    static constexpr std::size_t m_max_name = 20;
    static constexpr std::size_t m_room_capacity = 8;

    bool signed_in(PlayerId id) const;
    std::string_view login(PlayerId id, std::string_view nickname);
    std::string_view create(PlayerId id, std::string_view name);
    std::string_view join(PlayerId id, RoomId room_id);
    std::string_view ready(PlayerId id);
    std::string_view start(PlayerId id);
    std::string_view leave(PlayerId id);

    /// 연결 종료 시 닉네임을 반환하고 방 상태의 변경 여부를 반환한다.
    bool disconnect(PlayerId id);
    void clear();

    /// ID 순서대로 공개 방 목록을 직렬화한다.
    std::string room_list() const;

    /// 참가자에게만 자신이 속한 방의 닉네임과 준비 상태를 반환한다.
    std::string member_view(PlayerId id) const;

private:
    struct Player {
        std::string m_nickname;
        RoomId m_room{};
        bool m_ready{};
    };

    struct Room {
        std::string m_name;
        std::vector<PlayerId> m_members;
        bool m_started{};
    };

    static bool valid_name(std::string_view name);

    std::unordered_map<PlayerId, Player> m_players;
    std::map<RoomId, Room> m_rooms;
    RoomId m_next_room = 1;
};
