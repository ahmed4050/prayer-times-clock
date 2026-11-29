/*
 * إدارة الـ WiFi مع وضع "نقطة وصول + بوابة أسيرة" عند غياب الاتصال.
 */
#include "wifi_manager.h"
#include "config.h"
#include "secrets.h"

#include <string.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>

static const uint32_t CONNECT_TIMEOUT_MS = 15000UL;
static const IPAddress AP_LOCAL_IP(192, 168, 4, 1);
static const IPAddress AP_GATEWAY(192, 168, 4, 1);
static const IPAddress AP_NETMASK(255, 255, 255, 0);

#define NVS_NS       "wifim"
#define AP_PREFIX    "PrayerClock-"

#ifndef AP_PASSWORD
#error "AP_PASSWORD is missing from include/secrets.h (see include/secrets.example.h)"
#endif
// WPA2 accepts 8 to 63 characters; any other length stops the setup network from starting.
static_assert(sizeof(AP_PASSWORD) - 1 >= 8 && sizeof(AP_PASSWORD) - 1 <= 63,
              "AP_PASSWORD must be 8 to 63 characters");

static WebServer s_server(80);
static DNSServer s_dns;
static bool s_ap_active = false;

static WmState s_state = WM_STATE_OFF;
static uint32_t s_connect_start = 0;
static uint32_t s_pending_reconnect = 0;
static char s_ssid[33] = "";
static char s_pass[65] = "";
static char s_ap_ssid[32] = "";

static bool load_credentials(char *ssid, size_t ssid_len, char *pass, size_t pass_len)
{
    Preferences prefs;
    if (!prefs.begin(NVS_NS, true)) {
        return false;
    }
    size_t n = prefs.getString("ssid", ssid, ssid_len);
    prefs.getString("pass", pass, pass_len);
    prefs.end();
    return n > 0;
}

static void save_credentials(const char *ssid, const char *pass)
{
    Preferences prefs;
    if (!prefs.begin(NVS_NS, false)) {
        return;
    }
    prefs.putString("ssid", ssid);
    prefs.putString("pass", pass);
    prefs.end();
}

static void clear_credentials(void)
{
    Preferences prefs;
    if (!prefs.begin(NVS_NS, false)) {
        return;
    }
    prefs.remove("ssid");
    prefs.remove("pass");
    prefs.end();
    s_ssid[0] = '\0';
    s_pass[0] = '\0';
}

static void start_connect(const char *ssid, const char *pass)
{
    if (ssid != s_ssid) snprintf(s_ssid, sizeof(s_ssid), "%s", ssid);
    if (pass != s_pass) snprintf(s_pass, sizeof(s_pass), "%s", pass);
    WiFi.mode(WIFI_STA);
    WiFi.begin(s_ssid, s_pass);
    s_connect_start = millis();
    s_state = WM_STATE_CONNECTING;
    Serial.printf("[wifi] connecting to \"%s\"...\n", ssid);
}

/* ---------------- صفحة الويب للبوابة الأسيرة ---------------- */

static void url_encode(char *dst, size_t dst_len, const char *src)
{
    static const char *hex = "0123456789ABCDEF";
    size_t di = 0;
    for (const char *p = src; *p && di + 3 < dst_len; ++p) {
        unsigned char c = (unsigned char)*p;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            dst[di++] = (char)c;
        } else {
            dst[di++] = '%';
            dst[di++] = hex[(c >> 4) & 0xF];
            dst[di++] = hex[c & 0xF];
        }
    }
    dst[di] = '\0';
}

static void html_escape(char *dst, size_t dst_len, const char *src)
{
    size_t di = 0;
    for (const char *p = src; *p && di + 6 < dst_len; ++p) {
        switch (*p) {
        case '&':  memcpy(dst + di, "&amp;", 5);  di += 5; break;
        case '<':  memcpy(dst + di, "&lt;", 4);   di += 4; break;
        case '>':  memcpy(dst + di, "&gt;", 4);   di += 4; break;
        case '"':  memcpy(dst + di, "&quot;", 6); di += 6; break;
        default:   dst[di++] = *p; break;
        }
    }
    dst[di] = '\0';
}

enum class ScanState { pending, running, complete, failed };
static ScanState scan_state = ScanState::pending;
static uint32_t portal_opened_ms;
static int scan_count;

