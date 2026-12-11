/* Host test of the multi-network connect logic (see run.sh). The real
 * block of wifi_manager.cpp is included below; everything it calls is
 * faked here. */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "esp_err.h"
#include "wifi_manager.h"
#include "wifi_cfg.h"

#define ESP_LOGE(tag, ...) ((void)0)
#define ESP_LOGW(tag, ...) ((void)0)
#define ESP_LOGI(tag, ...) ((void)0)
[[maybe_unused]] static const char *TAG = "test";

/* ---- fakes ---- */
static std::string g_file;            /* content of /sdcard/wifi.cfg; empty + g_nofile = missing */
static bool g_nofile = false;
static std::vector<wifi_scan_result_t> g_scan;
static esp_err_t g_scan_err = ESP_OK;
static std::vector<std::string> g_ok_ssids;   /* networks the fake "connects" to */
static std::vector<std::string> g_tried;      /* what connect_to was called with */
static std::vector<wifi_state_t> g_states;
static int g_load_configured_calls = 0;

static void set_state(wifi_state_t st) { g_states.push_back(st); }

esp_err_t sd_card_read_file(const char *, char **buf, size_t *len)
{
    if (g_nofile) return ESP_FAIL;
    *buf = (char *)malloc(g_file.size() + 1);
    memcpy(*buf, g_file.data(), g_file.size());
    (*buf)[g_file.size()] = '\0';
    *len = g_file.size();
    return ESP_OK;
}
extern "C" esp_err_t wifi_manager_scan(wifi_scan_result_t *r, int max, int *n)
{
    *n = 0;
    if (g_scan_err != ESP_OK) return g_scan_err;
    for (auto &s : g_scan) { if (*n < max) r[(*n)++] = s; }
    return ESP_OK;
}
extern "C" esp_err_t wifi_manager_connect_to(const char *ssid, const char *, bool)
{
    g_tried.push_back(ssid);
    for (auto &o : g_ok_ssids) if (o == ssid) return ESP_OK;
    return ESP_FAIL;
}
/* the original single-network path, replaced by a marker */
static bool load_configured(char *ssid, size_t, char *pass, size_t, bool)
{
    g_load_configured_calls++;
    strcpy(ssid, "FromNvs"); strcpy(pass, "x");
    return true;
}

static std::string g_written; static bool g_wrote = false;
esp_err_t sd_card_write_file(const char *, const char *data, size_t len)
{
    g_written.assign(data, len); g_wrote = true; return ESP_OK;
}
#include "block.inc"
#include "block.inc.save"

/* ---- test helpers ---- */
static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static void reset()
{
    g_file.clear(); g_nofile = false; g_scan.clear(); g_scan_err = ESP_OK;
    g_written.clear(); g_wrote = false; g_ok_ssids.clear(); g_tried.clear(); g_states.clear(); g_load_configured_calls = 0;
}
static void see(const char *ssid, int rssi)
{
    wifi_scan_result_t r = {};
    strcpy(r.ssid, ssid); r.rssi = rssi;
    g_scan.push_back(r);
}

