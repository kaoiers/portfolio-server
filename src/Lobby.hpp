#pragma once

/// @file
/// @brief 닉네임, 방, 참가자, 준비 상태와 방장 권한을 관리한다.

#include <algorithm>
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

    bool signed_in(PlayerId id) const { return m_players.contains(id); }

    std::string_view login(PlayerId id, std::string_view nickname) {
        if (signed_in(id)) {
            return "already_signed_in";
        }
        if (!valid_name(nickname)) {
            return "invalid_nickname";
        }
        if (std::ranges::any_of(m_players, [nickname](const auto& entry) {
                return entry.second.m_nickname == nickname;
            })) {
            return "nickname_taken";
        }
        m_players.emplace(id, Player{std::string(nickname)});
        return {};
    }

    std::string_view create(PlayerId id, std::string_view name) {
        auto& player = m_players.at(id);
        if (player.m_room) {
            return "already_in_room";
        }
        if (!valid_name(name)) {
            return "invalid_room_name";
        }
        if (m_next_room == 0) {
            return "room_ids_exhausted";
        }
        m_rooms.emplace(m_next_room, Room{std::string(name), {id}});
        player.m_room = m_next_room++;
        return {};
    }

    std::string_view join(PlayerId id, RoomId room_id) {
        auto& player = m_players.at(id);
        if (player.m_room) {
            return "already_in_room";
        }
        const auto entry = m_rooms.find(room_id);
        if (entry == m_rooms.end()) {
            return "room_not_found";
        }
        auto& room = entry->second;
        if (room.m_started) {
            return "room_started";
        }
        if (room.m_members.size() == m_room_capacity) {
            return "room_full";
        }
        room.m_members.push_back(id);
        player.m_room = room_id;
        return {};
    }

    std::string_view ready(PlayerId id) {
        auto& player = m_players.at(id);
        if (!player.m_room) {
            return "not_in_room";
        }
        if (m_rooms.at(player.m_room).m_started) {
            return "room_started";
        }
        player.m_ready = !player.m_ready;
        return {};
    }

    std::string_view start(PlayerId id) {
        const auto room_id = m_players.at(id).m_room;
        if (!room_id) {
            return "not_in_room";
        }
        auto& room = m_rooms.at(room_id);
        if (room.m_members.front() != id) {
            return "host_required";
        }
        if (room.m_started) {
            return "room_started";
        }
        if (room.m_members.size() < 2) {
            return "need_two_players";
        }
        if (!std::ranges::all_of(room.m_members, [this](PlayerId member) {
                return m_players.at(member).m_ready;
            })) {
            return "players_not_ready";
        }
        room.m_started = true;
        return {};
    }

    std::string_view leave(PlayerId id) {
        auto& player = m_players.at(id);
        if (!player.m_room) {
            return "not_in_room";
        }
        const auto entry = m_rooms.find(player.m_room);
        auto& members = entry->second.m_members;
        // 입장 순서를 유지하므로 방장이 퇴장하면 다음 참가자가 방장이 된다.
        std::erase(members, id);
        if (members.empty()) {
            m_rooms.erase(entry);
        }
        player.m_room = 0;
        player.m_ready = false;
        return {};
    }

    /// 연결 종료 시 닉네임을 반환하고 방 상태의 변경 여부를 반환한다.
    bool disconnect(PlayerId id) {
        if (!signed_in(id)) {
            return false;
        }
        const bool changed = leave(id).empty();
        m_players.erase(id);
        return changed;
    }

    void clear() {
        m_players.clear();
        m_rooms.clear();
    }

    /// ID 순서대로 공개 방 목록을 직렬화한다.
    std::string room_list() const {
        std::string text = "ROOMS " + std::to_string(m_rooms.size()) + '\n';
        for (const auto& [id, room] : m_rooms) {
            text += "ROOM " + std::to_string(id) + ' ' + room.m_name + ' ' +
                    std::to_string(room.m_members.size()) + '/' + std::to_string(m_room_capacity) + ' ' +
                    (room.m_started ? "started" : "waiting") + '\n';
        }
        return text;
    }

    /// 참가자에게만 자신이 속한 방의 닉네임과 준비 상태를 반환한다.
    std::string member_view(PlayerId id) const {
        const auto room_id = m_players.at(id).m_room;
        if (!room_id) {
            return "CURRENT none\n";
        }
        const auto& room = m_rooms.at(room_id);
        const auto host = room.m_members.front();
        std::string text = "CURRENT " + std::to_string(room_id) + ' ' + room.m_name + ' ' +
                           (room.m_started ? "started" : "waiting") + " host=" + m_players.at(host).m_nickname + '\n';
        for (const auto member : room.m_members) {
            const auto& player = m_players.at(member);
            text += "PLAYER " + player.m_nickname + (player.m_ready ? " ready\n" : " waiting\n");
        }
        return text;
    }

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

    static bool valid_name(std::string_view name) {
        return !name.empty() && name.size() <= m_max_name &&
               std::ranges::all_of(name, [](char ch) {
                   return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                          (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
               });
    }

    std::unordered_map<PlayerId, Player> m_players;
    std::map<RoomId, Room> m_rooms;
    RoomId m_next_room = 1;
};