static void update_scan() {
    if (scan_state == ScanState::pending && millis() - portal_opened_ms >= 1500) {
        scan_state = ScanState::running;
        const int started = WiFi.scanNetworks(true, false, false, 120);
        if (started == WIFI_SCAN_FAILED) {
            scan_state = ScanState::failed;
            log_w("[wifi] scan could not start");
        }
    }
    if (scan_state != ScanState::running) return;
    const int result = WiFi.scanComplete();
    if (result == WIFI_SCAN_RUNNING) return;
    if (result < 0) {
        esp_wifi_scan_stop();
        WiFi.scanDelete();
        scan_state = ScanState::failed;
        log_w("[wifi] scan failed");
    } else {
        scan_count = result;
        scan_state = ScanState::complete;
        log_i("[wifi] scan complete: %d networks", result);
    }
}

static void restart_scan() {
    if (scan_state == ScanState::running) return;
    WiFi.scanDelete();
    scan_state = ScanState::pending;
    update_scan();
}

static void web_send_config(const char *prefill_ssid)
{
    const bool scanning = scan_state == ScanState::pending || scan_state == ScanState::running;
    const char *head =
        "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        "<title>WiFi Setup</title><style>"
        "body{font-family:Tahoma,Arial,sans-serif;background:#0B1026;color:#fff;margin:0;padding:16px}"
        ".card{background:#141E3F;border-radius:12px;padding:20px;max-width:540px;margin:20px auto}"
        "h1{color:#E8C766;font-size:20px;text-align:center;margin:0 0 6px}"
        ".info{text-align:center;color:#93A5D4;font-size:13px;margin:10px 0}"
        "label{display:block;font-size:14px;color:#93A5D4;margin:10px 0 4px}"
        "input{width:100%;padding:10px;box-sizing:border-box;border-radius:8px;border:0;font-size:16px;margin-bottom:8px}"
        "button{width:100%;padding:12px;background:#2E9E5B;color:#fff;border:0;border-radius:8px;font-size:17px;margin-top:6px}"
        ".net{display:block;padding:10px;background:#22305C;border-radius:8px;margin:6px 0;color:#fff;text-decoration:none;font-size:15px}"
        ".net b{color:#E8C766}"
        "</style></head><body><div class=\"card\">"
        "<h1>WiFi Setup</h1>"
        "<div class=\"info\">Tap your network to select it, then enter the password.</div>";
    s_server.sendHeader("Cache-Control", "no-store");
    s_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    s_server.send(200, "text/html; charset=utf-8", "");
    s_server.sendContent(head);

    if (scanning) {
        s_server.sendContent("<p class=\"info\">Searching for networks…</p>");
    } else if (scan_state == ScanState::failed) {
        s_server.sendContent("<p class=\"info\">Network search failed. Scan again or enter the network name manually.</p>");
    } else {
        int shown = 0;
        for (int i = 0; i < scan_count; ++i) {
            const String ssid = WiFi.SSID(i);
            if (ssid.isEmpty() || ssid == s_ap_ssid) continue;
            bool duplicate = false;
            for (int j = 0; j < i && !duplicate; ++j) duplicate = WiFi.SSID(j) == ssid;
            if (duplicate) continue;
            char enc[32 * 3 + 1], esc[32 * 6 + 1];
            url_encode(enc, sizeof(enc), ssid.c_str());
            html_escape(esc, sizeof(esc), ssid.c_str());
            const char *lock = WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "" : " &#128274;";
            char row[384];
            snprintf(row, sizeof(row), "<a class=\"net\" href=\"/?ssid=%s\"><b>%s</b>%s</a>", enc, esc, lock);
            s_server.sendContent(row);
            ++shown;
        }
        if (!shown) {
            s_server.sendContent("<p class=\"info\">No visible 2.4 GHz networks found. Scan again or enter the network name manually.</p>");
        }
    }

    char pre[32 * 6 + 12] = "";
    if (prefill_ssid && prefill_ssid[0]) {
        char esc[32 * 6 + 1];
        html_escape(esc, sizeof(esc), prefill_ssid);
        snprintf(pre, sizeof(pre), "value=\"%s\"", esc);
    }

    char form[1000];
    snprintf(form, sizeof(form),
        "<form method=\"post\" action=\"/save\">"
        "<label>Network name (SSID)</label>"
        "<input type=\"text\" name=\"ssid\" %s>"
        "<label>Password</label>"
        "<input type=\"password\" name=\"pass\">"
        "<button type=\"submit\">Save & Connect</button>"
        "</form>"
        "<div class=\"info\">If the network is open, leave the password empty.</div>"
        "<div style=\"text-align:center;\"><a href=\"/rescan\" style=\"color:#93A5D4;text-decoration:underline\">Scan again</a>"
        " &nbsp;|&nbsp; ", pre);
    s_server.sendContent(form);
    s_server.sendContent(
        "<form method=\"post\" action=\"/forget\" style=\"display:inline\">"
        "<button type=\"submit\" style=\"width:auto;padding:0;margin:0;background:none;color:#E05A5A;"
        "font-size:16px;text-decoration:underline\">Forget saved network</button></form></div>"
        "</div>");
    if (scanning) {
        // Leave manually entered values alone if a user begins typing while scanning.
        s_server.sendContent("<script>let editing=false;document.addEventListener('input',()=>editing=true);"
                             "setTimeout(()=>{if(!editing)location.reload();},2000);</script>");
    }
    s_server.sendContent("</body></html>");
    s_server.sendContent("");
}

