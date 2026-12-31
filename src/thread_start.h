#pragma once
#include <pthread.h>
#include <cstddef>

// Transfers hash, parse and speak TLS on their own threads. Ask for a stack that
// fits instead of relying on the platform's default, which differs per console process.
inline int startThread(pthread_t* thread, void* (*entry)(void*), void* argument, size_t stack = 512 * 1024) {
    pthread_attr_t attributes;
    if (const int failed = pthread_attr_init(&attributes)) return failed;
    pthread_attr_setstacksize(&attributes, stack);
    const int result = pthread_create(thread, &attributes, entry, argument);
    pthread_attr_destroy(&attributes);
    return result;
}

struct MutexLock {
    explicit MutexLock(pthread_mutex_t& m) : mutex(m) { pthread_mutex_lock(&mutex); }
    ~MutexLock() { pthread_mutex_unlock(&mutex); }
    MutexLock(const MutexLock&) = delete;
    MutexLock& operator=(const MutexLock&) = delete;
private:
    pthread_mutex_t& mutex;
};
