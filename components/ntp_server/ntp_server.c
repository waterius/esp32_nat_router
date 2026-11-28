#include "ntp_server.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

#include "ntp_state.h"

static const char *TAG = "ntp_server";

#define NTP_TASK_STACK 3072
#define NTP_TASK_PRIO 5
#define NTP_RECV_TIMEOUT_MS 100

static ntp_state_t s_state;
static SemaphoreHandle_t s_lock;
static SemaphoreHandle_t s_stopped;
static volatile bool s_stop_requested;

static void lock(void) { xSemaphoreTake(s_lock, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(s_lock); }

static bool ensure_sync_objects(void)
{
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
        s_stopped = xSemaphoreCreateBinary();
        if (s_lock == NULL || s_stopped == NULL)
            return false;
        ntp_state_init(&s_state);
    }
    return true;
}

/* The task owns its socket: a global would let a late close() from a stopping
 * task hit the socket of the next start. */
static void ntp_task(void *arg)
{
    const int sock = (int)(intptr_t)arg;
    uint8_t pkt[NTP_PACKET_SIZE * 2];
    uint8_t out[NTP_PACKET_SIZE];

    while (!s_stop_requested) {
        struct sockaddr_in from;
        socklen_t from_len = sizeof from;
        const int n = recvfrom(sock, pkt, sizeof pkt, 0, (struct sockaddr *)&from, &from_len);
        if (n < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK)
                vTaskDelay(pdMS_TO_TICKS(NTP_RECV_TIMEOUT_MS)); /* never spin at this priority */
            continue;
        }
        const int64_t recv_us = esp_timer_get_time();

        lock();
        const ntp_verdict_t verdict = ntp_state_handle(&s_state, pkt, (size_t)n, from.sin_addr.s_addr,
                                                       recv_us, esp_timer_get_time(), out);
        unlock();

        if (verdict == NTP_REPLY)
            sendto(sock, out, sizeof out, 0, (struct sockaddr *)&from, from_len);
    }

    close(sock);
    xSemaphoreGive(s_stopped);
    vTaskDelete(NULL);
}

esp_err_t ntp_server_start(uint32_t epoch)
{
    if (!ensure_sync_objects())
        return ESP_ERR_NO_MEM;

    lock();
    ntp_state_set_time(&s_state, epoch, esp_timer_get_time());
    const bool running = s_state.running;
    unlock();
    if (running)
        return ESP_OK;

    const int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0)
        return ESP_FAIL;

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(NTP_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    const struct timeval timeout = {.tv_sec = 0, .tv_usec = NTP_RECV_TIMEOUT_MS * 1000};
    if (bind(sock, (struct sockaddr *)&addr, sizeof addr) != 0 ||
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) != 0) {
        ESP_LOGW(TAG, "unable to listen on udp %d: errno %d", NTP_PORT, errno);
        close(sock);
        return ESP_FAIL;
    }

    s_stop_requested = false;
    xSemaphoreTake(s_stopped, 0);
    if (xTaskCreate(ntp_task, "ntp_srv", NTP_TASK_STACK, (void *)(intptr_t)sock, NTP_TASK_PRIO, NULL) != pdPASS) {
        close(sock);
        return ESP_ERR_NO_MEM;
    }

    lock();
    s_state.running = true;
    unlock();
    ESP_LOGI(TAG, "listening on udp %d, epoch %lu", NTP_PORT, (unsigned long)epoch);
    return ESP_OK;
}

void ntp_server_set_time(uint32_t epoch)
{
    if (!ensure_sync_objects())
        return;
    lock();
    ntp_state_set_time(&s_state, epoch, esp_timer_get_time());
    unlock();
}

void ntp_server_stop(void)
{
    if (!ntp_server_running())
        return;

    /* Bounded by one receive timeout plus one sendto; returning earlier would
     * report a closed port that still answers. */
    s_stop_requested = true;
    xSemaphoreTake(s_stopped, portMAX_DELAY);

    lock();
    s_state.running = false;
    unlock();
    ESP_LOGI(TAG, "stopped");
}

bool ntp_server_running(void)
{
    if (s_lock == NULL)
        return false;
    lock();
    const bool running = s_state.running;
    unlock();
    return running;
}

void ntp_server_set_drop(bool on)
{
    if (!ensure_sync_objects())
        return;
    lock();
    s_state.dropping = on;
    unlock();
}

void ntp_server_stat_json(char *buf, size_t len)
{
    if (!ensure_sync_objects()) {
        snprintf(buf, len, "{}");
        return;
    }
    lock();
    ntp_state_stat_json(&s_state, esp_timer_get_time(), buf, len);
    unlock();
}
