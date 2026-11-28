# Сервер NTP в роутере стенда — план реализации

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** команда консоли `ntp` в прошивке esp32_nat_router: роутер отвечает на NTP временем, которое назначил тест.

**Architecture:** новый компонент `components/ntp_server`. Чистый C без ESP-IDF — разбор и сборка
пакета (`ntp_packet.h`, перенос из METF) и состояние сервера (`ntp_state.c`: часы, счётчики,
решение «ответить / промолчать / не наш пакет», JSON для `stat`) — проверяется хостовым тестом
`cc`. Тонкий слой ESP-IDF (`ntp_server.c`) — raw UDP API lwIP: обработчик пакетов и команды
консоли выполняются в потоке lwIP (`esp_netif_tcpip_exec`), своей задачи и блокировок нет. Команда
`ntp` (`cmd_ntp.c`) регистрируется рядом с `register_router()`.

> **Поправка после ревью PR #1.** Первая версия Task 3 — задача FreeRTOS с BSD-сокетом, мьютексом и
> семафорами — дала гонки `start`/`stop` между последовательной консолью и SSH и зависание второго
> `stop`. Task 3 переделан на raw API в потоке lwIP: состояние трогает один поток, `stop` закрывает
> порт синхронно, гонкам негде взяться. Описание Task 3 ниже — уже новое.

**Tech Stack:** ESP-IDF v5.5.4 (так собран upstream 2.5.0), C, lwIP raw UDP API, esp_console; хостовые тесты — `cc` + `assert`.

**Spec:** `docs/superpowers/specs/2026-11-28-ntp-server-design.md`

## Global Constraints

- База — ветка `task_stand_one_clip` от master форка 2.5.0 (`b394aaf`).
- Команды: `ntp start <epoch>`, `ntp time <epoch>`, `ntp stop`, `ntp drop 1|0`, `ntp stat`.
- `ntp stat` — одна строка JSON с полями `running`, `dropping`, `epoch`, `requests`, `replies`, `dropped`, `ignored`, `last_epoch`, `last_client`.
- После загрузки сервер выключен; выключенный не держит ни сокета, ни буферов.
- Ответ — только на запрос клиента (mode 3, ≥ 48 байт); leap 0, stratum 1, версия клиента, его transmit stamp — в originate; порт источника 123.
- Счётчики `stop`/`start` не сбрасывают.
- `epoch` — unix-секунды, не ноль; после назначения время идёт от `esp_timer_get_time()`.
- Версия — `2.5.0-waterius.1` в `CMakeLists.txt` (`PROJECT_VER`) и `manifest_wt32_eth01.json`.
- Образ `wt32_eth01` влезает в `ota_0` (1536 КиБ).
- Сообщения коммитов — по-русски, с трейлером `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

- `ntp stop` и сразу запрос → клиент получает «port unreachable», а не ответ: `stop` закрывает порт в потоке lwIP и возвращается уже после этого (Task 3, шаг проверки на плате).
- `ntp start` при работающем сервере → только переставляет время: второго слушателя нет, счётчики целы (Task 2 `test_start_twice_keeps_counters`, Task 3).
- Мусор вместо epoch (`abc`, `0`, `-5`, `2085978496`, `4294967296`, пусто) → ошибка, сервер не меняется (Task 4).
- Короткий пакет и пакет сервера (mode 4) → `ignored`, без ответа (Task 1, Task 2).
- `stat` до первого запроса → `last_client` = `"0.0.0.0"`, `last_epoch` = 0, `epoch` идёт от загрузки (Task 2 `test_stat_before_any_request`).

---

### Task 1: Пакет NTP на чистом C

**Files:**
- Create: `components/ntp_server/ntp_packet.h` — перенос `src/ntp_packet.h` из репозитория METF
- Create: `test/host/test_ntp_packet.c` — перенос `test/test_ntp_packet/test_ntp_packet.cpp` из репозитория METF
- Create: `test/host/run.sh`

**Interfaces:**
- Produces: `NTP_PACKET_SIZE` (48), `NTP_PORT` (123), `NTP_OFFSET_ORIGINATE/RECEIVE/TRANSMIT`,
  `static inline bool ntp_is_client_request(const uint8_t *packet, uint32_t size)`,
  `static inline void ntp_write_timestamp(uint8_t *packet, uint32_t offset, uint32_t epoch, uint32_t msec)`,
  `static inline uint32_t ntp_read_epoch(const uint8_t *packet, uint32_t offset)`,
  `static inline void ntp_build_reply(uint8_t *out, const uint8_t *request, uint32_t recv_epoch, uint32_t recv_msec, uint32_t tx_epoch, uint32_t tx_msec)`.

- [ ] **Step 1: Перенести тесты.** Те же десять проверок, что в METF, на `assert`:
  `test_request_recognized`, `test_short_packet_is_not_a_request`,
  `test_server_packet_is_not_a_request`, `test_reply_is_acceptable_to_client`,
  `test_reply_keeps_client_version`, `test_reply_echoes_client_transmit_stamp`,
  `test_receive_is_not_after_transmit`, `test_fraction_encodes_milliseconds`,
  `test_fraction_does_not_overflow`, `test_epoch_before_1970_reads_as_zero` — значения из файла METF
  без изменений. Плюс `test_reply_reference_id`: `memcmp(out + 12, "WTRS", 4) == 0`.
- [ ] **Step 2: `test/host/run.sh`** — собирает каждый `test/host/test_*.c` командой
  `cc -std=c11 -Wall -Wextra -Werror -I components/ntp_server <файл> [components/ntp_server/ntp_state.c если есть]`
  и запускает; печатает `host tests: N passed`, выход не 0 при любом падении или при N = 0.
- [ ] **Step 3: Запустить** `test/host/run.sh` — FAIL: нет `ntp_packet.h`.
- [ ] **Step 4: Перенести `ntp_packet.h` в C:** `inline` → `static inline`, `#include <stdbool.h>`,
  идентификатор источника `"WTRS"` вместо `"METF"`, комментарии — без отсылок к Arduino/HTTP.
