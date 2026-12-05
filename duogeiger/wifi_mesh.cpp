// Robustes WLAN für Mesh-Netze – Erklärung des Ablaufs in wifi_mesh.h.

#include <Arduino.h>
#include <WiFi.h>

#include "userdefines.h"
#include "log.h"
#include "display.h"
#include "diag.h"
#include "webconf.h"
#include "transmission.h"
#include "wifi_logic.h"
#include "wifi_mesh.h"

// ---------------------------------------------------------------------------
// Einstellungen (in userdefines.h überschreibbar)
// ---------------------------------------------------------------------------

// Unterhalb dieser Signalstärke [dBm] sucht das Gerät nach einem besseren Zugangspunkt.
// Orientierung: -40 bis -60 sehr gut, -60 bis -67 gut, unter -70 wird es unzuverlässig.
#ifndef WIFI_ROAM_WEAK_RSSI
#define WIFI_ROAM_WEAK_RSSI -67
#endif
// So viel stärker [dB] muss ein anderer Zugangspunkt sein, damit sich ein Wechsel lohnt.
#ifndef WIFI_ROAM_MIN_GAIN_DB
#define WIFI_ROAM_MIN_GAIN_DB 10
#endif
// Abstand zwischen zwei Suchen bei schwachem Signal [ms]. Die erste Suche frühestens so lange
// nach dem Verbinden. 0 = Roaming aus.
#ifndef WIFI_ROAM_INTERVAL_MS
#define WIFI_ROAM_INTERVAL_MS (10UL * 60 * 1000)
#endif
// Nach jedem wievielten gescheiterten Verbindungsversuch der eigene Access Point geöffnet wird
// (bei 120 s pro Versuch also etwa alle 10 min). 0 = nie, 1 = nach jedem Fehlversuch.
#ifndef WIFI_AP_FALLBACK_EVERY
#define WIFI_AP_FALLBACK_EVERY 5
#endif
// Neustart, wenn so lange ununterbrochen keine Verbindung bestand [ms]. Ist MQTT eingerichtet,
// zählt die MQTT-Verbindung, sonst die WLAN-Verbindung. 0 = Selbstheilung aus.
// Hinweis: Ein Neustart leert den Messwert-Puffer im RAM. Eine Konfiguration über den eigenen
// Access Point muss innerhalb dieser Zeit abgeschlossen sein.
#ifndef WIFI_OFFLINE_RESTART_MS
#define WIFI_OFFLINE_RESTART_MS (30UL * 60 * 1000)
#endif

// ---------------------------------------------------------------------------
// Zustand
// ---------------------------------------------------------------------------

// Zugangspunkt, zu dem beim nächsten Verbindungsversuch gezielt gewechselt werden soll.
// Gilt nur für genau einen Versuch; danach wird wieder normal (stärkster Zugangspunkt) gesucht.
// So bleibt das Gerät nicht an einem Zugangspunkt hängen, der z. B. seinen Kanal gewechselt hat.
static struct {
  bool valid;
  uint8_t bssid[6];
  int channel;
} roam_target = {false, {0}, 0};

static unsigned int failed_attempts = 0;  // gescheiterte Verbindungsversuche in Folge
static unsigned long connected_since = 0; // millis() beim letzten erfolgreichen Verbinden
static unsigned long last_roam_scan = 0;  // millis() der letzten Roaming-Suche
static bool roam_scan_running = false;

// Wie oft die Selbstheilung den Verbindungszustand prüft [ms]. Bewusst selten, damit der
// WLAN-Treiber im laufenden Betrieb so wenig wie möglich angesprochen wird.
#define OFFLINE_CHECK_INTERVAL_MS 10000UL

// Hardware-Adresse als Text, z. B. "AA:BB:CC:DD:EE:FF" (nur für das Log).
static String bssid_to_string(const uint8_t *bssid) {
  char buf[18];
  snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X",
           bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5]);
  return String(buf);
}

