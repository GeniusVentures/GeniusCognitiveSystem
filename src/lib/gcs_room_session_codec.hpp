/**
 * @file       gcs_room_session_codec.hpp
 * @brief      RoomSession codec — the ONE protobuf translation boundary for
 *             the room-session domain (D-37, 04.1-05).
 * @details    The ruling (2026-12-08): protobuf translation lives at the codec
 *             boundary and protobuf types stay out of the RoomSession domain
 *             API. This header is that boundary for the room-session domain —
 *             it consumes domain values (the JoinedTopics() projection) and
 *             produces the pushed wire payload. The proto types are forward
 *             declared here so including this header pulls no generated
 *             protobuf header into domain consumers; only the codec TU and
 *             the adapter (which already speaks proto) include the generated
 *             types. The remaining per-domain codecs land in 4.4 (D-37
 *             remainder) on this pattern.
 * @copyright  (c) 2026 GNUS.AI
 */

#ifndef GCS_ROOM_SESSION_CODEC_HPP
#define GCS_ROOM_SESSION_CODEC_HPP

#include <string>
#include <vector>

namespace gcs
{
    namespace chat
    {
        class RoomList; // generated type — complete only where proto is included
    }

    /**
     * @brief Encode the pushed RoomList payload from the joined-topic
     *        projection (D-26/D-37).
     *
     * Byte-identical to the adapter-side construction it replaced (04.1-05
     * Task 3): topics append in projection order, no other field is set. The
     * D-32 freeze pins the payload bytes; the golden tests pin this function
     * against the proto-canonical construction.
     *
     * @param[in] topics The joined-room topics in push order (JoinedTopics()).
     * @return The RoomList payload carrying exactly those topics.
     */
    chat::RoomList EncodeRoomList( const std::vector<std::string> &topics );
} // namespace gcs

#endif // GCS_ROOM_SESSION_CODEC_HPP
