// Copyright (C) 2022 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only
// Qt-Security score:significant reason:default

#ifndef QT_WINRTBASE_P_H
#define QT_WINRTBASE_P_H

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

#include <QtCore/qglobal.h>

#if QT_CONFIG(cpp_winrt)
#  include <guiddef.h> // required by clang-cl: https://github.com/microsoft/cppwinrt/issues/1179
#  include <winrt/base.h>
#  ifdef _MSC_VER
// Windows 7: there is no combase.dll. C++/WinRT imports these through /alternatename,
// which the linker only uses while the WINRT_IMPL_* symbols stay undefined.
QT_BEGIN_NAMESPACE
namespace QtPrivate {
inline void *resolveCombaseSymbol(const char *symbol) noexcept
{
    static void *const combase = WINRT_IMPL_LoadLibraryExW(
            L"combase.dll", nullptr, 0x00000800 /* LOAD_LIBRARY_SEARCH_SYSTEM32 */);
    return combase ? WINRT_IMPL_GetProcAddress(combase, symbol) : nullptr;
}
} // namespace QtPrivate
QT_END_NAMESPACE

extern "C" {
inline int32_t __stdcall WINRT_IMPL_RoGetActivationFactory(void *classId, winrt::guid const &iid,
                                                           void **factory) noexcept
{
    static const auto resolved = reinterpret_cast<decltype(&WINRT_IMPL_RoGetActivationFactory)>(
            QT_PREPEND_NAMESPACE(QtPrivate)::resolveCombaseSymbol("RoGetActivationFactory"));
    if (!resolved) {
        *factory = nullptr;
        return winrt::impl::error_class_not_registered;
    }
    return resolved(classId, iid, factory);
}

inline int32_t __stdcall WINRT_IMPL_RoOriginateLanguageException(int32_t error, void *message,
                                                                 void *exception) noexcept
{
    static const auto resolved =
            reinterpret_cast<decltype(&WINRT_IMPL_RoOriginateLanguageException)>(
                    QT_PREPEND_NAMESPACE(QtPrivate)::resolveCombaseSymbol(
                            "RoOriginateLanguageException"));
    return resolved ? resolved(error, message, exception) : 1;
}
} // extern "C"
#  endif // _MSC_VER
#  include <QtCore/private/qfactorycacheregistration_p.h>
// Workaround for Windows SDK bug.
// See https://github.com/microsoft/Windows.UI.Composition-Win32-Samples/issues/47
namespace winrt::impl
{
    template <typename Async>
    auto wait_for(Async const& async, Windows::Foundation::TimeSpan const& timeout);
}
// See https://learn.microsoft.com/en-us/windows/uwp/cpp-and-winrt-apis/faq#how-do-i-resolve-ambiguities-with-getcurrenttime-and-or-try-
// for more workarounds.
#endif // QT_CONFIG(cpp/winrt)

#endif // QT_WINRTBASE_P_H
