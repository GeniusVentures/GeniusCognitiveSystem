/**
 * @file       gcs_room_session_codec.cpp
 * @brief      RoomSession codec implementation — the one RoomSession-domain
 *             translation unit that includes generated protobuf headers
 *             (D-37, 04.1-05).
 * @copyright  (c) 2026 GNUS.AI
 */

#include "gcs_room_session_codec.hpp"

#include "proto/gcs_chat.pb.h"

namespace gcs
{
    chat::RoomList EncodeRoomList( const std::vector<std::string> &topics )
    {
        chat::RoomList roomList;
        for ( const std::string &topic : topics )
        {
            roomList.add_room_topic( topic );
        }
        return roomList;
    }
} // namespace gcs
