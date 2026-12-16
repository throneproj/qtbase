// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only
// Qt-Security score:significant reason:default

#include "qfutex_p.h"

#include <atomic>

QT_BEGIN_NAMESPACE

namespace {
// Windows 7 has no WaitOnAddress(): waiters queue in lists hashed by address,
// each on its own condition variable. A wake marks its waiter under the lock, so
// it is never lost to a waiter whose timeout expires at the same time.
struct FutexWaiter
{
    void *address;
    FutexWaiter *prev = nullptr;
    FutexWaiter *next = nullptr;
    CONDITION_VARIABLE cond = CONDITION_VARIABLE_INIT;
    bool woken = false;
};

struct FutexWaitQueue
{
    SRWLOCK lock = SRWLOCK_INIT;
    FutexWaiter *first = nullptr;
    FutexWaiter *last = nullptr;

    void append(FutexWaiter *waiter) noexcept
    {
        waiter->prev = last;
        if (last)
            last->next = waiter;
        else
            first = waiter;
        last = waiter;
    }

    void remove(FutexWaiter *waiter) noexcept
    {
        if (waiter->prev)
            waiter->prev->next = waiter->next;
        else
            first = waiter->next;
        if (waiter->next)
            waiter->next->prev = waiter->prev;
        else
            last = waiter->prev;
    }
};

constexpr quintptr FutexWaitQueueCount = 64;
Q_CONSTINIT FutexWaitQueue futexWaitQueues[FutexWaitQueueCount];

FutexWaitQueue &futexWaitQueueFor(const void *address) noexcept
{
    quintptr value = quintptr(address) / sizeof(int);
    quintptr idx = value % FutexWaitQueueCount;
    idx ^= (value / FutexWaitQueueCount) % FutexWaitQueueCount;
    idx ^= (value / FutexWaitQueueCount / FutexWaitQueueCount) % FutexWaitQueueCount;
    return futexWaitQueues[idx];
}

template <typename T> bool futexValueEquals(const void *address, const void *compare) noexcept
{
    return static_cast<const std::atomic<T> *>(address)->load(std::memory_order_relaxed)
            == *static_cast<const T *>(compare);
}

bool futexValueEquals(const void *address, const void *compare, size_t size) noexcept
{
    switch (size) {
    case 1: return futexValueEquals<quint8>(address, compare);
    case 2: return futexValueEquals<quint16>(address, compare);
    case 4: return futexValueEquals<quint32>(address, compare);
    case 8: return futexValueEquals<quint64>(address, compare);
    }
    Q_UNREACHABLE_RETURN(false);
}

bool emulatedWaitOnAddress(void *address, void *compare, size_t size, DWORD timeout) noexcept
{
    FutexWaitQueue &queue = futexWaitQueueFor(address);
    bool woken = true;
    AcquireSRWLockExclusive(&queue.lock);
    // wakers store the new value before taking the lock, so this cannot miss a wake
    if (futexValueEquals(address, compare, size)) {
        FutexWaiter waiter = { address };
        queue.append(&waiter);
        const bool timedOut = !SleepConditionVariableSRW(&waiter.cond, &queue.lock, timeout, 0)
                && GetLastError() == ERROR_TIMEOUT;
        if (!waiter.woken)
            queue.remove(&waiter);      // timed out or woke spuriously
        woken = waiter.woken || !timedOut;
    }
    ReleaseSRWLockExclusive(&queue.lock);
    return woken;
}

void emulatedWakeByAddress(void *address, bool all) noexcept
{
    FutexWaitQueue &queue = futexWaitQueueFor(address);
    AcquireSRWLockExclusive(&queue.lock);
    for (FutexWaiter *waiter = queue.first; waiter; ) {
        FutexWaiter *next = waiter->next;
        if (waiter->address == address) {
            queue.remove(waiter);
            waiter->woken = true;
            WakeConditionVariable(&waiter->cond);
            if (!all)
                break;
        }
        waiter = next;
    }
    ReleaseSRWLockExclusive(&queue.lock);
}

enum class WaitOnAddressApi { Unknown, Native, Emulated };
Q_CONSTINIT std::atomic<WaitOnAddressApi> waitOnAddressApi = WaitOnAddressApi::Unknown;
Q_CONSTINIT std::atomic<decltype(&::WaitOnAddress)> nativeWaitOnAddress = nullptr;
Q_CONSTINIT std::atomic<decltype(&::WakeByAddressSingle)> nativeWakeByAddressSingle = nullptr;
Q_CONSTINIT std::atomic<decltype(&::WakeByAddressAll)> nativeWakeByAddressAll = nullptr;

// No lock or function-local static: GetModuleHandleW takes the loader lock on
// Windows 7, and thread_local destructors call in here while holding it.
bool useNativeWaitOnAddress() noexcept
{
    WaitOnAddressApi api = waitOnAddressApi.load(std::memory_order_acquire);
    if (api == WaitOnAddressApi::Unknown) {
        const DWORD lastError = GetLastError();
        WaitOnAddressApi resolved = WaitOnAddressApi::Emulated;
        // Windows 7 has no api-ms-win-core-synch-l1-2-0.dll
        if (HMODULE synch = GetModuleHandleW(L"api-ms-win-core-synch-l1-2-0.dll")) {
            const auto wait = reinterpret_cast<decltype(&::WaitOnAddress)>(
                    GetProcAddress(synch, "WaitOnAddress"));
            const auto wakeOne = reinterpret_cast<decltype(&::WakeByAddressSingle)>(
                    GetProcAddress(synch, "WakeByAddressSingle"));
            const auto wakeAll = reinterpret_cast<decltype(&::WakeByAddressAll)>(
                    GetProcAddress(synch, "WakeByAddressAll"));
            // all or nothing, never mix native and emulated waits
            if (wait && wakeOne && wakeAll) {
                nativeWaitOnAddress.store(wait, std::memory_order_relaxed);
                nativeWakeByAddressSingle.store(wakeOne, std::memory_order_relaxed);
                nativeWakeByAddressAll.store(wakeAll, std::memory_order_relaxed);
                resolved = WaitOnAddressApi::Native;
            }
        }
        // concurrent first calls all use the result stored first
        if (waitOnAddressApi.compare_exchange_strong(api, resolved, std::memory_order_acq_rel,
                                                     std::memory_order_acquire)) {
            api = resolved;
        }
        SetLastError(lastError);
    }
    return api == WaitOnAddressApi::Native;
}
} // unnamed namespace

bool QtWindowsFutex::waitOnAddress(void *address, void *compare, size_t size, DWORD timeout) noexcept
{
    if (useNativeWaitOnAddress()) {
        const auto wait = nativeWaitOnAddress.load(std::memory_order_relaxed);
        return wait(address, compare, size, timeout) || GetLastError() != ERROR_TIMEOUT;
    }
    return emulatedWaitOnAddress(address, compare, size, timeout);
}

void QtWindowsFutex::wakeByAddressSingle(void *address) noexcept
{
    if (useNativeWaitOnAddress())
        nativeWakeByAddressSingle.load(std::memory_order_relaxed)(address);
    else
        emulatedWakeByAddress(address, false);
}

void QtWindowsFutex::wakeByAddressAll(void *address) noexcept
{
    if (useNativeWaitOnAddress())
        nativeWakeByAddressAll.load(std::memory_order_relaxed)(address);
    else
        emulatedWakeByAddress(address, true);
}

QT_END_NAMESPACE
