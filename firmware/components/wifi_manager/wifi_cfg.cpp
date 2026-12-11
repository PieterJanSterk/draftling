/* Parser for the multi-network /sdcard/wifi.cfg. See wifi_cfg.h. */
#include "wifi_cfg.h"

#include <string.h>

/* Find the end of the line starting at `p` (limit `end`). Sets *next to
 * the start of the following line and returns the length of this line
 * WITHOUT its "\n" or "\r\n". *had_nl tells whether a newline ended it. */
static size_t next_line(const char *p, const char *end, const char **next, bool *had_nl)
{
    const char *q = p;
    while (q < end && *q != '\n') q++;
    *had_nl = (q < end);
    *next = *had_nl ? q + 1 : q;
    size_t n = (size_t)(q - p);
    if (n > 0 && p[n - 1] == '\r') n--;   /* strip the CR of "\r\n" */
    return n;
}

extern "C" int wifi_cfg_parse(const char *buf, size_t len, wifi_cfg_entry_t *out, int max)
{
    if (!buf || !out || max <= 0) return 0;

    const char *p = buf, *end = buf + len;
    int count = 0;

    while (p < end && count < max) {
        /* --- SSID line --- */
        const char *after_ssid;
        bool ssid_nl;
        size_t ssid_len = next_line(p, end, &after_ssid, &ssid_nl);
        if (!ssid_nl) break;            /* SSID must be newline-terminated */
        const char *ssid = p;
        p = after_ssid;
        if (ssid_len == 0) continue;    /* blank separator line: skip */

        /* --- password line (may be empty, may lack its final newline) --- */
        const char *after_pass;
        bool pass_nl;
        size_t pass_len = next_line(p, end, &after_pass, &pass_nl);
        const char *pass = p;
        p = after_pass;

        if (ssid_len > WIFI_CFG_SSID_MAX || pass_len > WIFI_CFG_PASS_MAX) continue;

        /* first entry for an SSID wins */
        bool dup = false;
        for (int i = 0; i < count; i++) {
            if (strlen(out[i].ssid) == ssid_len && memcmp(out[i].ssid, ssid, ssid_len) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) continue;

        memcpy(out[count].ssid, ssid, ssid_len);
        out[count].ssid[ssid_len] = '\0';
        memcpy(out[count].pass, pass, pass_len);
        out[count].pass[pass_len] = '\0';
        count++;
    }
    return count;
}

extern "C" int wifi_cfg_rank(const wifi_cfg_entry_t *known, int nknown,
                             const wifi_cfg_visible_t *seen, int nseen,
                             int *order, int max)
{
    if (!known || !seen || !order || max <= 0) return 0;

    int rssi_of[WIFI_CFG_MAX_NETWORKS];   /* best signal per known entry */
    int n = 0;
    if (nknown > WIFI_CFG_MAX_NETWORKS) nknown = WIFI_CFG_MAX_NETWORKS;

    for (int i = 0; i < nknown && n < max; i++) {
        bool found = false;
        int best = 0;
        for (int j = 0; j < nseen; j++) {
            if (strcmp(known[i].ssid, seen[j].ssid) != 0) continue;
            if (!found || seen[j].rssi > best) best = seen[j].rssi;
            found = true;
        }
        if (!found) continue;

        /* Insert sorted by signal, strongest first. Inserting AFTER
         * entries with an equal signal keeps the file order for ties. */
        int pos = n;
        while (pos > 0 && rssi_of[pos - 1] < best) {
            rssi_of[pos] = rssi_of[pos - 1];
            order[pos] = order[pos - 1];
            pos--;
        }
        rssi_of[pos] = best;
        order[pos] = i;
        n++;
    }
    return n;
}

extern "C" int wifi_cfg_upsert(wifi_cfg_entry_t *list, int n, int max,
                               const char *ssid, const char *pass)
{
    if (!list || !ssid || n < 0 || n > max) return -1;
    if (!pass) pass = "";
    size_t sl = strlen(ssid), pl = strlen(pass);
    if (sl == 0 || sl > WIFI_CFG_SSID_MAX || pl > WIFI_CFG_PASS_MAX) return -1;
    /* A newline would split the entry into two lines in the file. */
    if (strpbrk(ssid, "\r\n") || strpbrk(pass, "\r\n")) return -1;

    for (int i = 0; i < n; i++) {
        if (strcmp(list[i].ssid, ssid) == 0) {      /* known: new password, same place */
            memcpy(list[i].pass, pass, pl + 1);
            return n;
        }
    }
    if (n >= max) return -1;                        /* full */
    memcpy(list[n].ssid, ssid, sl + 1);
    memcpy(list[n].pass, pass, pl + 1);
    return n + 1;
}

extern "C" int wifi_cfg_format(const wifi_cfg_entry_t *list, int n, char *buf, size_t size)
{
    if (!list || !buf || size == 0 || n < 0) return -1;
    size_t pos = 0;
    for (int i = 0; i < n; i++) {
        size_t sl = strlen(list[i].ssid), pl = strlen(list[i].pass);
        if (pos + sl + 1 + pl + 1 + 1 > size) return -1;   /* +1: final NUL */
        memcpy(buf + pos, list[i].ssid, sl);  pos += sl;  buf[pos++] = '\n';
        memcpy(buf + pos, list[i].pass, pl);  pos += pl;  buf[pos++] = '\n';
    }
    buf[pos] = '\0';
    return (int)pos;
}