// Überträgt ein fertiges Suchergebnis in die hardwareunabhängige Form (für wifi_logic.h)
// und gibt den Speicher der Suche frei. Rückgabe: Anzahl der Einträge in list.
static int collect_candidates(int found, const String &ssid, RoamCandidate *list, int max_count) {
  int count = 0;
  for (int i = 0; i < found && count < max_count; i++) {
    RoamCandidate &c = list[count++];
    c.same_ssid = (WiFi.SSID(i) == ssid);
    c.rssi = WiFi.RSSI(i);
    memcpy(c.bssid, WiFi.BSSID(i), 6);
    c.channel = WiFi.channel(i);
  }
  WiFi.scanDelete();
  return count;
}

// ---------------------------------------------------------------------------
// Verbindungsaufbau
// ---------------------------------------------------------------------------

void wifi_mesh_begin(const char *ssid, const char *password) {
  // Vorgemerkter Wechsel aus dem Roaming: gezielt diesen Zugangspunkt anwählen.
  if (roam_target.valid) {
    log(INFO, "WiFi: switching to stronger access point %s (channel %d)",
        bssid_to_string(roam_target.bssid).c_str(), roam_target.channel);
    WiFi.begin(ssid, password, roam_target.channel, roam_target.bssid);
    roam_target.valid = false;  // nur dieser eine Versuch geht gezielt dorthin
    return;
  }

  // Sonst: einmal alle Kanäle absuchen (dauert 1–2 s) und den Zugangspunkt mit dem stärksten
  // Signal wählen. Der ESP32 nähme von sich aus den ersten passenden – in einem Mesh oft einen
  // weit entfernten.
  // Bewusst als eigener Scan statt über WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN): So betrifft
  // die Auswahl nur diesen einen Verbindungsversuch, und im WLAN-Treiber bleibt keine
  // geänderte Einstellung für die laufende Verbindung zurück.
  const int max_candidates = 20;
  RoamCandidate list[max_candidates];
  int found = WiFi.scanNetworks(false, false, false, 120);  // blockierend, 120 ms je Kanal
  int count = (found > 0) ? collect_candidates(found, String(ssid), list, max_candidates) : 0;
  const uint8_t none[6] = {0, 0, 0, 0, 0, 0};
  // „Aktuelles“ Signal -127 dBm und Mindestgewinn 0: liefert einfach den stärksten passenden Eintrag.
  int best = roam_pick_candidate(list, count, none, -127, 0);
  if (best >= 0) {
    log(INFO, "WiFi: connecting to strongest access point %s (channel %d, %d dBm)",
        bssid_to_string(list[best].bssid).c_str(), list[best].channel, list[best].rssi);
    WiFi.begin(ssid, password, list[best].channel, list[best].bssid);
  } else {
    // Netz in der Suche nicht gesehen (z. B. versteckter Netzname): normal verbinden.
    log(INFO, "WiFi: network not found in scan, connecting without preference");
    WiFi.begin(ssid, password);
  }
}

iotwebconf::WifiAuthInfo *wifi_mesh_connection_failed() {
  static iotwebconf::WifiAuthInfo auth;
  failed_attempts++;
  if (wifi_ap_fallback_due(failed_attempts, WIFI_AP_FALLBACK_EVERY)) {
    log(WARNING, "WiFi: %u failed attempts, opening own access point for configuration", failed_attempts);
    return nullptr;  // IotWebConf öffnet den eigenen Access Point und versucht es danach erneut
  }
  log(WARNING, "WiFi: connection attempt %u failed, trying again", failed_attempts);
  auth = iotWebConf.getWifiAuthInfo();  // gleiche Zugangsdaten noch einmal
  return &auth;
}

void wifi_mesh_connected() {
  failed_attempts = 0;
  connected_since = millis();
  last_roam_scan = connected_since;  // erste Roaming-Suche frühestens ein Intervall später
}

// ---------------------------------------------------------------------------
// Roaming light
// ---------------------------------------------------------------------------

