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
    static constexpr std::size_t max_name = 20;
    static constexpr std::size_t room_capacity = 8;

    bool signed_in(PlayerId id) const { return players_.contains(id); }

    std::string_view login(PlayerId id, std::string_view nickname) {
        if (signed_in(id)) {
            return "already_signed_in";
        }
        if (!valid_name(nickname)) {
            return "invalid_nickname";
        }
        if (std::ranges::any_of(players_, [nickname](const auto& entry) {
                return entry.second.nickname == nickname;
            })) {
            return "nickname_taken";
        }
        players_.emplace(id, Player{std::string(nickname)});
        return {};
    }

    std::string_view create(PlayerId id, std::string_view name) {
        auto& player = players_.at(id);
        if (player.room) {
            return "already_in_room";
        }
        if (!valid_name(name)) {
            return "invalid_room_name";
        }
        if (next_room_ == 0) {
            return "room_ids_exhausted";
        }
        rooms_.emplace(next_room_, Room{std::string(name), {id}});
        player.room = next_room_++;
        return {};
    }

    std::string_view join(PlayerId id, RoomId room_id) {
        auto& player = players_.at(id);
        if (player.room) {
            return "already_in_room";
        }
        const auto entry = rooms_.find(room_id);
        if (entry == rooms_.end()) {
            return "room_not_found";
        }
        auto& room = entry->second;
        if (room.started) {
            return "room_started";
        }
        if (room.members.size() == room_capacity) {
            return "room_full";
        }
        room.members.push_back(id);
        player.room = room_id;
        return {};
    }

    std::string_view ready(PlayerId id) {
        auto& player = players_.at(id);
        if (!player.room) {
            return "not_in_room";
        }
        if (rooms_.at(player.room).started) {
            return "room_started";
        }
        player.ready = !player.ready;
        return {};
    }

    std::string_view start(PlayerId id) {
        const auto room_id = players_.at(id).room;
        if (!room_id) {
            return "not_in_room";
        }
        auto& room = rooms_.at(room_id);
        if (room.members.front() != id) {
            return "host_required";
        }
        if (room.started) {
            return "room_started";
        }
        if (room.members.size() < 2) {
            return "need_two_players";
        }
        if (!std::ranges::all_of(room.members, [this](PlayerId member) {
                return players_.at(member).ready;
            })) {
            return "players_not_ready";
        }
        room.started = true;
        return {};
    }

    std::string_view leave(PlayerId id) {
        auto& player = players_.at(id);
        if (!player.room) {
            return "not_in_room";
        }
        const auto entry = rooms_.find(player.room);
        auto& members = entry->second.members;
        // 입장 순서를 유지하므로 방장이 퇴장하면 다음 참가자가 방장이 된다.
        std::erase(members, id);
        if (members.empty()) {
            rooms_.erase(entry);
        }
        player.room = 0;
        player.ready = false;
        return {};
    }

    /// 연결 종료 시 닉네임을 반환하고 방 상태의 변경 여부를 반환한다.
    bool disconnect(PlayerId id) {
        if (!signed_in(id)) {
            return false;
        }
        const bool changed = leave(id).empty();
        players_.erase(id);
        return changed;
    }

    void clear() {
        players_.clear();
        rooms_.clear();
    }

    /// ID 순서대로 공개 방 목록을 직렬화한다.
    std::string room_list() const {
        std::string text = "ROOMS " + std::to_string(rooms_.size()) + '\n';
        for (const auto& [id, room] : rooms_) {
            text += "ROOM " + std::to_string(id) + ' ' + room.name + ' ' +
                    std::to_string(room.members.size()) + '/' + std::to_string(room_capacity) + ' ' +
                    (room.started ? "started" : "waiting") + '\n';
        }
        return text;
    }

    /// 참가자에게만 자신이 속한 방의 닉네임과 준비 상태를 반환한다.
    std::string member_view(PlayerId id) const {
        const auto room_id = players_.at(id).room;
        if (!room_id) {
            return "CURRENT none\n";
        }
        const auto& room = rooms_.at(room_id);
        const auto host = room.members.front();
        std::string text = "CURRENT " + std::to_string(room_id) + ' ' + room.name + ' ' +
                           (room.started ? "started" : "waiting") + " host=" + players_.at(host).nickname + '\n';
        for (const auto member : room.members) {
            const auto& player = players_.at(member);
            text += "PLAYER " + player.nickname + (player.ready ? " ready\n" : " waiting\n");
        }
        return text;
    }

private:
    struct Player {
        std::string nickname;
        RoomId room{};
        bool ready{};
    };

    struct Room {
        std::string name;
        std::vector<PlayerId> members;
        bool started{};
    };

    static bool valid_name(std::string_view name) {
        return !name.empty() && name.size() <= max_name &&
               std::ranges::all_of(name, [](char ch) {
                   return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                          (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
               });
    }

    std::unordered_map<PlayerId, Player> players_;
    std::map<RoomId, Room> rooms_;
    RoomId next_room_ = 1;
};
