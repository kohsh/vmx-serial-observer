/**
 * @file Utf8.h
 * @brief UTF-8 `std::string` to and from `System::String`. (msclr's
 *        `marshal_as` uses the ANSI code page, which mangles names.)
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <string>

namespace VmxDeck::Bridge
{

/** @brief A .NET string from UTF-8 bytes. */
System::String ^toManaged(const std::string &text);

/** @brief UTF-8 bytes from a .NET string; null gives an empty string. */
std::string toNative(System::String ^text);

} // namespace VmxDeck::Bridge
