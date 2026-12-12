/**
 * @file CVmxDeckAppCore.h
 * @brief The C++ module the Swift package imports: `vmxdeck::app_core::AppCore`
 *        and string helpers.
 *
 * The helpers keep VmxDeckKit independent of Swift's `CxxStdlib` overlay, which
 * the Command Line Tools do not ship: Swift passes a `String` as a
 * `const char *` and reads a C string back with `String(cString:)`.
 */
#pragma once

#include <vmxdeck/app_core/AppCore.h>

#include <string>

/** @brief The bytes of @p s, valid while @p s lives. */
inline const char *
vmxDeckCStr(const std::string &s)
{
    return s.c_str();
}

/** @brief A `std::string` from a C string (a Swift `String`). */
inline std::string
vmxDeckString(const char *pText)
{
    return (pText != nullptr) ? std::string(pText) : std::string();
}
