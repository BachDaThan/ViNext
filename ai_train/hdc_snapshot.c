#define _POSIX_C_SOURCE 200809L
#include "hdc_memory.h"
#include "../security/security.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void put(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (i * 8));
}
static uint32_t get(const uint8_t *p) {
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= (uint32_t)p[i] << (i * 8);
    return value;
}
static uint32_t crc(const uint8_t *p, size_t size) {
    uint32_t v = UINT32_MAX;
    for (size_t j = 0; j < size; ++j) {
        v ^= p[j];
        for (unsigned i = 0; i < 8; ++i) v = (v >> 1) ^ (0xedb88320u & (0u - (v & 1u)));
    }
    return ~v;
}
static int valid_kind(uint8_t kind) { return kind == HDC_SNAPSHOT_SOPH || kind == HDC_SNAPSHOT_CATOMS; }
size_t hdcmem_snapshot_seal(uint8_t *p, size_t capacity, uint8_t kind, uint32_t generation, uint16_t size) {
    size_t body = HDC_SNAPSHOT_HEADER + (size_t)size, total = HDC_SNAPSHOT_OVERHEAD + (size_t)size;
    if (!p || !valid_kind(kind) || !size || total > HDC_SNAPSHOT_LIMIT || total > capacity) return 0;
    memcpy(p, "HFS1", 4);
    put(p + 4, kind);
    put(p + 8, generation);
    put(p + 12, size);
    sha3_256(p, body, p + body);
    put(p + total - 4, crc(p, total - 4));
    return total;
}
int hdcmem_snapshot_open(const uint8_t *p, size_t size, hdcmem_snapshot_t *out) {
    if (!p || !out || size <= HDC_SNAPSHOT_OVERHEAD || size > HDC_SNAPSHOT_LIMIT ||
        memcmp(p, "HFS1", 4) || get(p + 4) > UINT8_MAX || !valid_kind(p[4]) ||
        get(p + 12) != size - HDC_SNAPSHOT_OVERHEAD || get(p + size - 4) != crc(p, size - 4)) return -1;
    uint8_t hash[32];
    sha3_256(p, size - 36, hash);
    if (memcmp(hash, p + size - 36, sizeof hash)) return -1;
    *out = (hdcmem_snapshot_t){p + HDC_SNAPSHOT_HEADER, get(p + 8), (uint16_t)get(p + 12), p[4]};
    return 0;
}
int hdcmem_snapshot_save(const char *path, const uint8_t *packet, size_t size) {
    hdcmem_snapshot_t view;
    char temp[1024], directory[1024];
    if (!path || !*path || hdcmem_snapshot_open(packet, size, &view)) return -1;
    int n = snprintf(temp, sizeof temp, "%s.XXXXXX", path);
    if (n < 0 || (size_t)n >= sizeof temp) return -1;
    const char *slash = strrchr(path, '/');
    if (!slash) memcpy(directory, ".", 2);
    else {
        size_t length = slash == path ? 1u : (size_t)(slash - path);
        memcpy(directory, path, length);
        directory[length] = 0;
    }
    int dir = open(directory, O_RDONLY | O_DIRECTORY);
    if (dir < 0) return -1;
    int fd = mkstemp(temp), rc = -1;
    if (fd >= 0) {
        FILE *f = fdopen(fd, "wb");
        if (f) {
            int ok = fwrite(packet, 1, size, f) == size && fflush(f) == 0 && fsync(fd) == 0;
            if (fclose(f) == 0 && ok && rename(temp, path) == 0 && fsync(dir) == 0) rc = 0;
        } else close(fd);
        if (rc) unlink(temp);
    }
    close(dir);
    return rc;
}
