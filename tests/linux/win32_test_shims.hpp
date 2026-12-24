#pragma once

// The Win32 calls that tests/test_cli_args.cpp uses to learn its own name and PID.

#include <cstdint>
#include <cstddef>
#include <cwchar>
#include <string>

#include <strings.h>
#include <unistd.h>

#include "stuttometer/privilege_utils.hpp"

using DWORD = uint32_t;
inline constexpr size_t MAX_PATH = 4096;

inline DWORD GetCurrentProcessId() noexcept { return static_cast<DWORD>(getpid()); }

inline DWORD GetModuleFileNameW(std::nullptr_t, wchar_t* out, size_t capacity) {
    char path[MAX_PATH];
    const ssize_t length = readlink("/proc/self/exe", path, sizeof(path));
    if (length <= 0) return 0;
    const std::wstring wide = stuttometer::utf8_to_utf16(std::string_view(path, static_cast<size_t>(length)));
    if (wide.size() >= capacity) return 0;
    std::wmemcpy(out, wide.c_str(), wide.size() + 1);
    return static_cast<DWORD>(wide.size());
}

inline int _stricmp(const char* a, const char* b) noexcept { return strcasecmp(a, b); }