// Startet bei Bedarf eine Suche im Hintergrund und wertet sie aus, sobald sie fertig ist.
// Die Suche läuft asynchron (blockiert loop() nicht); die Verbindung bleibt währenddessen bestehen.
static void poll_roaming(bool connected) {
  if (WIFI_ROAM_INTERVAL_MS == 0)
    return;

  if (roam_scan_running) {
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING)
      return;
    roam_scan_running = false;
    if (n < 0 || !connected) {  // Suche gescheitert oder Verbindung inzwischen weg
      WiFi.scanDelete();
      return;
    }

    // Ergebnis in die hardwareunabhängige Form bringen und den besten Kandidaten bestimmen.
    const int max_candidates = 20;
    RoamCandidate list[max_candidates];
    int count = collect_candidates(n, WiFi.SSID(), list, max_candidates);

    uint8_t current_bssid[6];
    memcpy(current_bssid, WiFi.BSSID(), 6);
    int current_rssi = WiFi.RSSI();
    int best = roam_pick_candidate(list, count, current_bssid, current_rssi, WIFI_ROAM_MIN_GAIN_DB);
    if (best < 0) {
      log(INFO, "WiFi roaming: no better access point found (current %d dBm)", current_rssi);
      return;
    }

    // Wechsel vorbereiten und die Verbindung trennen. IotWebConf bemerkt die Trennung im
    // nächsten Durchlauf und ruft wifi_mesh_begin() auf, das dann gezielt den neuen
    // Zugangspunkt anwählt.
    log(INFO, "WiFi roaming: %s with %d dBm is better than current %s with %d dBm",
        bssid_to_string(list[best].bssid).c_str(), list[best].rssi,
        bssid_to_string(current_bssid).c_str(), current_rssi);
    memcpy(roam_target.bssid, list[best].bssid, 6);
    roam_target.channel = list[best].channel;
    roam_target.valid = true;
    diag_wifi_roamed();
    WiFi.disconnect();
    return;
  }

  // Die Signalstärke nur einmal pro Intervall abfragen, nicht in jedem loop()-Durchlauf
  // (den WLAN-Treiber im Betrieb möglichst in Ruhe lassen).
  unsigned long now = millis();
  if (!connected || (now - last_roam_scan) < WIFI_ROAM_INTERVAL_MS)
    return;
  int rssi = WiFi.RSSI();
  if (!roam_scan_due(connected, rssi, WIFI_ROAM_WEAK_RSSI, now, last_roam_scan, WIFI_ROAM_INTERVAL_MS)) {
    last_roam_scan = now;  // Signal gut genug: erst nach dem nächsten Intervall wieder prüfen
    return;
  }
  last_roam_scan = now;
  log(INFO, "WiFi roaming: weak signal (%d dBm), searching for a better access point", rssi);
  // asynchron, versteckte Netze ignorieren, aktive Suche, 120 ms je Kanal
  if (WiFi.scanNetworks(true, false, false, 120) == WIFI_SCAN_RUNNING)
    roam_scan_running = true;
}

// ---------------------------------------------------------------------------
// Selbstheilung
// ---------------------------------------------------------------------------

static void poll_offline_restart(bool connected, bool mqtt_enabled) {
  static uint32_t offline_since = 0;
  static unsigned long last_check = 0;
  if (millis() - last_check < OFFLINE_CHECK_INTERVAL_MS)
    return;
  last_check = millis();

  // Ohne eingerichtetes WLAN (z. B. reiner LoRa- oder BLE-Betrieb) gibt es nichts zu heilen.
  bool wifi_configured = (iotWebConf.getState() != iotwebconf::NotConfigured);
  bool online = !wifi_configured || (mqtt_enabled ? is_mqtt_connected() : connected);

  if (offline_restart_due(online, millis(), &offline_since, WIFI_OFFLINE_RESTART_MS)) {
    char reason[48];
    snprintf(reason, sizeof(reason), "%s %lu min offline", mqtt_enabled ? "MQTT" : "WLAN",
             (unsigned long)(WIFI_OFFLINE_RESTART_MS / 60000));
    diag_restart(reason);  // speichert den Grund (erscheint nach dem Neustart als restart_reason)
  }
}

void poll_wifi_mesh(int wifi_status, bool mqtt_enabled) {
  bool connected = (wifi_status == ST_WIFI_CONNECTED);
  poll_roaming(connected);
  poll_offline_restart(connected, mqtt_enabled);
}