- [ ] **Step 5: Запустить** `test/host/run.sh` — `host tests: 1 passed`.
- [ ] **Step 6: Коммит** `ntp_server: пакет NTP и хостовые тесты`.

### Task 2: Состояние сервера

**Files:**
- Create: `components/ntp_server/ntp_state.h`, `components/ntp_server/ntp_state.c`
- Test: `test/host/test_ntp_state.c`

**Interfaces:**
- Consumes: Task 1.
- Produces:
  ```c
  typedef struct {
      bool running, dropping;
      uint32_t base_epoch; int64_t base_us;
      uint32_t requests, replies, dropped, ignored, last_epoch;
      uint32_t last_client;            /* IPv4, порядок байт сети; 0 — запросов не было */
  } ntp_state_t;
  typedef enum { NTP_IGNORE, NTP_DROP, NTP_REPLY } ntp_verdict_t;
  void ntp_state_init(ntp_state_t *s);
  void ntp_state_set_time(ntp_state_t *s, uint32_t epoch, int64_t now_us);
  void ntp_state_now(const ntp_state_t *s, int64_t now_us, uint32_t *epoch, uint32_t *msec);
  ntp_verdict_t ntp_state_handle(ntp_state_t *s, const uint8_t *pkt, size_t len, uint32_t client_ip,
                                 int64_t recv_us, int64_t tx_us, uint8_t out[NTP_PACKET_SIZE]);
  void ntp_state_stopped(ntp_state_t *s);                       /* off, drop снят, счётчики целы */
  void ntp_state_sent(ntp_state_t *s, const uint8_t out[NTP_PACKET_SIZE]); /* ответ ушёл */
  int ntp_state_stat_json(const ntp_state_t *s, int64_t now_us, char *buf, size_t len);
  bool ntp_parse_epoch(const char *text, uint32_t *epoch);       /* 1..NTP_MAX_EPOCH */
  ```
  Правила `handle`: каждый пакет — `requests++`, `last_client = client_ip`; не запрос клиента →
  `ignored++`, `NTP_IGNORE`; `dropping` → `dropped++`, `NTP_DROP`; иначе `out` собран, `NTP_REPLY`.
  `replies++` и `last_epoch` (секунды метки отправки) — в `ntp_state_sent`, только когда ответ ушёл.
  `ntp_state_now` до первого `set_time` — секунды от `now_us = 0`. `ntp_parse_epoch` — только
  десятичные цифры, 1…`NTP_MAX_EPOCH` = 2085978495 (07.02.2036: дальше метка NTP эры 0 переполняется).