static void web_handle_root(void)
{
    // WebServer already decodes query parameters, including literal % and +.
    const String ssid = s_server.arg("ssid");
    web_send_config(ssid.length() <= 32 ? ssid.c_str() : "");
}

static void web_handle_save(void)
{
    const String ssid_arg = s_server.arg("ssid");
    const String pass_arg = s_server.arg("pass");
    if (ssid_arg.isEmpty() || ssid_arg.length() > 32 || pass_arg.length() > 64) {
        s_server.send(400, "text/plain; charset=utf-8", "Enter a network name of 1–32 bytes and a password of at most 64 bytes.");
        return;
    }
    const char *ssid = ssid_arg.c_str();
    const char *pass = pass_arg.c_str();
    save_credentials(ssid, pass);
    s_pending_reconnect = millis() + 600;
    Serial.printf("[wifi] saved credentials for \"%s\"\n", ssid);
    s_server.send(200, "text/html; charset=utf-8",
        "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
        "<meta http-equiv=\"refresh\" content=\"4;url=http://192.168.4.1/\"></head>"
        "<body style=\"background:#0B1026;color:#fff;font-family:Tahoma;text-align:center;padding:60px\">"
        "<h2 style=\"color:#2E9E5B\">Saved</h2>"
        "<p style=\"color:#93A5D4\">Connecting to the network...</p></body></html>");
}

static void web_handle_captive(void)
{
    String loc = "http://" + AP_LOCAL_IP.toString() + "/";
    s_server.sendHeader("Location", loc);
    s_server.send(302, "text/html", "");
}

static void web_handle_forget(void)
{
    wm_forget_network();
    s_server.sendHeader("Location", "/");
    s_server.send(303, "text/html", "");
}

static void web_handle_rescan(void)
{
    restart_scan();
    s_server.sendHeader("Location", "/");
    s_server.send(302, "text/html", "");
}

/* ---------------- وضع نقطة الوصول ---------------- */

static void start_ap(void)
{
    if (s_ap_active) {
        return;
    }
    // A station still retrying a saved network can prevent an AP+STA scan.
    WiFi.setAutoReconnect(false);
    WiFi.mode(WIFI_OFF);
    WiFi.mode(WIFI_AP_STA);
    delay(50);
    /* اقرأ MAC الـ AP بعد تشغيل الراديو كي لا نحصل على SSID خاطئ مثل "0000" */
    uint8_t mac[6] = {0};
    WiFi.softAPmacAddress(mac);
    snprintf(s_ap_ssid, sizeof(s_ap_ssid), AP_PREFIX "%02X%02X", mac[4], mac[5]);

    WiFi.softAPConfig(AP_LOCAL_IP, AP_GATEWAY, AP_NETMASK);
    bool ap_ok = WiFi.softAP(s_ap_ssid, AP_PASSWORD);
    WiFi.setSleep(false);
    log_i("[wifi] softAP '%s' ok=%d ip=%s", s_ap_ssid, ap_ok, WiFi.softAPIP().toString().c_str());

    s_dns.start(53, "*", AP_LOCAL_IP);
    static bool routes_registered;
    if (!routes_registered) {
        s_server.on("/", HTTP_GET, web_handle_root);
        s_server.on("/save", HTTP_POST, web_handle_save);
        s_server.on("/forget", HTTP_POST, web_handle_forget);
        s_server.on("/rescan", HTTP_GET, web_handle_rescan);
        s_server.onNotFound(web_handle_captive);
        routes_registered = true;
    }
    s_server.begin();

    portal_opened_ms = millis();
    scan_count = 0;
    scan_state = ScanState::pending;
    s_ap_active = true;
    s_state = WM_STATE_AP_MODE;
}

