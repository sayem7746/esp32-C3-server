#pragma once

#include <Preferences.h>
#include <WiFi.h>

namespace WifiStore {

inline Preferences &prefs() {
  static Preferences p;
  static bool begun = false;
  if (!begun) {
    p.begin("wifi_store", false);
    begun = true;
  }
  return p;
}

inline bool hasCredentials() {
  return prefs().getBool("valid", false) &&
         prefs().getString("ssid", "").length() > 0;
}

inline void save(const String &ssid, const String &password) {
  prefs().putString("ssid", ssid);
  prefs().putString("pass", password);
  prefs().putBool("valid", true);
}

inline void clear() {
  prefs().clear();
}

inline String ssid() {
  return prefs().getString("ssid", "");
}

inline String password() {
  return prefs().getString("pass", "");
}

inline bool connect(uint32_t timeoutMs = 15000) {
  if (!hasCredentials()) {
    return false;
  }

  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid().c_str(), password().c_str());

  const uint32_t started = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - started < timeoutMs) {
    delay(250);
  }
  return WiFi.status() == WL_CONNECTED;
}

}  // namespace WifiStore
