#include "rtp/rtp_header.h"

void writeRtpHeader(uint8_t *headerBytes12, bool isMarker, uint8_t payloadType, uint16_t sequenceNumber,
                    uint32_t rtpTimestamp, uint32_t ssrc) {
    headerBytes12[0] = 0x80; // V=2，P=0，X=0，CC=0
    headerBytes12[1] = static_cast<uint8_t>((isMarker ? 0x80 : 0x00) | (payloadType & 0x7F));
    headerBytes12[2] = static_cast<uint8_t>(sequenceNumber >> 8);
    headerBytes12[3] = static_cast<uint8_t>(sequenceNumber & 0xFF);
    headerBytes12[4] = static_cast<uint8_t>(rtpTimestamp >> 24);
    headerBytes12[5] = static_cast<uint8_t>(rtpTimestamp >> 16);
    headerBytes12[6] = static_cast<uint8_t>(rtpTimestamp >> 8);
    headerBytes12[7] = static_cast<uint8_t>(rtpTimestamp & 0xFF);
    headerBytes12[8] = static_cast<uint8_t>(ssrc >> 24);
    headerBytes12[9] = static_cast<uint8_t>(ssrc >> 16);
    headerBytes12[10] = static_cast<uint8_t>(ssrc >> 8);
    headerBytes12[11] = static_cast<uint8_t>(ssrc & 0xFF);
}
