/* What tests/small_test's suites take of the board here, before
   common/catch_runner.cpp runs them: their files, their directory's data, on
   the FAT partition "storage", which a path relative to the suite's directory
   is taken to, as ESP-IDF has no working directory. */
#include "catch_runner.h"

#include <cstdio>
#include <cstring>

#include <esp_vfs_fat.h>

extern "C" {
#include "board.h"
}

/* Where the partition is mounted. */
#define MOUNT "/fs"

/* fopen() itself, which the link wraps. */
extern "C" FILE* __real_fopen(const char* path, const char* mode);

/* A relative path is the suite's directory's, which is the partition's. */
extern "C" FILE* __wrap_fopen(const char* path, const char* mode)
{
    if (path[0] == '/') {
        return __real_fopen(path, mode);
    }
    if (std::strncmp(path, "./", 2) == 0) {
        path += 2;
    }
    char full[256];
    if ((size_t)std::snprintf(full, sizeof(full), MOUNT "/%s", path) >= sizeof(full)) {
        return NULL;
    }
    return __real_fopen(full, mode);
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
    if (esp_vfs_fat_spiflash_mount_rw_wl(MOUNT, "storage", &config, &wl) != ESP_OK) {
        board_fatal("failed to mount the partition");
    }
}
