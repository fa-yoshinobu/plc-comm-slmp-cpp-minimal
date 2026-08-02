#ifndef SLMP_TEST_WIFI_H
#define SLMP_TEST_WIFI_H

#include "Arduino.h"
#include "WiFiClient.h"

constexpr int WL_CONNECTED = 3;

class WiFiClass {
  public:
    void begin(const char*, const char*) {}
    int status() const { return WL_CONNECTED; }
};

inline WiFiClass WiFi;

#endif
