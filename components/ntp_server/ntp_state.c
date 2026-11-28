#include "ntp_state.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

void ntp_state_init(ntp_state_t *s)
{
    memset(s, 0, sizeof *s);
}

void ntp_state_set_time(ntp_state_t *s, uint32_t epoch, int64_t now_us)
{
    s->base_epoch = epoch;
    s->base_us = now_us;
}

void ntp_state_now(const ntp_state_t *s, int64_t now_us, uint32_t *epoch, uint32_t *msec)
{
    int64_t elapsed = now_us - s->base_us;
    if (elapsed < 0)
        elapsed = 0;
    *epoch = s->base_epoch + (uint32_t)(elapsed / 1000000);
    *msec = (uint32_t)((elapsed % 1000000) / 1000);
}

ntp_verdict_t ntp_state_handle(ntp_state_t *s, const uint8_t *pkt, size_t len, uint32_t client_ip,
                               int64_t recv_us, int64_t tx_us, uint8_t out[NTP_PACKET_SIZE])
{
    s->requests++;
    s->last_client = client_ip;

    if (!ntp_is_client_request(pkt, (uint32_t)len)) {
        s->ignored++;
        return NTP_IGNORE;
    }
    if (s->dropping) {
        s->dropped++;
        return NTP_DROP;
    }

    uint32_t recv_epoch, recv_msec, tx_epoch, tx_msec;
    ntp_state_now(s, recv_us, &recv_epoch, &recv_msec);
    ntp_state_now(s, tx_us, &tx_epoch, &tx_msec);
    ntp_build_reply(out, pkt, recv_epoch, recv_msec, tx_epoch, tx_msec);
    return NTP_REPLY;
}

void ntp_state_stopped(ntp_state_t *s)
{
    s->running = false;
    s->dropping = false;
}

void ntp_state_sent(ntp_state_t *s, const uint8_t out[NTP_PACKET_SIZE])
{
    s->replies++;
    s->last_epoch = ntp_read_epoch(out, NTP_OFFSET_TRANSMIT);
}

int ntp_state_stat_json(const ntp_state_t *s, int64_t now_us, char *buf, size_t len)
{
    uint32_t epoch, msec;
    ntp_state_now(s, now_us, &epoch, &msec);
    const uint32_t ip = s->last_client;
    return snprintf(buf, len,
                    "{\"running\":%s,\"dropping\":%s,\"epoch\":%" PRIu32 ",\"requests\":%" PRIu32
                    ",\"replies\":%" PRIu32 ",\"dropped\":%" PRIu32 ",\"ignored\":%" PRIu32
                    ",\"last_epoch\":%" PRIu32 ",\"last_client\":\"%u.%u.%u.%u\"}",
                    s->running ? "true" : "false", s->dropping ? "true" : "false", epoch,
                    s->requests, s->replies, s->dropped, s->ignored, s->last_epoch,
                    (unsigned)(ip & 0xFF), (unsigned)((ip >> 8) & 0xFF),
                    (unsigned)((ip >> 16) & 0xFF), (unsigned)(ip >> 24));
}

bool ntp_parse_epoch(const char *text, uint32_t *epoch)
{
    if (text == NULL || text[0] == '\0')
        return false;

    uint64_t value = 0;
    for (const char *p = text; *p; p++) {
        if (*p < '0' || *p > '9')
            return false;
        value = value * 10 + (uint64_t)(*p - '0');
        if (value > NTP_MAX_EPOCH)
            return false;
    }
    if (value == 0)
        return false;
    *epoch = (uint32_t)value;
    return true;
}
