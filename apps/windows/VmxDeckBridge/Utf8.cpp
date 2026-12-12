/**
 * @file Utf8.cpp
 * @brief UTF-8 `std::string` to and from `System::String`.
 */

/* ==== Application Includes ================================================ */
#include "Utf8.h"

namespace VmxDeck::Bridge
{

/* ==== Public Function Implementations ===================================== */

System::String ^toManaged(const std::string &text)
{
    if (text.empty())
    {
        return System::String::Empty;
    }
    // GetString only reads the bytes; it just isn't declared const.
    auto *pBytes =
        reinterpret_cast<unsigned char *>(const_cast<char *>(text.data()));
    return System::Text::Encoding::UTF8->GetString(
        pBytes, static_cast<int>(text.size())
    );
}

std::string
toNative(System::String ^text)
{
    if (System::String::IsNullOrEmpty(text))
    {
        return {};
    }
    array<unsigned char> ^bytes = System::Text::Encoding::UTF8->GetBytes(text);
    pin_ptr<unsigned char> pBytes = &bytes[0];
    return {
        reinterpret_cast<const char *>(static_cast<unsigned char *>(pBytes)),
        static_cast<size_t>(bytes->Length),
    };
}

} // namespace VmxDeck::Bridge
