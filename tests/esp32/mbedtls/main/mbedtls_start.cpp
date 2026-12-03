/* What tests/small_test/tls_over_socket's suite takes of the board here,
   before common/catch_runner.cpp runs it: the network, the Ethernet ESP-IDF's
   protocol_examples_common brings up, as the ESP32 sample's, over which
   tls_test_remote.cpp reaches tls_test_helper on the host, at the address
   EBISU_TEST_HELPER gives; the system's time of day, TIME, at which mbedTLS
   checks the certificates' dates without a clock, as the system's clock does
   with one; and the FAT partition "storage", for the file of CA certificates
   the suite writes, at EBISU_TEST_FILES_DIR. */
#include "catch_runner.h"

#include <cstdlib>
#include <cstring>
#include <sys/time.h>

#include <esp_event.h>
#include <esp_netif.h>
#include <esp_vfs_fat.h>
#include <nvs_flash.h>
#include <protocol_examples_common.h>

extern "C" {
#include "board.h"
}

void esp32_suite_start(void)
{
    const esp_vfs_fat_mount_config_t config = {
        .format_if_mount_failed = false,
        .max_files = 4,
        .allocation_unit_size = 0,
        .disk_status_check_enable = false,
        .use_one_fat = false,
    };
    wl_handle_t wl = WL_INVALID_HANDLE;
    if (esp_vfs_fat_spiflash_mount_rw_wl(EBISU_TEST_FILES_DIR, "storage", &config, &wl) !=
            ESP_OK) {
        board_fatal("failed to mount the partition");
    }
    if (nvs_flash_init() != ESP_OK || esp_netif_init() != ESP_OK ||
            esp_event_loop_create_default() != ESP_OK || example_connect() != ESP_OK) {
        board_fatal("failed to bring the network up");
    }
}

void esp32_suite_input(const char* name, const char* value)
{
    if (std::strcmp(name, "TIME") == 0) {
        struct timeval now = {};
        now.tv_sec = (time_t)std::strtoll(value, NULL, 10);
        if (settimeofday(&now, NULL) != 0) {
            board_fatal("failed to set the time of day");
        }
    } else if (std::strcmp(name, "EBISU_TEST_HELPER") == 0) {
        if (setenv(name, value, 1) != 0) {
            board_fatal("failed to set EBISU_TEST_HELPER");
        }
    }
}
