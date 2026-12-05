// Tests für die WLAN-Entscheidungsregeln in duogeiger/wifi_logic.h.
#include "minitest.h"
#include "wifi_logic.h"

// --- roam_scan_due ----------------------------------------------------------

TEST(roam_scan_not_when_disconnected) {
    CHECK(!roam_scan_due(false, -80, -67, 1000000, 0, 600000));
}

TEST(roam_scan_not_with_good_signal) {
    CHECK(!roam_scan_due(true, -67, -67, 1000000, 0, 600000));  // genau an der Grenze: gut genug
    CHECK(!roam_scan_due(true, -45, -67, 1000000, 0, 600000));
}

TEST(roam_scan_with_weak_signal_after_interval) {
    CHECK(roam_scan_due(true, -68, -67, 600000, 0, 600000));
    CHECK(!roam_scan_due(true, -68, -67, 599999, 0, 600000));
}

TEST(roam_scan_interval_survives_millis_overflow) {
    uint32_t last = 0xFFFFFFFFUL - 1000;  // kurz vor dem Überlauf
    CHECK(!roam_scan_due(true, -75, -67, 5000, last, 600000));      // erst 6 s vergangen
    CHECK(roam_scan_due(true, -75, -67, 600000, last, 600000));     // gut 10 min vergangen
}

// --- roam_pick_candidate ----------------------------------------------------

static const uint8_t CUR[6]  = {0x02, 0, 0, 0, 0, 0x01};
static const uint8_t NEAR[6] = {0x02, 0, 0, 0, 0, 0x02};
static const uint8_t FAR[6]  = {0x02, 0, 0, 0, 0, 0x03};
static const uint8_t OTHER[6] = {0x02, 0, 0, 0, 0, 0x04};

static RoamCandidate cand(bool same_ssid, int rssi, const uint8_t *bssid, int channel) {
    RoamCandidate c;
    c.same_ssid = same_ssid;
    c.rssi = rssi;
    memcpy(c.bssid, bssid, 6);
    c.channel = channel;
    return c;
}

TEST(roam_pick_prefers_strongest_same_ssid) {
    RoamCandidate list[] = {
        cand(true, -74, CUR, 1),     // aktueller Zugangspunkt
        cand(true, -60, FAR, 1),
        cand(true, -42, NEAR, 1),
    };
    CHECK_EQ(roam_pick_candidate(list, 3, CUR, -74, 10), 2);
}

TEST(roam_pick_ignores_current_access_point) {
    RoamCandidate list[] = { cand(true, -40, CUR, 1) };  // aktueller AP erscheint stärker in der Suche
    CHECK_EQ(roam_pick_candidate(list, 1, CUR, -74, 10), -1);
}

TEST(roam_pick_ignores_other_network_names) {
    RoamCandidate list[] = { cand(false, -30, OTHER, 6) };
    CHECK_EQ(roam_pick_candidate(list, 1, CUR, -74, 10), -1);
}

TEST(roam_pick_requires_minimum_gain) {
    RoamCandidate list[] = { cand(true, -65, NEAR, 1) };
    CHECK_EQ(roam_pick_candidate(list, 1, CUR, -74, 10), -1);   // nur 9 dB besser
    list[0].rssi = -64;
    CHECK_EQ(roam_pick_candidate(list, 1, CUR, -74, 10), 0);    // genau 10 dB besser
}

TEST(roam_pick_strongest_before_connecting) {
    // Vor dem Verbinden: keine aktuelle Verbindung (Adresse 0, -127 dBm), Mindestgewinn 0
    static const uint8_t NONE[6] = {0, 0, 0, 0, 0, 0};
    RoamCandidate list[] = {
        cand(true, -74, FAR, 1),
        cand(false, -30, OTHER, 6),  // stärker, aber anderes Netz
        cand(true, -39, NEAR, 1),
    };
    CHECK_EQ(roam_pick_candidate(list, 3, NONE, -127, 0), 2);
}

TEST(roam_pick_empty_list) {
    CHECK_EQ(roam_pick_candidate(nullptr, 0, CUR, -74, 10), -1);
}

// --- wifi_ap_fallback_due ---------------------------------------------------

TEST(ap_fallback_only_every_nth_failure) {
    CHECK(!wifi_ap_fallback_due(1, 5));
    CHECK(!wifi_ap_fallback_due(4, 5));
    CHECK(wifi_ap_fallback_due(5, 5));
    CHECK(!wifi_ap_fallback_due(6, 5));
    CHECK(wifi_ap_fallback_due(10, 5));
}

TEST(ap_fallback_never_and_always) {
    CHECK(!wifi_ap_fallback_due(5, 0));   // 0 = nie
    CHECK(wifi_ap_fallback_due(1, 1));    // 1 = nach jedem Fehlversuch
    CHECK(!wifi_ap_fallback_due(0, 1));   // noch kein Fehlversuch
}

// --- offline_restart_due ----------------------------------------------------

TEST(offline_restart_after_limit) {
    uint32_t since = 0;
    CHECK(!offline_restart_due(false, 1000, &since, 1800000));            // Offline-Phase beginnt
    CHECK_EQ(since, (uint32_t)1000);
    CHECK(!offline_restart_due(false, 1000 + 1799999, &since, 1800000));
    CHECK(offline_restart_due(false, 1000 + 1800000, &since, 1800000));
}

TEST(offline_restart_reset_when_online_again) {
    uint32_t since = 0;
    offline_restart_due(false, 1000, &since, 1800000);
    CHECK(!offline_restart_due(true, 900000, &since, 1800000));           // kurz wieder online
    CHECK_EQ(since, (uint32_t)0);
    CHECK(!offline_restart_due(false, 1000000, &since, 1800000));         // neue Offline-Phase
    CHECK(!offline_restart_due(false, 1801000, &since, 1800000));         // zählt ab 1000000
    CHECK(offline_restart_due(false, 2800000, &since, 1800000));
}

TEST(offline_restart_disabled_with_zero_limit) {
    uint32_t since = 0;
    CHECK(!offline_restart_due(false, 1000, &since, 0));
    CHECK(!offline_restart_due(false, 99999999, &since, 0));
}

TEST(offline_restart_start_at_millis_zero) {
    uint32_t since = 0;
    CHECK(!offline_restart_due(false, 0, &since, 1000));   // Beginn bei millis() == 0
    CHECK(since != 0);                                    // trotzdem als „offline“ gemerkt
    CHECK(offline_restart_due(false, 1001, &since, 1000));
}

TEST(offline_restart_survives_millis_overflow) {
    uint32_t since = 0;
    uint32_t start = 0xFFFFFFFFUL - 1000;
    offline_restart_due(false, start, &since, 1800000);
    CHECK(!offline_restart_due(false, 5000, &since, 1800000));
    CHECK(offline_restart_due(false, 1800000, &since, 1800000));
}
