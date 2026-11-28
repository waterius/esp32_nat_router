/* Host test for ntp_packet.h: RFC 5905 rules and what a Waterius client
 * requires of a reply (ESP8266/src/core/timekeeping.cpp, parse_ntp_packet):
 * at least 48 bytes, leap indicator not 11, transmit seconds after 1970. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "ntp_packet.h"

/* A typical Waterius request: LI=3, version 4, mode 3 (client) */
static void make_request(uint8_t *req)
{
    memset(req, 0, NTP_PACKET_SIZE);
    req[0] = 0xE3;
    req[2] = 6;
    req[3] = 0xEC;
    req[12] = 49;
    req[13] = 0x4E;
    req[14] = 49;
    req[15] = 52;
}

static uint32_t fraction_at(const uint8_t *packet, uint32_t offset)
{
    return (uint32_t)packet[offset + 4] << 24 | (uint32_t)packet[offset + 5] << 16 |
           (uint32_t)packet[offset + 6] << 8 | (uint32_t)packet[offset + 7];
}

static void test_request_recognized(void)
{
    uint8_t req[NTP_PACKET_SIZE];
    make_request(req);
    assert(ntp_is_client_request(req, NTP_PACKET_SIZE));
}

static void test_short_packet_is_not_a_request(void)
{
    uint8_t req[NTP_PACKET_SIZE];
    make_request(req);
    assert(!ntp_is_client_request(req, NTP_PACKET_SIZE - 1));
    assert(!ntp_is_client_request(NULL, NTP_PACKET_SIZE));
}

static void test_server_packet_is_not_a_request(void)
{
    uint8_t reply[NTP_PACKET_SIZE];
    memset(reply, 0, NTP_PACKET_SIZE);
    reply[0] = (4 << 3) | NTP_MODE_SERVER;
    assert(!ntp_is_client_request(reply, NTP_PACKET_SIZE));
}

static void test_reply_is_acceptable_to_client(void)
{
    uint8_t req[NTP_PACKET_SIZE], out[NTP_PACKET_SIZE];
    make_request(req);
    const uint32_t epoch = 1789000000UL;
    ntp_build_reply(out, req, epoch, 250, epoch, 300);

    assert((out[0] & 0xC0) != 0xC0);
    assert((out[0] & 0x07) == NTP_MODE_SERVER);
    assert(ntp_read_epoch(out, NTP_OFFSET_TRANSMIT) == epoch);
}

static void test_reply_keeps_client_version(void)
{
    uint8_t req[NTP_PACKET_SIZE], out[NTP_PACKET_SIZE];
    for (uint8_t version = 1; version <= 4; version++) {
        make_request(req);
        req[0] = (uint8_t)(0xC0 | (version << 3) | NTP_MODE_CLIENT);
        ntp_build_reply(out, req, 1789000000UL, 0, 1789000000UL, 0);
        assert(((out[0] >> 3) & 0x07) == version);
    }
}

static void test_reply_echoes_client_transmit_stamp(void)
{
    uint8_t req[NTP_PACKET_SIZE], out[NTP_PACKET_SIZE];
    make_request(req);
    for (uint8_t i = 0; i < 8; i++)
        req[NTP_OFFSET_TRANSMIT + i] = (uint8_t)(0xA0 + i);
    ntp_build_reply(out, req, 1789000000UL, 0, 1789000000UL, 0);
    assert(memcmp(req + NTP_OFFSET_TRANSMIT, out + NTP_OFFSET_ORIGINATE, 8) == 0);
}

static void test_receive_is_not_after_transmit(void)
{
    uint8_t req[NTP_PACKET_SIZE], out[NTP_PACKET_SIZE];
    make_request(req);
    ntp_build_reply(out, req, 1789000000UL, 900, 1789000001UL, 100);
    assert(ntp_read_epoch(out, NTP_OFFSET_RECEIVE) <= ntp_read_epoch(out, NTP_OFFSET_TRANSMIT));
}

static void test_fraction_encodes_milliseconds(void)
{
    uint8_t packet[NTP_PACKET_SIZE];
    memset(packet, 0, NTP_PACKET_SIZE);
    ntp_write_timestamp(packet, NTP_OFFSET_TRANSMIT, 1789000000UL, 500);
    const uint32_t fraction = fraction_at(packet, NTP_OFFSET_TRANSMIT);
    assert(fraction >= 0x80000000UL - 1000 && fraction <= 0x80000000UL + 1000);
}

static void test_fraction_does_not_overflow(void)
{
    uint8_t packet[NTP_PACKET_SIZE];
    memset(packet, 0, NTP_PACKET_SIZE);
    ntp_write_timestamp(packet, NTP_OFFSET_TRANSMIT, 1789000000UL, 900);
    assert(fraction_at(packet, NTP_OFFSET_TRANSMIT) > 0);
}

static void test_epoch_before_1970_reads_as_zero(void)
{
    uint8_t packet[NTP_PACKET_SIZE];
    memset(packet, 0, NTP_PACKET_SIZE);
    assert(ntp_read_epoch(packet, NTP_OFFSET_TRANSMIT) == 0);
}

static void test_reply_reference_id(void)
{
    uint8_t req[NTP_PACKET_SIZE], out[NTP_PACKET_SIZE];
    make_request(req);
    ntp_build_reply(out, req, 1789000000UL, 0, 1789000000UL, 0);
    assert(memcmp(out + 12, "WTRS", 4) == 0);
}

int main(void)
{
    test_request_recognized();
    test_short_packet_is_not_a_request();
    test_server_packet_is_not_a_request();
    test_reply_is_acceptable_to_client();
    test_reply_keeps_client_version();
    test_reply_echoes_client_transmit_stamp();
    test_receive_is_not_after_transmit();
    test_fraction_encodes_milliseconds();
    test_fraction_does_not_overflow();
    test_epoch_before_1970_reads_as_zero();
    test_reply_reference_id();
    printf("test_ntp_packet: 11 checks passed\n");
    return 0;
}
