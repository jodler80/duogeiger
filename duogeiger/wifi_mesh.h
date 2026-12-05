// Robustes WLAN für Mesh-Netze (mehrere Zugangspunkte mit gleichem Netznamen).
//
// Was dieses Modul tut:
//   1. Beim Verbinden alle Kanäle absuchen und den Zugangspunkt mit dem stärksten Signal wählen
//      (Standard des ESP32 ist: den ersten passenden nehmen, egal wie schwach).
//   2. „Roaming light“: Bei schwachem Signal regelmäßig im Hintergrund suchen und, wenn ein
//      deutlich besserer Zugangspunkt mit gleichem Netznamen da ist, gezielt dorthin wechseln.
//      Nötig, weil der ESP32 die Lenkung durch das Mesh (802.11k/v) mit dem verwendeten
//      Arduino-Core nicht unterstützt.
//   3. Nach gescheiterten Verbindungsversuchen nur bei jedem n-ten Mal den eigenen Access Point
//      öffnen, sonst sofort erneut versuchen.
//   4. Selbstheilung: Neustart, wenn das Gerät zu lange keine Verbindung hatte.
//
// Die Entscheidungsregeln stehen in wifi_logic.h und sind auf dem PC getestet.
// Alle Grenzwerte lassen sich in userdefines.h überschreiben (siehe userdefines-example.h).

#ifndef _WIFI_MESH_H_
#define _WIFI_MESH_H_

#include <IotWebConf.h>

// Startet die Verbindung zum Heim-WLAN. Wird von IotWebConf vor jedem Verbindungsversuch
// aufgerufen (siehe setWifiConnectionHandler in duogeiger.cpp).
void wifi_mesh_begin(const char *ssid, const char *password);

// Wird von IotWebConf aufgerufen, wenn ein Verbindungsversuch gescheitert ist.
// Rückgabe: Zugangsdaten für den nächsten Versuch oder nullptr = eigenen Access Point öffnen.
iotwebconf::WifiAuthInfo *wifi_mesh_connection_failed();

// Setzt den Fehlversuchszähler zurück; aufrufen, sobald eine Verbindung steht.
void wifi_mesh_connected();

// In jedem loop()-Durchlauf aufrufen: Roaming-Suche und Selbstheilung.
// wifi_status: Rückgabe von update_wifi_status(); mqtt_enabled: MQTT ist konfiguriert.
void poll_wifi_mesh(int wifi_status, bool mqtt_enabled);

#endif // _WIFI_MESH_H_
