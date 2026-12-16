// Copyright (C) 2023 Intel Corporation.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only
// Qt-Security score:significant reason:default

#ifndef QFUTEX_MAC_P_H
#define QFUTEX_MAC_P_H

//
//  W A R N I N G
//  -------------
//
// This file is not part of the Qt API.  It exists purely as an
// implementation detail.  This header file may change from version to
// version without notice, or even be removed.
//
// We mean it.
//

#include <qdeadlinetimer.h>
#include <qtsan_impl.h>
#include <private/qglobal_p.h>

#include <os/os_sync_wait_on_address.h>

#if defined(Q_OS_MACOS) && !QT_CONFIG(appstore_compliant)
// macOS 11 to 14.3 lack os_sync_wait_on_address(): use the private __ulock API
// under it, as Qt 6.8 did
#  define QT_DARWIN_FUTEX_ULOCK_FALLBACK

extern "C" {
// -------- BEGIN OS Declarations --------
// Source: https://github.com/apple-oss-distributions/xnu/blob/xnu-8792.81.2/bsd/sys/ulock.h
// Modification: added __attribute((__weak__))
// Copyright (c) 2015 Apple Inc. All rights reserved.

__attribute((__weak__))
extern int __ulock_wait2(uint32_t operation, void *addr, uint64_t value,
    uint64_t timeout, uint64_t value2);
__attribute((__weak__))
extern int __ulock_wake(uint32_t operation, void *addr, uint64_t wake_value);

/*
 * operation bits [7, 0] contain the operation code.
 */
#define UL_COMPARE_AND_WAIT             1
#define UL_COMPARE_AND_WAIT_SHARED      3
#define UL_COMPARE_AND_WAIT64           5
#define UL_COMPARE_AND_WAIT64_SHARED    6

/*
 * operation bits [15, 8] contain the flags for __ulock_wake
 */
#define ULF_WAKE_ALL                    0x00000100
#define ULF_WAKE_THREAD                 0x00000200
#define ULF_WAKE_ALLOW_NON_OWNER        0x00000400

/*
 * operation bits [31, 24] contain the generic flags
 */
#define ULF_NO_ERRNO                    0x01000000

// -------- END OS Declarations --------
} // extern "C"
#elif defined(Q_OS_MACOS) && __MAC_OS_X_VERSION_MIN_REQUIRED < 140400
#  error "App Store compliant builds for macOS need a deployment target of 14.4 or later"
#endif

#define QT_ALWAYS_USE_FUTEX

QT_BEGIN_NAMESPACE

namespace QtDarwinFutex {

constexpr bool futexAvailable() { return true; }

#ifdef QT_DARWIN_FUTEX_ULOCK_FALLBACK
template <typename Atomic>
inline uint32_t baseOperation(Atomic &)
{
    static_assert(sizeof(Atomic) >= sizeof(quint32), "Can only operate on 32- or 64-bit atomics");

    uint32_t operation = ULF_NO_ERRNO;
    if (sizeof(Atomic) == sizeof(quint32))
        operation |= UL_COMPARE_AND_WAIT;
    else
        operation |= UL_COMPARE_AND_WAIT64;
    return operation;
}
#endif

template <typename Atomic>
inline void futexWait(Atomic &futex, typename Atomic::Type expectedValue)
{
    QtTsan::futexRelease(&futex);
    static_assert(sizeof(typename Atomic::Type) == 4 || sizeof(typename Atomic::Type) == 8);
#ifdef QT_DARWIN_FUTEX_ULOCK_FALLBACK
    if (__builtin_available(macOS 14.4, *)) {
#endif
        os_sync_wait_on_address(&futex, quint64(expectedValue), sizeof(typename Atomic::Type),
                                OS_SYNC_WAIT_ON_ADDRESS_NONE);
#ifdef QT_DARWIN_FUTEX_ULOCK_FALLBACK
    } else {
        __ulock_wait2(baseOperation(futex), &futex, quint64(expectedValue), 0, 0);
    }
#endif
    QtTsan::futexAcquire(&futex);
}

template <typename Atomic>
inline bool futexWait(Atomic &futex, typename Atomic::Type expectedValue, QDeadlineTimer timer)
{
    QtTsan::futexRelease(&futex);
    static_assert(sizeof(typename Atomic::Type) == 4 || sizeof(typename Atomic::Type) == 8);
    bool timedOut;
#ifdef QT_DARWIN_FUTEX_ULOCK_FALLBACK
    if (__builtin_available(macOS 14.4, *)) {
#endif
        int r = os_sync_wait_on_address_with_timeout(
                &futex, quint64(expectedValue), sizeof(typename Atomic::Type),
                OS_SYNC_WAIT_ON_ADDRESS_NONE, OS_CLOCK_MACH_ABSOLUTE_TIME, timer.remainingTimeNSecs());
        timedOut = r < 0 && errno == ETIMEDOUT;
#ifdef QT_DARWIN_FUTEX_ULOCK_FALLBACK
    } else {
        // __ulock_wait2() takes nanoseconds and waits forever on zero
        const qint64 ns = timer.remainingTimeNSecs();
        timedOut = ns == 0
                || __ulock_wait2(baseOperation(futex), &futex, quint64(expectedValue),
                                 ns < 0 ? 0 : quint64(ns), 0) == -ETIMEDOUT;
    }
#endif
    QtTsan::futexAcquire(&futex);
    return !timedOut;
}

template <typename Atomic>
inline void futexWakeAll(Atomic &futex)
{
    static_assert(sizeof(typename Atomic::Type) == 4 || sizeof(typename Atomic::Type) == 8);
#ifdef QT_DARWIN_FUTEX_ULOCK_FALLBACK
    if (__builtin_available(macOS 14.4, *)) {
#endif
        os_sync_wake_by_address_all(&futex, sizeof(typename Atomic::Type),
                                    OS_SYNC_WAKE_BY_ADDRESS_NONE);
#ifdef QT_DARWIN_FUTEX_ULOCK_FALLBACK
    } else {
        __ulock_wake(baseOperation(futex) | ULF_WAKE_ALL, &futex, 0);
    }
#endif
}

template <typename Atomic>
inline void futexWakeOne(Atomic &futex)
{
    static_assert(sizeof(typename Atomic::Type) == 4 || sizeof(typename Atomic::Type) == 8);
#ifdef QT_DARWIN_FUTEX_ULOCK_FALLBACK
    if (__builtin_available(macOS 14.4, *)) {
#endif
        os_sync_wake_by_address_any(&futex, sizeof(typename Atomic::Type),
                                    OS_SYNC_WAKE_BY_ADDRESS_NONE);
#ifdef QT_DARWIN_FUTEX_ULOCK_FALLBACK
    } else {
        __ulock_wake(baseOperation(futex), &futex, 0);
    }
#endif
}
} //namespace QtDarwinFutex

namespace QtFutex = QtDarwinFutex;

QT_END_NAMESPACE

#endif // QFUTEX_MAC_P_H
