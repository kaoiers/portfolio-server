#pragma once

/// @file
/// @brief 패킷 헤더의 와이어 형식과 TCP 스트림의 프레임 경계 복원.

#include <cstddef>
#include <cstdint>
#include <span>
#include <functional>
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
Bytes encode(Type type, std::span<const std::uint8_t> payload = {});

/**
 * @brief 고정 길이 헤더를 읽고 길이, 버전, 예약 필드를 검증한다.
 * @param bytes TCP 스트림에서 확보한 헤더 8바이트.
 * @return 전체 프레임의 길이와 패킷 타입.
 * @throws std::runtime_error 헤더 형식이 잘못된 경우.
 * @details 요청 방향과 요청별 길이 검증은 요청 디스패처에서 수행한다.
 */
Header decode_header(std::span<const std::uint8_t, header_size> bytes);

/// 수신 호출 사이에 불완전한 프레임을 보존하는 연결별 TCP 디코더.
class StreamDecoder {
public:
    using FrameHandler = std::function<void(Type, std::span<const std::uint8_t>)>;

    /**
     * @brief 완성된 프레임마다 패킷 타입과 페이로드를 수신 순서대로 전달한다.
     * @param received 이번 수신에서 확보한 바이트.
     * @param handle 완성된 프레임을 처리할 콜백. 페이로드 뷰는 호출 중에만 유효하다.
     * @details TCP 수신 한 번에 프레임이 나뉘거나 여러 프레임이 합쳐질 수 있다.
     * 마지막 미완성 프레임은 다음 호출에서 이어서 처리한다.
     * @note 헤더 검증이나 콜백에서 예외가 발생하면 호출자가 해당 연결을 종료한다.
     */
    void append(std::span<const std::uint8_t> received, const FrameHandler& handle);

private:
    Bytes m_pending;
};

} // namespace protocol
