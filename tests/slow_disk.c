/* Linked into the transfer tests: PORTAL_TEST_FSYNC_MS makes every flush as slow as a busy console drive. */
#define _GNU_SOURCE
#define _DARWIN_C_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <time.h>

int fsync(int fd)
{
    static int (*real)(int);
    if (!real) real = (int (*)(int))dlsym(RTLD_NEXT, "fsync");
    const char *slow = getenv("PORTAL_TEST_FSYNC_MS");
    if (slow) {
        const long ms = strtol(slow, NULL, 10);
        const struct timespec wait = {ms / 1000, ms % 1000 * 1000000L};
        nanosleep(&wait, NULL);
    }
    return real ? real(fd) : 0;
}
