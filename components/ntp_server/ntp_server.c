#include "ntp_server.h"

#include <stdio.h>
#include <string.h>

#include "esp_netif.h"
#include "esp_timer.h"
#include "lwip/pbuf.h"
#include "lwip/udp.h"

#include "ntp_state.h"

/* Everything below runs on the lwIP thread: packets arrive there and console
 * commands are handed over with esp_netif_tcpip_exec(). One thread owns the
 * state, so there is nothing to lock, and when a command returns its effect on
 * the port is already done. Core locking is off in this build, so the raw API
 * must not be called from any other task. */

static ntp_state_t s_state;
static struct udp_pcb *s_pcb;

static void on_packet(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    (void)arg;
    const int64_t recv_us = esp_timer_get_time();
    uint8_t pkt[NTP_PACKET_SIZE];
    uint8_t out[NTP_PACKET_SIZE];
    const u16_t len = p->tot_len;
    pbuf_copy_partial(p, pkt, sizeof pkt, 0);
    pbuf_free(p);

    if (ntp_state_handle(&s_state, pkt, len, ip4_addr_get_u32(ip_2_ip4(addr)), recv_us, esp_timer_get_time(), out) != NTP_REPLY)
        return;

    struct pbuf *reply = pbuf_alloc(PBUF_TRANSPORT, NTP_PACKET_SIZE, PBUF_RAM);
    if (reply == NULL)
        return;
    memcpy(reply->payload, out, NTP_PACKET_SIZE);
    if (udp_sendto(pcb, reply, addr, port) == ERR_OK)
        ntp_state_sent(&s_state, out);
    pbuf_free(reply);
}

typedef enum { OP_START, OP_TIME, OP_STOP, OP_DROP, OP_STAT } ntp_op_t;

typedef struct {
    ntp_op_t op;
    uint32_t epoch;
    bool drop;
    char *buf;
    size_t len;
} ntp_cmd_t;

static esp_err_t run_on_lwip(void *ctx)
{
    ntp_cmd_t *cmd = ctx;

    switch (cmd->op) {
    case OP_START:
        if (s_pcb == NULL) {
            /* IPv4 only: the bench is IPv4, and last_client has no room for v6 */
            struct udp_pcb *pcb = udp_new_ip_type(IPADDR_TYPE_V4);
            if (pcb == NULL)
                return ESP_ERR_NO_MEM;
            if (udp_bind(pcb, IP4_ADDR_ANY, NTP_PORT) != ERR_OK) {
                udp_remove(pcb);
                return ESP_FAIL;
            }
            udp_recv(pcb, on_packet, NULL);
            s_pcb = pcb;
            s_state.running = true;
        }
        ntp_state_set_time(&s_state, cmd->epoch, esp_timer_get_time());
        return ESP_OK;
    case OP_TIME:
        if (s_pcb == NULL)
            return ESP_ERR_INVALID_STATE;
        ntp_state_set_time(&s_state, cmd->epoch, esp_timer_get_time());
        return ESP_OK;
    case OP_STOP:
        if (s_pcb != NULL) {
            udp_remove(s_pcb);
            s_pcb = NULL;
            ntp_state_stopped(&s_state);
        }
        return ESP_OK;
    case OP_DROP:
        s_state.dropping = cmd->drop;
        return ESP_OK;
    case OP_STAT:
        ntp_state_stat_json(&s_state, esp_timer_get_time(), cmd->buf, cmd->len);
        return ESP_OK;
    }
    return ESP_ERR_INVALID_ARG;
}

static esp_err_t run(ntp_cmd_t cmd)
{
    return esp_netif_tcpip_exec(run_on_lwip, &cmd);
}

esp_err_t ntp_server_start(uint32_t epoch)
{
    return run((ntp_cmd_t){.op = OP_START, .epoch = epoch});
}

esp_err_t ntp_server_set_time(uint32_t epoch)
{
    return run((ntp_cmd_t){.op = OP_TIME, .epoch = epoch});
}

esp_err_t ntp_server_stop(void)
{
    return run((ntp_cmd_t){.op = OP_STOP});
}

esp_err_t ntp_server_set_drop(bool on)
{
    return run((ntp_cmd_t){.op = OP_DROP, .drop = on});
}

esp_err_t ntp_server_stat_json(char *buf, size_t len)
{
    return run((ntp_cmd_t){.op = OP_STAT, .buf = buf, .len = len});
}
