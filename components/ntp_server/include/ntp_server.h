#pragma once

/* Bench NTP server: answers on UDP 123 with the time a test assigned, for a
 * device under test that has no other clock to trust. Off after boot; while
 * off it holds no task, socket or buffer. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

/* Listen and answer with `epoch`; if already listening, only set the time.
 * ESP_FAIL when UDP 123 cannot be bound. */
esp_err_t ntp_server_start(uint32_t epoch);

/* Move the clock, keep listening */
void ntp_server_set_time(uint32_t epoch);

/* Close the port; returns once it is closed, so a client gets "port unreachable" */
void ntp_server_stop(void);

bool ntp_server_running(void);

/* Keep the port open but answer nothing, like an unreachable internet server */
void ntp_server_set_drop(bool on);

/* One line of JSON: running, dropping, epoch, requests, replies, dropped,
 * ignored, last_epoch, last_client */
void ntp_server_stat_json(char *buf, size_t len);

/* Console command `ntp` */
void register_ntp(void);
