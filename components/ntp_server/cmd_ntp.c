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
    printf("ntp: epoch must be 1..4294967295\n");
    return false;
}

static int cmd_ntp(int argc, char **argv)
{
    const char *sub = argc >= 2 ? argv[1] : "";
    uint32_t epoch;

    if (strcmp(sub, "start") == 0) {
        if (!epoch_arg(argc, argv, &epoch))
            return 1;
        if (ntp_server_start(epoch) != ESP_OK) {
            printf("ntp: unable to listen on udp 123\n");
            return 1;
        }
    } else if (strcmp(sub, "time") == 0) {
        if (!epoch_arg(argc, argv, &epoch))
            return 1;
        if (!ntp_server_running()) {
            printf("ntp: not running\n");
            return 1;
        }
        ntp_server_set_time(epoch);
    } else if (strcmp(sub, "stop") == 0 && argc == 2) {
        ntp_server_stop();
    } else if (strcmp(sub, "drop") == 0) {
        if (argc != 3 || (strcmp(argv[2], "1") != 0 && strcmp(argv[2], "0") != 0)) {
            printf("ntp: drop takes 1 or 0\n");
            return 1;
        }
        ntp_server_set_drop(argv[2][0] == '1');
    } else if (strcmp(sub, "stat") == 0 && argc == 2) {
        char buf[256];
        ntp_server_stat_json(buf, sizeof buf);
        printf("%s\n", buf);
        return 0;
    } else {
        printf("%s\n", NTP_HELP);
        return 1;
    }

    printf("ok\n");
    return 0;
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
