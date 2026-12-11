#pragma once
/*
 * Parser for /sdcard/wifi.cfg, which may now list several networks.
 *
 * File format (backward compatible with the old one-network file):
 *
 *     HomeNetwork          <- line 1: SSID
 *     home-password        <- line 2: password (empty line = open network)
 *     SchoolNetwork        <- line 3: SSID of the next network
 *     school-password      <- line 4: its password
 *
 * i.e. simply repeated SSID / password line pairs. An old file with
 * one pair is a list with one entry. The order is the priority order
 * the connect code can use as a tie-breaker.
 *
 * Kept free of ESP-IDF headers so it can be tested on a PC
 * (see test/wifi_cfg/run.sh).
 */

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WIFI_CFG_MAX_NETWORKS 8   /* more entries in the file are ignored */
#define WIFI_CFG_SSID_MAX     32  /* 802.11 limit */
#define WIFI_CFG_PASS_MAX     64  /* WPA2 passphrase is at most 63; one spare */

typedef struct {
    char ssid[WIFI_CFG_SSID_MAX + 1];
    char pass[WIFI_CFG_PASS_MAX + 1];
} wifi_cfg_entry_t;

/* Parse the text of wifi.cfg (`len` bytes, need not be NUL-terminated;
 * the buffer is not modified). Writes at most `max` entries to `out`
 * and returns how many were stored (0 = nothing usable).
 *
 * Rules:
 *  - Windows line endings (\r\n) are accepted.
 *  - The SSID line must end with a newline (as the old parser required);
 *    the password line may be the last line without one.
 *  - A blank line where an SSID is expected is skipped, so you may put
 *    empty lines between networks for readability. (A blank PASSWORD
 *    line is not skipped: it means "open network".)
 *  - An entry with an SSID longer than 32 or a password longer than 64
 *    characters is skipped.
 *  - A second entry with an SSID already listed is skipped (first wins).
 */
int wifi_cfg_parse(const char *buf, size_t len, wifi_cfg_entry_t *out, int max);

/* One network seen by a WiFi scan (just what the ranking needs). */
typedef struct {
    char ssid[WIFI_CFG_SSID_MAX + 1];
    int rssi;   /* dBm, closer to 0 = stronger */
} wifi_cfg_visible_t;

/* Decide which configured networks to try, and in which order.
 *
 * `known` is the list from wifi_cfg_parse(), `seen` the scan results
 * (may contain the same SSID several times, e.g. one per band: the
 * strongest counts). Writes the INDICES into `known` of every
 * configured network that was seen, strongest signal first, to
 * `order` (at most `max`), and returns how many. Networks that were
 * not seen are left out. Equal signals keep their order in the file,
 * so the file order is the priority order. */
int wifi_cfg_rank(const wifi_cfg_entry_t *known, int nknown,
                  const wifi_cfg_visible_t *seen, int nseen,
                  int *order, int max);

/* Add a network to the list, or update the password of one that is
 * already there (its place in the list is kept). `n` is the current
 * number of entries, `max` the capacity of `list`. Returns the new
 * number of entries, or -1 when the SSID/password is invalid (empty
 * SSID, too long) or the list is full and the SSID is new. */
int wifi_cfg_upsert(wifi_cfg_entry_t *list, int n, int max,
                    const char *ssid, const char *pass);

/* Write the list in file format ("SSID\npassword\n" per network) into
 * `buf` (NUL-terminated). Returns the length, or -1 if it does not fit. */
int wifi_cfg_format(const wifi_cfg_entry_t *list, int n, char *buf, size_t size);

#ifdef __cplusplus
}
#endif