int main()
{
    /* one network in the file: old path, no scan, no list logic */
    reset(); g_file = "Home\npw\n"; g_ok_ssids = {"FromNvs"};
    CHECK(wifi_manager_connect() == ESP_OK);
    CHECK(g_load_configured_calls == 1 && g_tried.size() == 1 && g_tried[0] == "FromNvs");

    /* no file at all: still the old path (NVS) */
    reset(); g_nofile = true; g_ok_ssids = {"FromNvs"};
    CHECK(wifi_manager_connect() == ESP_OK && g_load_configured_calls == 1);

    /* two networks, only School in range */
    reset(); g_file = "Home\na\nSchool\nb\n"; see("School", -70); see("Other", -30);
    g_ok_ssids = {"School"};
    CHECK(wifi_manager_connect() == ESP_OK);
    CHECK(g_tried.size() == 1 && g_tried[0] == "School" && g_load_configured_calls == 0);

    /* both in range: strongest first */
    reset(); g_file = "Home\na\nSchool\nb\n"; see("Home", -80); see("School", -50);
    g_ok_ssids = {"Home", "School"};
    CHECK(wifi_manager_connect() == ESP_OK && g_tried.size() == 1 && g_tried[0] == "School");

    /* strongest fails (wrong password...): fall back to the next one */
    reset(); g_file = "Home\na\nSchool\nb\n"; see("Home", -80); see("School", -50);
    g_ok_ssids = {"Home"};
    CHECK(wifi_manager_connect() == ESP_OK);
    CHECK(g_tried.size() == 2 && g_tried[0] == "School" && g_tried[1] == "Home");

    /* nothing known in range: error state reported, nothing tried */
    reset(); g_file = "Home\na\nSchool\nb\n"; see("Neighbour", -40);
    CHECK(wifi_manager_connect() == ESP_FAIL);
    CHECK(g_tried.empty() && !g_states.empty() && g_states.back() == WIFI_STATE_ERROR);

    /* all fail: gives up after CONNECT_MAX_ATTEMPTS */
    reset(); g_file = "A\n1\nB\n2\nC\n3\nD\n4\nE\n5\n";
    for (const char *s : {"A", "B", "C", "D", "E"}) see(s, -60);
    CHECK(wifi_manager_connect() == ESP_FAIL && (int)g_tried.size() == CONNECT_MAX_ATTEMPTS);

    /* scan refused because the radio is busy: reported as before, no state change to ERROR */
    reset(); g_file = "Home\na\nSchool\nb\n"; g_scan_err = ESP_ERR_INVALID_STATE;
    CHECK(wifi_manager_connect() == ESP_ERR_INVALID_STATE);
    CHECK(g_tried.empty() && (g_states.empty() || g_states.back() != WIFI_STATE_ERROR));

    /* other scan error: counts as failed connect */
    reset(); g_file = "Home\na\nSchool\nb\n"; g_scan_err = ESP_FAIL;
    CHECK(wifi_manager_connect() == ESP_FAIL && g_states.back() == WIFI_STATE_ERROR);

    /* ---- wifi_manager_save_to_file: add / update instead of overwrite ---- */
    reset(); g_nofile = true;                       /* no wifi.cfg yet */
    CHECK(wifi_manager_save_to_file("Home", "pw1") == ESP_OK && g_written == "Home\npw1\n");
    reset(); g_file = "Home\npw1\n";               /* old one-network file */
    CHECK(wifi_manager_save_to_file("School", "pw2") == ESP_OK && g_written == "Home\npw1\nSchool\npw2\n");
    reset(); g_file = "Home\npw1\nSchool\npw2\n";  /* password change keeps the place */
    CHECK(wifi_manager_save_to_file("Home", "new") == ESP_OK && g_written == "Home\nnew\nSchool\npw2\n");
    reset(); g_file = "Home\npw1\n";               /* open network */
    CHECK(wifi_manager_save_to_file("Cafe", NULL) == ESP_OK && g_written == "Home\npw1\nCafe\n\n");
    reset(); g_file = "Home\npw1\n";               /* invalid: nothing is written */
    CHECK(wifi_manager_save_to_file("", "x") == ESP_ERR_INVALID_SIZE && !g_wrote);
    CHECK(wifi_manager_save_to_file(NULL, "x") == ESP_ERR_INVALID_ARG && !g_wrote);
    reset(); for (int i = 0; i < 8; i++) g_file += "N" + std::to_string(i) + "\np\n";   /* full */
    CHECK(wifi_manager_save_to_file("Ninth", "p") == ESP_ERR_INVALID_SIZE && !g_wrote);
    CHECK(wifi_manager_save_to_file("N3", "changed") == ESP_OK && g_wrote);

    if (failures) { printf("%d check(s) FAILED\n", failures); return 1; }
    printf("connect: all checks passed\n");
    return 0;
}
