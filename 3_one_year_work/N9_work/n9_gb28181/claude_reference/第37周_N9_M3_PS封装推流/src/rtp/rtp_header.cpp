#include "rtp/rtp_header.h"

size_t writeRtpHeader(uint8_t *outBuf, uint8_t payloadType, bool isMarker, uint16_t sequenceNumber, uint32_t timestamp,
                      uint32_t ssrc) {
    outBuf[0] = 0x80; // V=2、P=0、X=0、CC=0
    outBuf[1] = static_cast<uint8_t>((isMarker ? 0x80 : 0x00) | (payloadType & 0x7F));
    outBuf[2] = static_cast<uint8_t>(sequenceNumber >> 8);
    outBuf[3] = static_cast<uint8_t>(sequenceNumber);
    outBuf[4] = static_cast<uint8_t>(timestamp >> 24);
    outBuf[5] = static_cast<uint8_t>(timestamp >> 16);
    outBuf[6] = static_cast<uint8_t>(timestamp >> 8);
    outBuf[7] = static_cast<uint8_t>(timestamp);
    outBuf[8] = static_cast<uint8_t>(ssrc >> 24);
    outBuf[9] = static_cast<uint8_t>(ssrc >> 16);
    outBuf[10] = static_cast<uint8_t>(ssrc >> 8);
    outBuf[11] = static_cast<uint8_t>(ssrc);
    return kRtpHeaderBytes;
}