- [ ] **Step 1: Тесты** в `test/host/test_ntp_state.c`:
  - `test_time_runs_from_set`: `set_time(s, 1767225600, 5000000)`; `now(s, 7250000)` → epoch `1767225602`, msec `250`.
  - `test_reply_counts_and_stamps`: запрос клиента на `recv_us = tx_us = base_us + 1000000` → `NTP_REPLY`, `requests == 1`, `replies == 1`, `last_epoch == 1767225601`, `ntp_read_epoch(out, NTP_OFFSET_TRANSMIT) == 1767225601`.
  - `test_drop_counts_without_reply`: `dropping = true` → `NTP_DROP`, `dropped == 1`, `replies == 0`.
  - `test_server_packet_ignored`: mode 4 → `NTP_IGNORE`, `ignored == 1`, `requests == 1`.
  - `test_start_twice_keeps_counters`: после одного ответа `set_time` второй раз → `requests == 1`, `replies == 1`, время новое.
  - `test_stat_before_any_request`: строка равна `{"running":false,"dropping":false,"epoch":3,"requests":0,"replies":0,"dropped":0,"ignored":0,"last_epoch":0,"last_client":"0.0.0.0"}` при `now_us = 3500000`.
  - `test_parse_epoch`: `"1767225600"` → true; `""`, `"0"`, `"-5"`, `"abc"`, `"12a"`, `"4294967296"` → false.
- [ ] **Step 2: Запустить** `test/host/run.sh` — FAIL: нет `ntp_state.h`.
- [ ] **Step 3: Реализовать `ntp_state.c`.** Без ESP-IDF и без выделения памяти; `last_client` в JSON — четыре октета через `%u.%u.%u.%u`.
- [ ] **Step 4: Запустить** `test/host/run.sh` — `host tests: 2 passed`.
- [ ] **Step 5: Коммит** `ntp_server: часы и счётчики сервера`.

### Task 3: Сервер на ESP-IDF

**Files:**
- Create: `components/ntp_server/ntp_server.c`, `components/ntp_server/include/ntp_server.h`, `components/ntp_server/CMakeLists.txt`

**Interfaces:**
- Consumes: Task 2.
- Produces:
  ```c
  esp_err_t ntp_server_start(uint32_t epoch);   /* ESP_ERR_NO_MEM; ESP_FAIL — порт 123 занят */
  esp_err_t ntp_server_set_time(uint32_t epoch);/* ESP_ERR_INVALID_STATE — не запущен */
  esp_err_t ntp_server_stop(void);
  esp_err_t ntp_server_set_drop(bool on);
  esp_err_t ntp_server_stat_json(char *buf, size_t len);
  ```

- [ ] **Step 1: CMake компонента** — по образцу `components/syslog/CMakeLists.txt`:
  `SRCS "ntp_server.c" "ntp_state.c"`, `INCLUDE_DIRS "include" "."`, `REQUIRES lwip esp_netif esp_timer`, `-Os`.
- [ ] **Step 2: Реализовать `ntp_server.c`.** Статические `ntp_state_t` и `struct udp_pcb *`;
  трогает их только поток lwIP (сборка без core locking — raw API из другой задачи нельзя). Каждая
  публичная функция передаёт команду в `esp_netif_tcpip_exec` и возвращает её код: вызов
  синхронный и сериализован (`esp_netif_lwip.c`, `esp_netif_lwip_ipc_call_msg`). `start`: если
  слушает — только время; иначе `udp_new_ip_type(IPADDR_TYPE_ANY)`, `udp_bind(IP_ANY_TYPE, 123)`
  (в том числе со стороны аплинка — так плату проверить с Mac), `udp_recv`, и лишь затем время.
  `stop`: `udp_remove` — на возврате порт закрыт. Обработчик: `ntp_state_handle` → `udp_sendto`
  при `NTP_REPLY` → `ntp_state_sent` только при `ERR_OK`. Логов в потоке lwIP нет.
