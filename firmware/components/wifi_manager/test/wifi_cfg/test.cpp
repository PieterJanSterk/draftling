/* Host test of the wifi.cfg parser (see run.sh). */
#include <cstdio>
#include <cstring>
#include <string>
#include "wifi_cfg.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static int parse(const std::string &s, wifi_cfg_entry_t *e, int max = WIFI_CFG_MAX_NETWORKS)
{
    return wifi_cfg_parse(s.data(), s.size(), e, max);
}

int main()
{
    wifi_cfg_entry_t e[WIFI_CFG_MAX_NETWORKS];

    /* old one-network format keeps working (with and without final newline) */
    CHECK(parse("Home\nsecret\n", e) == 1 && !strcmp(e[0].ssid, "Home") && !strcmp(e[0].pass, "secret"));
    CHECK(parse("Home\nsecret", e) == 1 && !strcmp(e[0].pass, "secret"));
    CHECK(parse("Home\r\nsecret\r\n", e) == 1 && !strcmp(e[0].ssid, "Home") && !strcmp(e[0].pass, "secret"));

    /* open network, as wifi_manager_save_to_file() writes it: "SSID\n\n" */
    CHECK(parse("Cafe\n\n", e) == 1 && !strcmp(e[0].ssid, "Cafe") && e[0].pass[0] == '\0');
    CHECK(parse("Cafe\n", e) == 1 && e[0].pass[0] == '\0');

    /* two and three networks, order preserved */
    CHECK(parse("Home\npw1\nSchool\npw2\n", e) == 2);
    CHECK(!strcmp(e[0].ssid, "Home") && !strcmp(e[1].ssid, "School") && !strcmp(e[1].pass, "pw2"));
    CHECK(parse("A\n1\r\nB\r\n2\nC\n3", e) == 3 && !strcmp(e[2].ssid, "C") && !strcmp(e[2].pass, "3"));

    /* blank lines between networks are skipped; an open network in the middle still works */
    CHECK(parse("A\n1\n\nB\n2\n", e) == 2 && !strcmp(e[1].ssid, "B"));
    CHECK(parse("A\n\n\nB\n2\n", e) == 2 && e[0].pass[0] == '\0' && !strcmp(e[1].ssid, "B"));

    /* spaces are part of SSID and password (not trimmed) */
    CHECK(parse("My Home\nmy secret \n", e) == 1 && !strcmp(e[0].ssid, "My Home") && !strcmp(e[0].pass, "my secret "));

    /* garbage / empty input */
    CHECK(parse("", e) == 0);
    CHECK(parse("\n\n\n", e) == 0);
    CHECK(parse("NoNewline", e) == 0);               /* SSID must end with newline, as before */
    CHECK(wifi_cfg_parse(NULL, 0, e, 8) == 0);
    CHECK(wifi_cfg_parse("A\n1\n", 4, NULL, 8) == 0);
    CHECK(wifi_cfg_parse("A\n1\n", 4, e, 0) == 0);

    /* duplicates: first wins */
    CHECK(parse("A\n1\nA\n2\n", e) == 1 && !strcmp(e[0].pass, "1"));

    /* limits: 32-char SSID ok, 33 skipped; 64-char password ok, 65 skipped */
    std::string s32(32, 's'), s33(33, 's'), p64(64, 'p'), p65(65, 'p');
    CHECK(parse(s32 + "\n" + p64 + "\n", e) == 1 && strlen(e[0].ssid) == 32 && strlen(e[0].pass) == 64);
    CHECK(parse(s33 + "\nx\nOk\ny\n", e) == 1 && !strcmp(e[0].ssid, "Ok"));
    CHECK(parse("Bad\n" + p65 + "\nOk\ny\n", e) == 1 && !strcmp(e[0].ssid, "Ok"));

    /* more entries than the array holds: stop at max */
    std::string many;
    for (int i = 0; i < 12; i++) many += "N" + std::to_string(i) + "\npw\n";
    CHECK(parse(many, e) == WIFI_CFG_MAX_NETWORKS && !strcmp(e[7].ssid, "N7"));
    CHECK(parse(many, e, 2) == 2);

    /* input without a terminating NUL is handled by length (not by strlen) */
    const char raw[] = {'A', '\n', '1', '\n', 'B', '\n', '2', 'X', 'X'};
    CHECK(wifi_cfg_parse(raw, 7, e, 8) == 2 && !strcmp(e[1].pass, "2"));

    /* ---- wifi_cfg_rank ---- */
    {
        wifi_cfg_entry_t k[3];
        strcpy(k[0].ssid, "Home");   strcpy(k[0].pass, "a");
        strcpy(k[1].ssid, "School"); strcpy(k[1].pass, "b");
        strcpy(k[2].ssid, "Phone");  strcpy(k[2].pass, "c");
        wifi_cfg_visible_t v[5];
        int ord[8];
        auto vis = [&](int i, const char *s, int r) { strcpy(v[i].ssid, s); v[i].rssi = r; };

        /* at school: only School (plus strangers) is visible */
        vis(0, "Neighbour", -40); vis(1, "School", -70); vis(2, "Eduroam", -50);
        CHECK(wifi_cfg_rank(k, 3, v, 3, ord, 8) == 1 && ord[0] == 1);

        /* nothing known in range */
        CHECK(wifi_cfg_rank(k, 3, v, 1, ord, 8) == 0);
        CHECK(wifi_cfg_rank(k, 3, v, 0, ord, 8) == 0);

        /* two known visible: strongest first, whatever the file order */
        vis(0, "Home", -80); vis(1, "School", -60);
        CHECK(wifi_cfg_rank(k, 3, v, 2, ord, 8) == 2 && ord[0] == 1 && ord[1] == 0);

        /* same SSID twice (two bands): the strongest of them counts */
        vis(0, "Home", -85); vis(1, "School", -70); vis(2, "Home", -55);
        CHECK(wifi_cfg_rank(k, 3, v, 3, ord, 8) == 2 && ord[0] == 0 && ord[1] == 1);

        /* equal signal: file order wins */
        vis(0, "Phone", -60); vis(1, "School", -60); vis(2, "Home", -60);
        CHECK(wifi_cfg_rank(k, 3, v, 3, ord, 8) == 3 && ord[0] == 0 && ord[1] == 1 && ord[2] == 2);

        /* max limits the output; bad arguments are harmless */
        CHECK(wifi_cfg_rank(k, 3, v, 3, ord, 2) == 2);
        CHECK(wifi_cfg_rank(NULL, 3, v, 3, ord, 8) == 0);
        CHECK(wifi_cfg_rank(k, 3, v, 3, ord, 0) == 0);
    }

    /* ---- wifi_cfg_upsert / wifi_cfg_format ---- */
    {
        wifi_cfg_entry_t l[3];
        int n = 0;
        n = wifi_cfg_upsert(l, n, 3, "Home", "a");      CHECK(n == 1);
        n = wifi_cfg_upsert(l, n, 3, "School", "b");    CHECK(n == 2);
        n = wifi_cfg_upsert(l, n, 3, "Home", "newpw");  /* update keeps the place */
        CHECK(n == 2 && !strcmp(l[0].ssid, "Home") && !strcmp(l[0].pass, "newpw") && !strcmp(l[1].ssid, "School"));
        n = wifi_cfg_upsert(l, n, 3, "Cafe", "");       /* open network */
        CHECK(n == 3 && l[2].pass[0] == '\0');
        CHECK(wifi_cfg_upsert(l, n, 3, "Extra", "x") == -1);          /* full */
        CHECK(wifi_cfg_upsert(l, n, 3, "Cafe", "now-secret") == 3);   /* full, but known: fine */
        CHECK(wifi_cfg_upsert(l, 2, 3, "", "x") == -1);               /* empty SSID */
        CHECK(wifi_cfg_upsert(l, 2, 3, "Bad\nname", "x") == -1);      /* newline would break the file */
        CHECK(wifi_cfg_upsert(l, 2, 3, "Ok", "pw\r") == -1);
        CHECK(wifi_cfg_upsert(l, 2, 3, "Ok", NULL) == 3 && l[2].pass[0] == '\0');

        char out[256];
        int len = wifi_cfg_format(l, 3, out, sizeof(out));
        CHECK(len == (int)strlen(out) && !strcmp(out, "Home\nnewpw\nSchool\nb\nOk\n\n"));
        /* what format writes, parse reads back */
        wifi_cfg_entry_t back[8];
        CHECK(wifi_cfg_parse(out, (size_t)len, back, 8) == 3 && !strcmp(back[2].ssid, "Ok") && back[2].pass[0] == '\0');
        /* does not fit -> -1, and exactly-fitting works */
        char tiny[8];
        CHECK(wifi_cfg_format(l, 3, tiny, sizeof(tiny)) == -1);
        char fit[7];   /* "Home\nx\n" = 7 bytes + NUL = 8 */
        wifi_cfg_entry_t one[1]; strcpy(one[0].ssid, "Home"); strcpy(one[0].pass, "x");
        CHECK(wifi_cfg_format(one, 1, fit, sizeof(fit)) == -1);
        char fit8[8];
        CHECK(wifi_cfg_format(one, 1, fit8, sizeof(fit8)) == 7 && !strcmp(fit8, "Home\nx\n"));
        CHECK(wifi_cfg_format(l, 0, out, sizeof(out)) == 0 && out[0] == '\0');
    }

    if (failures) { printf("%d check(s) FAILED\n", failures); return 1; }
    printf("wifi_cfg: all checks passed\n");
    return 0;
}
