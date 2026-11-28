#pragma once

/* State of the bench NTP server: the clock the test set, the counters and
 * the verdict on each packet. Pure C, no ESP-IDF, no allocation; ntp_server.c
 * touches it only from the lwIP thread. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ntp_packet.h"

/* Last second NTP era 0 can carry (2036-02-07); later ones wrap to 1900 */
#define NTP_MAX_EPOCH (UINT32_MAX - NTP_UNIX_DELTA)

typedef struct {
    bool running, dropping;
    uint32_t base_epoch;
    int64_t base_us;
    uint32_t requests, replies, dropped, ignored, last_epoch;
    uint32_t last_client; /* IPv4 as lwIP keeps it (network byte order); 0 = none yet */
} ntp_state_t;

typedef enum { NTP_IGNORE, NTP_DROP, NTP_REPLY } ntp_verdict_t;

void ntp_state_init(ntp_state_t *s);

/* From now on the clock reads `epoch` at `now_us` and runs on from there */
void ntp_state_set_time(ntp_state_t *s, uint32_t epoch, int64_t now_us);

/* Before any set_time the clock counts from now_us = 0 (boot) */
void ntp_state_now(const ntp_state_t *s, int64_t now_us, uint32_t *epoch, uint32_t *msec);

/* Count the packet and decide; on NTP_REPLY `out` holds the reply to send */
ntp_verdict_t ntp_state_handle(ntp_state_t *s, const uint8_t *pkt, size_t len, uint32_t client_ip,
                               int64_t recv_us, int64_t tx_us, uint8_t out[NTP_PACKET_SIZE]);

/* The listener is gone: off, and no silence carried into the next start.
 * Counters stay. */
void ntp_state_stopped(ntp_state_t *s);

/* The reply `out` has left: count it */
void ntp_state_sent(ntp_state_t *s, const uint8_t out[NTP_PACKET_SIZE]);

/* One line of JSON, same fields as METF GET /ntp/stat; returns snprintf's result */
int ntp_state_stat_json(const ntp_state_t *s, int64_t now_us, char *buf, size_t len);

/* Decimal digits only, 1..NTP_MAX_EPOCH; `epoch` untouched on failure */
bool ntp_parse_epoch(const char *text, uint32_t *epoch);
