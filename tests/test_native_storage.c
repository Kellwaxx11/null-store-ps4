// Host checks for src/native_storage.h. Ported from scarymen1325 skynet-debug-v007
// (tests/test_skynet_storage.c, a30280540), with the reserve helper dropped.
#include "../src/native_storage.h"
#include <assert.h>
#include <stdio.h>

static void put32(unsigned char *p, uint32_t v) { memcpy(p, &v, 4); }
static void put64(unsigned char *p, uint64_t v) { memcpy(p, &v, 8); }

static void good(unsigned char *p) {
    memset(p, 0, 472);
    put32(p, 0x20030518);
    put32(p + 4, 53);
    put64(p + 16, 4096);
    put64(p + 24, 32768);
    put64(p + 32, 228577187);
    put64(p + 40, 105688523);
    put64(p + 48, 87402349);
}

int main(void) {
    unsigned char raw[473];
    native_storage_info a, b;
    uint64_t available;

    good(raw);
    assert(!native_storage_decode(raw, 472, 472, &a));
    assert(a.available == UINT64_C(358000021504) && a.total == UINT64_C(936252157952));
    put64(raw + 48, 87402348);
    assert(!native_storage_decode(raw, 472, 471, &b));
    assert(!native_storage_combine(&a, &b, 472, 471, &available) && available == a.available - 4096);
    assert(native_storage_combine(&a, &b, 471, 471, &available));
    b.unit = 512;
    assert(native_storage_combine(&a, &b, 472, 472, &available));

    good(raw);
    assert(native_storage_decode(raw, 55, 55, &a));
    assert(native_storage_decode(raw, 472, 55, &a));
    assert(native_storage_decode(raw, 473, 473, &a));
    memset(raw, 0xa5, sizeof raw);
    assert(native_storage_decode(raw, 472, 472, &a));
    memset(raw, 0, sizeof raw);
    assert(native_storage_decode(raw, 472, 472, &a));
    good(raw); put32(raw, 0); assert(native_storage_decode(raw, 472, 472, &a));
    good(raw); put64(raw + 16, 0); assert(native_storage_decode(raw, 472, 472, &a));
    good(raw); put64(raw + 16, 1000); assert(native_storage_decode(raw, 472, 472, &a));
    good(raw); put64(raw + 32, UINT64_MAX); assert(native_storage_decode(raw, 472, 472, &a));
    good(raw); put64(raw + 32, 0); assert(native_storage_decode(raw, 472, 472, &a));
    good(raw); put64(raw + 40, 228577188); assert(native_storage_decode(raw, 472, 472, &a));
    good(raw); put64(raw + 48, UINT64_MAX); assert(native_storage_decode(raw, 472, 472, &a));
    good(raw); put64(raw + 48, 105688524); assert(native_storage_decode(raw, 472, 472, &a));
    good(raw); put64(raw + 48, 0); assert(!native_storage_decode(raw, 472, 472, &a) && a.available == 0);
    good(raw); put64(raw + 16, 512); assert(!native_storage_decode(raw, 472, 472, &a));
    puts("Native storage record: layout, bounds, overflow and sample checks passed.");
    return 0;
}
