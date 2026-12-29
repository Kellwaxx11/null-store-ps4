#ifndef NATIVE_STORAGE_H
#define NATIVE_STORAGE_H
// Free space from the PS4's native statfs record.
//
// The SDK's statvfs() can succeed with zero block sizes (the installer log
// shows "statvfs errno=0" with no geometry), so the extractor asks the native
// _fstatfs record instead. Its layout was measured on PS4 Pro firmware 11.00
// by the SkyNet diagnostic branch; this header only decodes and checks bytes.
// Ported from scarymen1325/null-store-ps4 skynet-debug-v007 (a30280540),
// src/skynet_storage.h.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { NATIVE_STATFS_LEN = 472, NATIVE_STATFS_PREFIX = 56 };

typedef struct {
    uint32_t version, type;
    uint64_t unit, iosize, blocks, bfree;
    int64_t bavail;
    uint64_t available, total;
} native_storage_info;

// Decodes one record. `capacity` is the buffer size, `extent` the bytes the
// call wrote. Returns 0 only for a plausible FreeBSD 9 statfs record.
static inline int native_storage_decode(const unsigned char *raw, size_t capacity, size_t extent, native_storage_info *out) {
    if (!raw || !out || capacity < NATIVE_STATFS_LEN || extent < NATIVE_STATFS_PREFIX || extent > NATIVE_STATFS_LEN) return -1;
    native_storage_info v = {0};
    memcpy(&v.version, raw, 4);
    memcpy(&v.type, raw + 4, 4);
    memcpy(&v.unit, raw + 16, 8);
    memcpy(&v.iosize, raw + 24, 8);
    memcpy(&v.blocks, raw + 32, 8);
    memcpy(&v.bfree, raw + 40, 8);
    memcpy(&v.bavail, raw + 48, 8);
    if (v.version != UINT32_C(0x20030518) || v.unit < 512 || v.unit > 1048576 || (v.unit & (v.unit - 1)) ||
        !v.blocks || v.bfree > v.blocks || v.bavail < 0 || (uint64_t)v.bavail > v.bfree ||
        v.blocks > UINT64_MAX / v.unit)
        return -1;
    v.available = (uint64_t)v.bavail * v.unit;
    v.total = v.blocks * v.unit;
    *out = v;
    return 0;
}

// Two successful calls must describe the same volume geometry. Free space may
// differ between them, so the smaller figure is kept.
static inline int native_storage_combine(const native_storage_info *a, const native_storage_info *b, size_t ea, size_t eb, uint64_t *available) {
    if (!a || !b || !available || ea > NATIVE_STATFS_LEN || eb > NATIVE_STATFS_LEN ||
        ea < NATIVE_STATFS_PREFIX || eb < NATIVE_STATFS_PREFIX ||
        (ea != NATIVE_STATFS_LEN && eb != NATIVE_STATFS_LEN) ||
        a->version != b->version || a->type != b->type || a->unit != b->unit || a->blocks != b->blocks || a->iosize != b->iosize)
        return -1;
    *available = a->available < b->available ? a->available : b->available;
    return 0;
}

#endif
