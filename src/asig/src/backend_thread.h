/*
 * SPDX-License-Identifier: ISC
 *
 * Copyright (c) 2026 Olivier Belanger
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

/* Private portable synchronization and thread helpers for optional device backends. */
#ifndef ASIG_BACKEND_THREAD_H
#define ASIG_BACKEND_THREAD_H

/* Callback identity uses native TLS where MSVC does not provide the C11 spelling. */
#ifdef _MSC_VER
#define ASIG_BACKEND_THREAD_LOCAL __declspec(thread)
#else
#define ASIG_BACKEND_THREAD_LOCAL _Thread_local
#endif // _MSC_VER

#ifdef _WIN32

#include <windows.h>

/* Atomic callback flags implemented without requiring MSVC's experimental C11 atomics. */
typedef volatile LONG asig_backend_atomic;

static inline void asig_backend_atomic_init(asig_backend_atomic *value, int initial)
{
    InterlockedExchange(value, initial);
}

static inline int asig_backend_atomic_load(asig_backend_atomic *value)
{
    return (int)InterlockedCompareExchange(value, 0, 0);
}

static inline void asig_backend_atomic_store(asig_backend_atomic *value, int updated)
{
    InterlockedExchange(value, updated);
}

/* Native Windows lock, statically initialized without allocation. */
typedef SRWLOCK asig_backend_mutex;
/* Native Windows thread handle. */
typedef HANDLE asig_backend_thread;
/* Initial value for process-wide backend locks. */
#define ASIG_BACKEND_MUTEX_INITIALIZER SRWLOCK_INIT
/* Thread procedure return type and calling convention. */
#define ASIG_BACKEND_THREAD_RETURN DWORD WINAPI
/* Successful thread procedure result. */
#define ASIG_BACKEND_THREAD_RESULT 0

static inline int asig_backend_mutex_init(asig_backend_mutex *mutex)
{
    InitializeSRWLock(mutex);

    return 1;
}

static inline void asig_backend_mutex_destroy(asig_backend_mutex *mutex)
{
    (void)mutex;
}

static inline void asig_backend_lock(asig_backend_mutex *mutex)
{
    AcquireSRWLockExclusive(mutex);
}

static inline void asig_backend_unlock(asig_backend_mutex *mutex)
{
    ReleaseSRWLockExclusive(mutex);
}

static inline int asig_backend_thread_start(asig_backend_thread *thread, DWORD (WINAPI *run)(void *), void *object)
{
    *thread = CreateThread(NULL, 0, run, object, 0, NULL);

    return *thread != NULL;
}

static inline void asig_backend_thread_join(asig_backend_thread thread)
{
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
}

static inline void asig_backend_sleep(void)
{
    Sleep(1);
}

#else

#include <pthread.h>
#include <stdatomic.h>
#include <time.h>

/* C11 atomic callback flags for POSIX backends. */
typedef atomic_int asig_backend_atomic;

static inline void asig_backend_atomic_init(asig_backend_atomic *value, int initial)
{
    atomic_init(value, initial);
}

static inline int asig_backend_atomic_load(asig_backend_atomic *value)
{
    return atomic_load(value);
}

static inline void asig_backend_atomic_store(asig_backend_atomic *value, int updated)
{
    atomic_store(value, updated);
}

/* POSIX lock used for library initialization and stream access. */
typedef pthread_mutex_t asig_backend_mutex;
/* POSIX thread identifier. */
typedef pthread_t asig_backend_thread;
/* Initial value for process-wide backend locks. */
#define ASIG_BACKEND_MUTEX_INITIALIZER PTHREAD_MUTEX_INITIALIZER
/* Thread procedure return type. */
#define ASIG_BACKEND_THREAD_RETURN void *
/* Successful thread procedure result. */
#define ASIG_BACKEND_THREAD_RESULT NULL

static inline int asig_backend_mutex_init(asig_backend_mutex *mutex)
{
    return pthread_mutex_init(mutex, NULL) == 0;
}

static inline void asig_backend_mutex_destroy(asig_backend_mutex *mutex)
{
    pthread_mutex_destroy(mutex);
}

static inline void asig_backend_lock(asig_backend_mutex *mutex)
{
    pthread_mutex_lock(mutex);
}

static inline void asig_backend_unlock(asig_backend_mutex *mutex)
{
    pthread_mutex_unlock(mutex);
}

static inline int asig_backend_thread_start(asig_backend_thread *thread, void *(*run)(void *), void *object)
{
    return pthread_create(thread, NULL, run, object) == 0;
}

static inline void asig_backend_thread_join(asig_backend_thread thread)
{
    pthread_join(thread, NULL);
}

static inline void asig_backend_sleep(void)
{
    struct timespec delay = {0, 1000000};
    nanosleep(&delay, NULL);
}

#endif // _WIN32

#endif // ASIG_BACKEND_THREAD_H
