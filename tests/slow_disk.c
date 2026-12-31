/* Linked into the transfer tests: PORTAL_TEST_FSYNC_MS makes every flush as slow as a busy console drive. */
#define _GNU_SOURCE
#define _DARWIN_C_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>

static int data_syncs;
int test_data_syncs(void) { return __atomic_load_n(&data_syncs, __ATOMIC_RELAXED); }

int fsync(int fd)
{
    static int (*real)(int);
    if (!real) real = (int (*)(int))dlsym(RTLD_NEXT, "fsync");
    const char *path = getenv("PORTAL_TEST_COUNT_SYNCS");
    struct stat expected, actual;
    if (path && !stat(path, &expected) && !fstat(fd, &actual) &&
        expected.st_dev == actual.st_dev && expected.st_ino == actual.st_ino)
        __atomic_add_fetch(&data_syncs, 1, __ATOMIC_RELAXED);
    const char *slow = getenv("PORTAL_TEST_FSYNC_MS");
    if (slow) {
        const long ms = strtol(slow, NULL, 10);
        const struct timespec wait = {ms / 1000, ms % 1000 * 1000000L};
        nanosleep(&wait, NULL);
    }
    return real ? real(fd) : 0;
}
