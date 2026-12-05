// Entscheidungsregeln für ein robustes WLAN in Mesh-Netzen – ohne Arduino-/ESP32-Abhängigkeiten,
// damit sie auf dem PC getestet werden können (siehe test/host/).
//
// Hintergrund: In einem Mesh-WLAN (z. B. Router + Repeater mit gleichem Netznamen) verbindet sich
// der ESP32 nicht automatisch mit dem nächstgelegenen Zugangspunkt. Einmal verbunden, bleibt er
// auch bei schlechtem Signal dort, bis die Verbindung abreißt. Diese Datei enthält die Regeln,
// nach denen die Firmware
//   - prüft, ob ein besserer Zugangspunkt in Reichweite ist („Roaming light“),
//   - nach gescheiterten Verbindungsversuchen nur selten in den eigenen Access-Point-Modus geht und
//   - sich nach längerer Zeit ohne Verbindung selbst neu startet.
//
// Alle Zeiten sind Millisekunden aus millis(), als uint32_t wie auf dem ESP32 (auch auf dem PC,
// wo unsigned long 64 Bit hat). Die Differenzen stimmen dadurch auch über den Überlauf von
// millis() (nach ca. 49 Tagen) hinweg.

#ifndef _WIFI_LOGIC_H_
#define _WIFI_LOGIC_H_

#include <stdint.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Roaming: besseren Zugangspunkt suchen
// ---------------------------------------------------------------------------

// Soll jetzt nach einem besseren Zugangspunkt gesucht werden?
// Nur wenn das Gerät verbunden ist, das Signal schwächer als weak_rssi ist (z. B. -67 dBm)
// und die letzte Suche mindestens interval_ms zurückliegt. Bei gutem Signal wird nie gesucht,
// denn jede Suche unterbricht kurz den Datenverkehr.
inline bool roam_scan_due(bool connected, int rssi, int weak_rssi,
                          uint32_t now_ms, uint32_t last_scan_ms, uint32_t interval_ms) {
  if (!connected)
    return false;
  if (rssi >= weak_rssi)
    return false;
  return (now_ms - last_scan_ms) >= interval_ms;
}

// Ein in der Suche gefundener Zugangspunkt.
struct RoamCandidate {
  bool same_ssid;      // gleicher WLAN-Name wie die aktuelle Verbindung?
  int rssi;            // Signalstärke in dBm (z. B. -45 = gut, -75 = schwach)
  uint8_t bssid[6];    // Hardware-Adresse des Zugangspunkts
  int channel;         // Funkkanal
};

// Sucht den Zugangspunkt, zu dem sich ein Wechsel lohnt.
// Kandidat ist nur, wer den gleichen WLAN-Namen hat, nicht der aktuelle Zugangspunkt ist und
// mindestens min_gain_db stärker empfangen wird (z. B. 10 dB). Der Abstand verhindert ständiges
// Hin- und Herspringen zwischen zwei ähnlich guten Zugangspunkten.
// Rückgabe: Index des stärksten geeigneten Kandidaten oder -1, wenn sich kein Wechsel lohnt.
inline int roam_pick_candidate(const RoamCandidate *list, int count,
                               const uint8_t current_bssid[6], int current_rssi, int min_gain_db) {
  int best = -1;
  for (int i = 0; i < count; i++) {
    const RoamCandidate &c = list[i];
    if (!c.same_ssid)
      continue;
    if (memcmp(c.bssid, current_bssid, 6) == 0)
      continue;
    if (c.rssi < current_rssi + min_gain_db)
      continue;
    if (best < 0 || c.rssi > list[best].rssi)
      best = i;
  }
  return best;
}

// ---------------------------------------------------------------------------
// Verhalten nach gescheiterten Verbindungsversuchen
// ---------------------------------------------------------------------------

// Soll nach dem failures-ten gescheiterten Verbindungsversuch (Zählung ab 1) der eigene
// Access Point geöffnet werden?
// Der eigene Access Point wird gebraucht, um z. B. nach einer Änderung des WLAN-Passworts neue
// Zugangsdaten einzutragen. Solange er offen ist, versucht das Gerät aber nicht, ins Heim-WLAN
// zu kommen. Deshalb nur bei jedem every-ten Fehlversuch (z. B. jedem 5.). every = 0 bedeutet:
// nie, every = 1: nach jedem Fehlversuch (Verhalten der Bibliothek IotWebConf ohne diese Regel).
inline bool wifi_ap_fallback_due(unsigned int failures, unsigned int every) {
  if (every == 0 || failures == 0)
    return false;
  return (failures % every) == 0;
}

// ---------------------------------------------------------------------------
// Selbstheilung: Neustart nach längerer Zeit ohne Verbindung
// ---------------------------------------------------------------------------

// Merkt sich, seit wann das Gerät keine Verbindung hat, und meldet, wann ein Neustart fällig ist.
// online:        Verbindung besteht (je nach Konfiguration MQTT oder nur WLAN)
// offline_since: Zustand, wird von der Funktion gepflegt (0 = zuletzt online)
// limit_ms:      erlaubte Dauer ohne Verbindung, 0 = Selbstheilung aus
// Rückgabe: true, wenn das Gerät seit mindestens limit_ms ununterbrochen offline ist.
inline bool offline_restart_due(bool online, uint32_t now_ms, uint32_t *offline_since,
                                uint32_t limit_ms) {
  if (online || limit_ms == 0) {
    *offline_since = 0;
    return false;
  }
  if (*offline_since == 0) {
    // Beginn der Offline-Phase merken. 0 ist als „online“ reserviert, daher notfalls 1.
    *offline_since = now_ms ? now_ms : 1;
    return false;
  }
  return (now_ms - *offline_since) >= limit_ms;
}

#endif // _WIFI_LOGIC_H_
