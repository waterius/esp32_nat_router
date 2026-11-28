#pragma once

/* NTP packets (RFC 5905, client/server mode). No network and no ESP-IDF here:
 * the rules are checked by host tests (test/host). Ported from the Waterius
 * METF bench board. */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define NTP_PACKET_SIZE 48
#define NTP_PORT 123

/* Seconds between 1900 (NTP era) and 1970 (unix) */
#define NTP_UNIX_DELTA 2208988800UL

#define NTP_OFFSET_ORIGINATE 24
#define NTP_OFFSET_RECEIVE 32
#define NTP_OFFSET_TRANSMIT 40

#define NTP_MODE_CLIENT 3
#define NTP_MODE_SERVER 4

/* A client's leap indicator is almost always 3 ("not synchronised"); that is
 * normal and not a reason to refuse. */
static inline bool ntp_is_client_request(const uint8_t *packet, uint32_t size)
{
    if (packet == NULL || size < NTP_PACKET_SIZE)
        return false;
    return (packet[0] & 0x07) == NTP_MODE_CLIENT;
}

static inline void ntp_write_timestamp(uint8_t *packet, uint32_t offset,
                                       uint32_t epoch, uint32_t msec)
{
    const uint32_t secs = epoch + NTP_UNIX_DELTA;
    packet[offset + 0] = (uint8_t)(secs >> 24);
    packet[offset + 1] = (uint8_t)(secs >> 16);
    packet[offset + 2] = (uint8_t)(secs >> 8);
    packet[offset + 3] = (uint8_t)(secs);

    /* Fraction in 2^-32 s; 64-bit, or the shift overflows at 5 ms */
    const uint32_t fraction = (uint32_t)(((uint64_t)msec << 32) / 1000ULL);
    packet[offset + 4] = (uint8_t)(fraction >> 24);
    packet[offset + 5] = (uint8_t)(fraction >> 16);
    packet[offset + 6] = (uint8_t)(fraction >> 8);
    packet[offset + 7] = (uint8_t)(fraction);
}

/* Seconds of a timestamp as unix time; 0 for anything before 1970 */
static inline uint32_t ntp_read_epoch(const uint8_t *packet, uint32_t offset)
{
    const uint32_t secs = (uint32_t)packet[offset + 0] << 24 | (uint32_t)packet[offset + 1] << 16 |
                          (uint32_t)packet[offset + 2] << 8 | (uint32_t)packet[offset + 3];
    return secs > NTP_UNIX_DELTA ? secs - NTP_UNIX_DELTA : 0;
}

/* Reply to a client request. `out` is NTP_PACKET_SIZE bytes. All four
 * timestamps are filled although Waterius reads only transmit. */
static inline void ntp_build_reply(uint8_t *out, const uint8_t *request,
                                   uint32_t recv_epoch, uint32_t recv_msec,
                                   uint32_t tx_epoch, uint32_t tx_msec)
{
    memset(out, 0, NTP_PACKET_SIZE);

    const uint8_t version = (request[0] >> 3) & 0x07;
    out[0] = (uint8_t)((version << 3) | NTP_MODE_SERVER);  /* leap 0: clock is fine */
    out[1] = 1;              /* stratum 1, primary source */
    out[2] = request[2];     /* poll interval as the client asked */
    out[3] = 0xEC;           /* precision 2^-20 s */
    memcpy(out + 12, "WTRS", 4);

    /* No clock but the one the bench set, so the reference time is "now" */
    ntp_write_timestamp(out, 16, recv_epoch, recv_msec);
    memcpy(out + NTP_OFFSET_ORIGINATE, request + NTP_OFFSET_TRANSMIT, 8);
    ntp_write_timestamp(out, NTP_OFFSET_RECEIVE, recv_epoch, recv_msec);
    ntp_write_timestamp(out, NTP_OFFSET_TRANSMIT, tx_epoch, tx_msec);
}
