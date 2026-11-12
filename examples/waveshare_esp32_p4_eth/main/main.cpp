#include <cstdlib>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ethernet.h"
#include "tcp_transport.h"

namespace {
constexpr char kTag[] = "slmp";
// Change these values to match your PLC and unused board address.
constexpr char kPlcIp[] = "192.168.250.100";
constexpr uint16_t kPlcPort = 1025;
constexpr auto kProfile = slmp::PlcProfile::IqR;
constexpr uint32_t kDAddress = 100;
} // namespace

extern "C" void app_main() {
    start_ethernet();
    TcpTransport transport;
    uint8_t tx[128]{}, rx[128]{};
    slmp::SlmpClient plc(transport, kProfile,
        slmp::TargetAddress{0x00, 0xFF, slmp::module_io::OwnStation, 0x00},
        tx, sizeof(tx), rx, sizeof(rx));
    if (plc.setTimeoutMs(1000) != slmp::Error::Ok) abort();
    for (;;) {
        if (!ethernet_ready()) {
            plc.close();
            wait_for_ethernet();
        }
        if (!plc.connected()) {
            ESP_LOGI(kTag, "Connecting to %s:%u", kPlcIp, static_cast<unsigned>(kPlcPort));
            if (!plc.connect(kPlcIp, kPlcPort)) {
                ESP_LOGW(kTag, "PLC connection failed; retry in 3 seconds");
                vTaskDelay(pdMS_TO_TICKS(3000));
                continue;
            }
            ESP_LOGI(kTag, "PLC connected");
        }
        uint16_t value = 0;
        const auto error = plc.readOneWord(slmp::dev::D(kProfile, slmp::dev::dec(kDAddress)), value);
        if (error == slmp::Error::Ok) {
            ESP_LOGI(kTag, "D%lu=%u", static_cast<unsigned long>(kDAddress), static_cast<unsigned>(value));
        } else {
            ESP_LOGW(kTag, "Read failed: %s, end code=0x%04X", slmp::errorString(error),
                     static_cast<unsigned>(plc.lastEndCode()));
            plc.close();
        }
        vTaskDelay(pdMS_TO_TICKS(error == slmp::Error::Ok ? 1000 : 3000));
    }
}
