#include <stdlib.h>
#include <stdbool.h>
#include "esp_eth.h"
#include "esp_event.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
#include "esp_eth_phy_ip101.h"
#endif
#include "ethernet.h"

static const char kTag[] = "slmp";
#define kReady BIT0
static EventGroupHandle_t network;
static const char kLocalIp[] = "192.168.250.201";
static const char kNetmask[] = "255.255.255.0";
static const char kGateway[] = "192.168.250.1";

static void networkEvent(void* arg, esp_event_base_t base, int32_t id, void* data) {
    (void)arg;
    if (base == IP_EVENT && id == IP_EVENT_ETH_GOT_IP) {
        ip_event_got_ip_t* event = (ip_event_got_ip_t*)data;
        ESP_LOGI(kTag, "Ethernet ready: " IPSTR, IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(network, kReady);
    } else if (base == ETH_EVENT && (id == ETHERNET_EVENT_DISCONNECTED || id == ETHERNET_EVENT_STOP)) {
        xEventGroupClearBits(network, kReady);
        ESP_LOGW(kTag, "Ethernet link lost");
    }
}

void start_ethernet(void) {
    network = xEventGroupCreate();
    if (!network) abort();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_config_t net_config = ESP_NETIF_DEFAULT_ETH();
    esp_netif_t* netif = esp_netif_new(&net_config);
    if (!netif) abort();
    ESP_ERROR_CHECK(esp_netif_dhcpc_stop(netif));
    esp_netif_ip_info_t ip = {0};
    ESP_ERROR_CHECK(esp_netif_str_to_ip4(kLocalIp, &ip.ip));
    ESP_ERROR_CHECK(esp_netif_str_to_ip4(kNetmask, &ip.netmask));
    ESP_ERROR_CHECK(esp_netif_str_to_ip4(kGateway, &ip.gw));
    ESP_ERROR_CHECK(esp_netif_set_ip_info(netif, &ip));

    eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
    eth_esp32_emac_config_t emac_config = ETH_ESP32_EMAC_DEFAULT_CONFIG();
    emac_config.smi_gpio.mdc_num = 31;
    emac_config.smi_gpio.mdio_num = 52;
    eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
    phy_config.phy_addr = -1; // Detect the onboard PHY address.
    phy_config.reset_gpio_num = 51;
    esp_eth_mac_t* mac = esp_eth_mac_new_esp32(&emac_config, &mac_config);
    esp_eth_phy_t* phy = esp_eth_phy_new_ip101(&phy_config);
    if (!mac || !phy) abort();
    esp_eth_config_t eth_config = ETH_DEFAULT_CONFIG(mac, phy);
    esp_eth_handle_t handle = NULL;
    ESP_ERROR_CHECK(esp_eth_driver_install(&eth_config, &handle));
    esp_eth_netif_glue_handle_t glue = esp_eth_new_netif_glue(handle);
    if (!glue) abort();
    ESP_ERROR_CHECK(esp_netif_attach(netif, glue));
    ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, networkEvent, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, networkEvent, NULL));
    ESP_ERROR_CHECK(esp_eth_start(handle));
}

bool ethernet_ready(void) {
    return (xEventGroupGetBits(network) & kReady) != 0;
}
void wait_for_ethernet(void) {
    xEventGroupWaitBits(network, kReady, pdFALSE, pdTRUE, portMAX_DELAY);
}
