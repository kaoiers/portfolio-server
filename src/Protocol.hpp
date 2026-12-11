#pragma once

/// @file
/// @brief 패킷 헤더의 와이어 형식과 TCP 스트림의 프레임 경계 복원.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

/// TCP 연결에서 사용하는 패킷 형식과 요청 처리 규칙.
namespace protocol {

using Bytes = std::vector<std::uint8_t>;
inline constexpr std::size_t header_size = 8;
inline constexpr std::size_t max_payload = 60 * 1024;
inline constexpr std::uint8_t version = 1;

/// 와이어 헤더의 1바이트 패킷 ID. 값과 방향은 PacketTypes.inc에서 관리한다.
enum class Type : std::uint8_t {
#define PACKET_TYPE(name, id, direction) name = id,
#include "PacketTypes.inc"
#undef PACKET_TYPE
};

namespace detail {

enum class Direction { unassigned, request, response };

/// 패킷 ID별 방향을 컴파일 시점에 결정하고 요청과 응답 사이의 ID 충돌도 검사한다.
inline constexpr auto directions_by_id = []() consteval {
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

} // namespace detail

/// 검증된 헤더에서 프레임 처리에 필요한 필드.
struct Header {
    std::size_t m_size; ///< 헤더를 포함한 전체 프레임 크기.
    Type m_type;       ///< 헤더의 패킷 ID.
};

/**
 * @brief 8바이트 헤더와 페이로드를 연속된 바이트 배열로 직렬화한다.
 * @param type 헤더에 기록할 패킷 타입.
 * @param payload 헤더 뒤에 복사할 데이터.
 * @return 빅엔디언 길이 필드가 포함된 송신용 프레임.
 * @throws std::length_error 페이로드가 프로토콜의 최대 크기를 넘은 경우.
 */
inline Bytes encode(Type type, std::span<const std::uint8_t> payload = {}) {
    if (payload.size() > max_payload) {
        throw std::length_error("Packet payload exceeds limit");
    }

    const auto size = header_size + payload.size();
    Bytes frame{
        static_cast<std::uint8_t>(size >> 24),
        static_cast<std::uint8_t>(size >> 16),
        static_cast<std::uint8_t>(size >> 8),
        static_cast<std::uint8_t>(size),
        version, static_cast<std::uint8_t>(type), 0, 0,
    };
    frame.insert(frame.end(), payload.begin(), payload.end());
    return frame;
}

/**
 * @brief 고정 길이 헤더를 읽고 길이, 버전, 예약 필드를 검증한다.
 * @param bytes TCP 스트림에서 확보한 헤더 8바이트.
 * @return 전체 프레임의 길이와 패킷 타입.
 * @throws std::runtime_error 헤더 형식이 잘못된 경우.
 * @details 요청 방향과 요청별 길이 검증은 요청 디스패처에서 수행한다.
 */
inline Header decode_header(std::span<const std::uint8_t, header_size> bytes) {
    const auto size = (std::uint32_t{bytes[0]} << 24) |
                      (std::uint32_t{bytes[1]} << 16) |
                      (std::uint32_t{bytes[2]} << 8) | bytes[3];
    if (size < header_size || size > header_size + max_payload ||
        bytes[4] != version || bytes[6] != 0 || bytes[7] != 0) {
        throw std::runtime_error("Invalid packet header");
    }
    return {size, static_cast<Type>(bytes[5])};
}

/// 수신 호출 사이에 불완전한 프레임을 보존하는 연결별 TCP 디코더.
class StreamDecoder {
public:
    /**
     * @brief 완성된 프레임마다 패킷 타입과 페이로드를 수신 순서대로 전달한다.
     * @tparam Handler 패킷 타입과 읽기 전용 페이로드 뷰를 받는 콜백 타입.
     * @param received 이번 수신에서 확보한 바이트.
     * @param handle 완성된 프레임을 처리할 콜백. 페이로드 뷰는 호출 중에만 유효하다.
     * @details TCP 수신 한 번에 프레임이 나뉘거나 여러 프레임이 합쳐질 수 있다.
     * 마지막 미완성 프레임은 다음 호출에서 이어서 처리한다.
     * @note 헤더 검증이나 콜백에서 예외가 발생하면 호출자가 해당 연결을 종료한다.
     */
    template<class Handler>
    void append(std::span<const std::uint8_t> received, Handler&& handle) {
        m_pending.insert(m_pending.end(), received.begin(), received.end());
        std::span<const std::uint8_t> remaining{m_pending};
        while (remaining.size() >= header_size) {
            const auto header = decode_header(remaining.first<header_size>());
            if (remaining.size() < header.m_size) {
                break;
            }
            handle(header.m_type, remaining.subspan(header_size, header.m_size - header_size));
            remaining = remaining.subspan(header.m_size);
        }
        const auto consumed = m_pending.size() - remaining.size();
        m_pending.erase(m_pending.begin(), m_pending.begin() + consumed);
    }

private:
    Bytes m_pending;
};

} // namespace protocol
