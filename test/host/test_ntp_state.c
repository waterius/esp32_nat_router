/* Host test for ntp_state.c: the bench clock, the counters and the verdict
 * on each packet. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "ntp_state.h"

#define BASE_EPOCH 1767225600UL
#define BASE_US 5000000LL
static uint32_t CLIENT_IP; /* 192.168.1.42 as lwIP stores it: bytes in network order */

static void make_request(uint8_t *req)
{
    memset(req, 0, NTP_PACKET_SIZE);
    req[0] = 0xE3;
}

static void test_time_runs_from_set(void)
{
    ntp_state_t s;
    ntp_state_init(&s);
    ntp_state_set_time(&s, BASE_EPOCH, BASE_US);

    uint32_t epoch, msec;
    ntp_state_now(&s, 7250000, &epoch, &msec);
    assert(epoch == BASE_EPOCH + 2);
    assert(msec == 250);
}

static void test_reply_counts_and_stamps(void)
{
    ntp_state_t s;
    ntp_state_init(&s);
    ntp_state_set_time(&s, BASE_EPOCH, BASE_US);
    uint8_t req[NTP_PACKET_SIZE], out[NTP_PACKET_SIZE];
    make_request(req);

    const int64_t at = BASE_US + 1000000;
    assert(ntp_state_handle(&s, req, sizeof req, CLIENT_IP, at, at, out) == NTP_REPLY);
    assert(s.requests == 1);
    assert(s.replies == 0); /* counted only once the reply has left */
    assert(s.last_epoch == 0);
    ntp_state_sent(&s, out);
    assert(s.replies == 1);
    assert(s.last_epoch == BASE_EPOCH + 1);
    assert(s.last_client == CLIENT_IP);
    assert(ntp_read_epoch(out, NTP_OFFSET_TRANSMIT) == BASE_EPOCH + 1);
}

static void test_drop_counts_without_reply(void)
{
    ntp_state_t s;
    ntp_state_init(&s);
    ntp_state_set_time(&s, BASE_EPOCH, BASE_US);
    s.dropping = true;
    uint8_t req[NTP_PACKET_SIZE], out[NTP_PACKET_SIZE];
    make_request(req);

    assert(ntp_state_handle(&s, req, sizeof req, CLIENT_IP, BASE_US, BASE_US, out) == NTP_DROP);
    assert(s.dropped == 1);
    assert(s.replies == 0);
    assert(s.requests == 1);
}

static void test_server_packet_ignored(void)
{
    ntp_state_t s;
    ntp_state_init(&s);
    ntp_state_set_time(&s, BASE_EPOCH, BASE_US);
    uint8_t pkt[NTP_PACKET_SIZE], out[NTP_PACKET_SIZE];
    memset(pkt, 0, sizeof pkt);
    pkt[0] = (4 << 3) | NTP_MODE_SERVER;

    assert(ntp_state_handle(&s, pkt, sizeof pkt, CLIENT_IP, BASE_US, BASE_US, out) == NTP_IGNORE);
    assert(ntp_state_handle(&s, pkt, 10, CLIENT_IP, BASE_US, BASE_US, out) == NTP_IGNORE);
    assert(s.ignored == 2);
    assert(s.requests == 2);
    assert(s.replies == 0);
}

static void test_start_twice_keeps_counters(void)
{
    ntp_state_t s;
    ntp_state_init(&s);
    ntp_state_set_time(&s, BASE_EPOCH, BASE_US);
    uint8_t req[NTP_PACKET_SIZE], out[NTP_PACKET_SIZE];
    make_request(req);
    ntp_state_handle(&s, req, sizeof req, CLIENT_IP, BASE_US, BASE_US, out);
    ntp_state_sent(&s, out);

    ntp_state_set_time(&s, 1800000000UL, 9000000);
    assert(s.requests == 1);
    assert(s.replies == 1);

    uint32_t epoch, msec;
    ntp_state_now(&s, 9000000, &epoch, &msec);
    assert(epoch == 1800000000UL);
    assert(msec == 0);
}

static void test_stat_before_any_request(void)
{
    ntp_state_t s;
    ntp_state_init(&s);
    char buf[256];

    const int n = ntp_state_stat_json(&s, 3500000, buf, sizeof buf);
    assert(n > 0 && (size_t)n < sizeof buf);
    assert(strcmp(buf, "{\"running\":false,\"dropping\":false,\"epoch\":3,\"requests\":0,"
                       "\"replies\":0,\"dropped\":0,\"ignored\":0,\"last_epoch\":0,"
                       "\"last_client\":\"0.0.0.0\"}") == 0);
}

static void test_stat_names_last_client(void)
{
    ntp_state_t s;
    ntp_state_init(&s);
    ntp_state_set_time(&s, BASE_EPOCH, BASE_US);
    s.running = true;
    uint8_t req[NTP_PACKET_SIZE], out[NTP_PACKET_SIZE];
    make_request(req);
    ntp_state_handle(&s, req, sizeof req, CLIENT_IP, BASE_US, BASE_US, out);

    char buf[256];
    ntp_state_stat_json(&s, BASE_US, buf, sizeof buf);
    assert(strstr(buf, "\"running\":true") != NULL);
    assert(strstr(buf, "\"last_client\":\"192.168.1.42\"") != NULL);
    assert(strstr(buf, "\"epoch\":1767225600,") != NULL);
}

static void test_stop_clears_drop_keeps_counters(void)
{
    ntp_state_t s;
    ntp_state_init(&s);
    ntp_state_set_time(&s, BASE_EPOCH, BASE_US);
    s.running = true;
    s.dropping = true;
    uint8_t req[NTP_PACKET_SIZE], out[NTP_PACKET_SIZE];
    make_request(req);
    ntp_state_handle(&s, req, sizeof req, CLIENT_IP, BASE_US, BASE_US, out);

    ntp_state_stopped(&s);
    assert(!s.running);
    assert(!s.dropping);
    assert(s.requests == 1);
    assert(s.dropped == 1);
}

static void test_parse_epoch(void)
{
    uint32_t e = 7;
    assert(ntp_parse_epoch("1767225600", &e) && e == 1767225600UL);
    /* Last second NTP era 0 can carry: 2036-02-07 06:28:15 UTC */
    assert(ntp_parse_epoch("2085978495", &e) && e == 2085978495UL);
    const char *bad[] = {"", "0", "-5", "abc", "12a", " 12", "2085978496", "4294967295",
                         "4294967296", "99999999999999999999"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        e = 7;
        assert(!ntp_parse_epoch(bad[i], &e));
        assert(e == 7);
    }
    assert(!ntp_parse_epoch(NULL, &e));
}

int main(void)
{
    memcpy(&CLIENT_IP, (const uint8_t[]){192, 168, 1, 42}, sizeof CLIENT_IP);
    test_time_runs_from_set();
    test_reply_counts_and_stamps();
    test_drop_counts_without_reply();
    test_server_packet_ignored();
    test_start_twice_keeps_counters();
    test_stat_before_any_request();
    test_stat_names_last_client();
    test_stop_clears_drop_keeps_counters();
    test_parse_epoch();
    printf("test_ntp_state: 9 checks passed\n");
    return 0;
}