static void stop_ap(void)
{
    if (!s_ap_active) {
        return;
    }
    s_server.close();
    s_dns.stop();
    if (scan_state == ScanState::running) esp_wifi_scan_stop();
    WiFi.scanDelete();
    WiFi.softAPdisconnect(true);
    s_ap_active = false;
}

/* ---------------- API عام ---------------- */

void wm_init(void)
{
    log_i("[wifi] init");
    char ssid[33], pass[65];
    if (load_credentials(ssid, sizeof(ssid), pass, sizeof(pass))) {
        log_i("[wifi] credentials found, connecting");
        start_connect(ssid, pass);
        return;
    }
    log_i("[wifi] no saved credentials");

    /* لا توجد بيانات محفوظة: جرب قيم secrets.h إن كانت حقيقية */
    bool real = (strcmp(WIFI_SSID, "YourSSID") != 0 && WIFI_SSID[0] != '\0');
    if (real) {
        save_credentials(WIFI_SSID, WIFI_PASS);
        start_connect(WIFI_SSID, WIFI_PASS);
    } else {
        start_ap();
    }
}

void wm_tick(void)
{
    switch (s_state) {
    case WM_STATE_CONNECTING:
        if (WiFi.status() == WL_CONNECTED) {
#ifdef PRAYER_PORTRAIT
            WiFi.setSleep(true);
#else
            WiFi.setSleep(false);
#endif
            s_state = WM_STATE_CONNECTED;
            Serial.printf("[wifi] connected: %s\n", WiFi.localIP().toString().c_str());
        } else if (millis() - s_connect_start >= CONNECT_TIMEOUT_MS) {
            Serial.println("[wifi] connect timeout - entering AP mode");
            start_ap();
        }
        break;

    case WM_STATE_CONNECTED:
        if (WiFi.status() != WL_CONNECTED) {
            Serial.println("[wifi] connection lost - retrying");
            start_connect(s_ssid, s_pass);
        }
        break;

    case WM_STATE_AP_MODE:
        update_scan();
        s_dns.processNextRequest();
        s_server.handleClient();
        if (s_pending_reconnect && millis() >= s_pending_reconnect) {
            s_pending_reconnect = 0;
            stop_ap();
            char ssid[33], pass[65];
            if (load_credentials(ssid, sizeof(ssid), pass, sizeof(pass))) {
                start_connect(ssid, pass);
            } else {
                start_ap();
            }
        }
        break;

    default:
        break;
    }
}

WmState wm_state(void)
{
    return s_state;
}

void wm_power_off(void)
{
    s_pending_reconnect = 0;
    stop_ap();
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
    s_state = WM_STATE_OFF;
}

bool wm_connected(void)
{
    return (WiFi.status() == WL_CONNECTED);
}

bool wm_has_saved(void)
{
    char ssid[33], pass[65];
    return load_credentials(ssid, sizeof(ssid), pass, sizeof(pass));
}

const char *wm_ssid(void)
{
    if (s_ssid[0]) {
        return s_ssid;
    }
    static char saved[33];
    char pass[65];
    if (load_credentials(saved, sizeof(saved), pass, sizeof(pass))) {
        return saved;
    }
    return "";
}

const char *wm_ap_ssid(void)
{
    return s_ap_ssid;
}

const char *wm_ap_password(void)
{
    return AP_PASSWORD;
}

IPAddress wm_ap_ip(void)
{
    return AP_LOCAL_IP;
}

bool wm_retry(void)
{
    if (s_state == WM_STATE_AP_MODE) {
        stop_ap();
    }
    char ssid[33], pass[65];
    if (!load_credentials(ssid, sizeof(ssid), pass, sizeof(pass))) {
        start_ap();
        return false;
    }
    start_connect(ssid, pass);
    return true;
}

void wm_disconnect(void)
{
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    start_ap();
}

void wm_forget_network(void)
{
    clear_credentials();
    s_pending_reconnect = 0;
    if (s_ap_active) {
        restart_scan();
    } else {
        WiFi.disconnect(true);
        WiFi.mode(WIFI_OFF);
        s_state = WM_STATE_OFF;
        start_ap();
    }
    Serial.println("[wifi] saved network cleared - scanning for new networks");
}
