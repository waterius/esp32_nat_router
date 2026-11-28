#pragma once

/* Bench NTP server: answers on UDP 123 with the time a test assigned, for a
 * device under test that has no other clock to trust. Off after boot; while
 * off it holds no socket or buffer. Callable from any task: every call runs on
 * the lwIP thread and returns once it is done. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

/* Listen and answer with `epoch`; if already listening, only set the time.
 * ESP_ERR_NO_MEM — no memory for the listener; ESP_FAIL — UDP 123 is taken. */
esp_err_t ntp_server_start(uint32_t epoch);

/* Move the clock, keep listening; ESP_ERR_INVALID_STATE when not running */
esp_err_t ntp_server_set_time(uint32_t epoch);

/* Close the port: on return a client already gets "port unreachable".
 * Also lifts drop; counters stay. */
esp_err_t ntp_server_stop(void);

/* Keep the port open but answer nothing, like an unreachable internet server.
 * Set while stopped, it applies from the next start. */
esp_err_t ntp_server_set_drop(bool on);

/* One line of JSON: running, dropping, epoch, requests, replies, dropped,
 * ignored, last_epoch, last_client */
esp_err_t ntp_server_stat_json(char *buf, size_t len);

/* Console command `ntp` */
void register_ntp(void);