- [ ] **Step 3: Сборка** (ESP-IDF ставится в Task 5, шаг 1 — сделать его первым, если ещё нет):
  `idf.py -B build_eth -D SDKCONFIG=sdkconfig.eth -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.eth_common;sdkconfig.defaults.wt32_eth01" build` — без ошибок и предупреждений в `components/ntp_server`.
- [ ] **Step 4: Коммит** `ntp_server: сервер на UDP 123`.

### Task 4: Команда консоли `ntp`

**Files:**
- Create: `components/ntp_server/cmd_ntp.c`; добавить в `SRCS`, `REQUIRES console`
- Modify: `components/ntp_server/include/ntp_server.h` — `void register_ntp(void);`
- Modify: `main/esp32_nat_router.c:1718` — `register_ntp();` после `register_router();`; `main/CMakeLists.txt` — `ntp_server` в `REQUIRES`/`PRIV_REQUIRES`

**Interfaces:**
- Consumes: Task 3, `ntp_parse_epoch` из Task 2.

- [ ] **Step 1: Реализовать `ntp`** — одна команда, разбор `argv` вручную, `.help` перечисляет пять форм.
  Ответы (stdout, по одной строке): `start|time|stop|drop` → `ok`; `stat` → JSON из
  `ntp_server_stat_json`. Ошибки (код возврата 1): нет или неверный epoch → `ntp: epoch must be 1..2085978495`;
  `drop` не `0`/`1` → `ntp: drop takes 1 or 0`; `time` при выключенном сервере → `ntp: not running`;
  порт 123 занят → `ntp: udp 123 is taken`; нет памяти → `ntp: out of memory`; неизвестная
  форма → текст `.help`. `stop` снимает `drop`; `drop` при выключенном сервере действует со
  следующего `start`.
- [ ] **Step 2: Сборка** — команда из Task 3, шаг 3: без ошибок.
- [ ] **Step 3: Коммит** `ntp_server: команда консоли ntp`.

### Task 5: Версия, сборка, проверка на плате

**Files:**
- Modify: `CMakeLists.txt:5`, `manifest_wt32_eth01.json:3` — `2.5.0-waterius.1`

- [ ] **Step 1: ESP-IDF v5.5.4** — `git clone -b v5.5.4 --recursive https://github.com/espressif/esp-idf.git ~/esp/esp-idf-v5.5.4 && ~/esp/esp-idf-v5.5.4/install.sh esp32`; дальше каждая сборка — после `. ~/esp/esp-idf-v5.5.4/export.sh`.
- [ ] **Step 2: Версия** — `PROJECT_VER` и `version` манифеста.
- [ ] **Step 3: Сборка и размер** — команда из Task 3, шаг 3; затем `idf.py -B build_eth size` —
  приложение меньше 1536 КиБ; записать процент от `ota_0` в описание PR.
- [ ] **Step 4: Хостовые тесты** — `test/host/run.sh` → `host tests: 2 passed`.
- [ ] **Step 5: Коммит** `Версия 2.5.0-waterius.1` и пуш ветки; PR `waterius/esp32_nat_router` → `master`.
- [ ] **Step 6: Прошивка роутера — владелец**, через веб-интерфейс роутера, образ
  `build_eth/esp32_nat_router.bin`. До этого: у роутера задан пароль (без него SSH закрыт),
  стенд после прошивки не работает, пока `router.py` не переведён на SSH (следующий план).
- [ ] **Step 7: Проверка на плате** (скрипт в scratchpad, не в репозитории): по SSH на адрес
  роутера в домашней сети — `version` → `2.5.0-waterius.1`; `ntp stat` → `"running":false`;
  `ntp start 1767225600`; запрос NTP с Mac на UDP 123 роутера → метка отправки ≈ 1767225600 +
  прошедшее; `ntp stat` → `requests` 1, `replies` 1, `last_client` = адрес Mac; `ntp drop 1` → запрос
  без ответа по тайм-ауту, `dropped` 1; `ntp stop` и сразу запрос → ICMP «port unreachable»
  (`ConnectionRefusedError` у UDP-сокета с `connect`); `ntp start` дважды → счётчики целы.
