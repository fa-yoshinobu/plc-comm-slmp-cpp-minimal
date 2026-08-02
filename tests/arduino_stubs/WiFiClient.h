#ifndef SLMP_TEST_WIFI_CLIENT_H
#define SLMP_TEST_WIFI_CLIENT_H

#include "Client.h"

class WiFiClient : public Client {
  public:
    int connect(IPAddress, uint16_t) override { return 1; }
    int connect(const char*, uint16_t) override { return 1; }
    void stop() override {}
    uint8_t connected() override { return 1U; }
    size_t write(const uint8_t*, size_t length) override { return length; }
    int availableForWrite() override { return 1024; }
    int read(uint8_t*, size_t) override { return 0; }
    int available() override { return 0; }
    int fd() const { return 1; }
    int setSocketOption(int, int, const void*, size_t) { return 0; }
};

#endif
