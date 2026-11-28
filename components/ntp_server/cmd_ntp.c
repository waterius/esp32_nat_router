#include <stdio.h>
#include <string.h>

#include "esp_console.h"

#include "ntp_server.h"
#include "ntp_state.h"

#define NTP_HELP "ntp start <epoch> | ntp time <epoch> | ntp stop | ntp drop 1|0 | ntp stat"

static bool epoch_arg(int argc, char **argv, uint32_t *epoch)
{
    if (argc == 3 && ntp_parse_epoch(argv[2], epoch))
        return true;
    printf("ntp: epoch must be 1..%lu\n", (unsigned long)NTP_MAX_EPOCH);
    return false;
}

static int report(esp_err_t err)
{
    switch (err) {
    case ESP_OK:
        printf("ok\n");
        return 0;
    case ESP_ERR_NO_MEM:
        printf("ntp: out of memory\n");
        break;
    case ESP_ERR_INVALID_STATE:
        printf("ntp: not running\n");
        break;
    case ESP_FAIL:
        printf("ntp: udp 123 is taken\n");
        break;
    default:
        printf("ntp: error 0x%x\n", (unsigned)err);
        break;
    }
    return 1;
}

static int cmd_ntp(int argc, char **argv)
{
    const char *sub = argc >= 2 ? argv[1] : "";
    uint32_t epoch;

    if (strcmp(sub, "start") == 0)
        return epoch_arg(argc, argv, &epoch) ? report(ntp_server_start(epoch)) : 1;
    if (strcmp(sub, "time") == 0)
        return epoch_arg(argc, argv, &epoch) ? report(ntp_server_set_time(epoch)) : 1;
    if (strcmp(sub, "stop") == 0 && argc == 2)
        return report(ntp_server_stop());
    if (strcmp(sub, "drop") == 0) {
        if (argc != 3 || (strcmp(argv[2], "1") != 0 && strcmp(argv[2], "0") != 0)) {
            printf("ntp: drop takes 1 or 0\n");
            return 1;
        }
        return report(ntp_server_set_drop(argv[2][0] == '1'));
    }
    if (strcmp(sub, "stat") == 0 && argc == 2) {
        char buf[256];
        const esp_err_t err = ntp_server_stat_json(buf, sizeof buf);
        if (err != ESP_OK)
            return report(err);
        printf("%s\n", buf);
        return 0;
    }
    printf("%s\n", NTP_HELP);
    return 1;
}

void register_ntp(void)
{
    const esp_console_cmd_t cmd = {
        .command = "ntp",
        .help = "Bench NTP server on UDP 123, off after boot: " NTP_HELP,
        .hint = NULL,
        .func = &cmd_ntp,
    };
    ESP_ERROR_CHECK(esp_console_cmd_register(&cmd));
}
