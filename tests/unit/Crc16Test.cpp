/**
 * @file Crc16Test.cpp
 * @brief Unit tests for wire_protocol CRC-16/CCITT-FALSE helpers.
 */

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vmxdeck/wire_protocol/crc16.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstdint>

/* ==== Tests =============================================================== */

TEST(
    Crc16Test,
    StandardCheckVector
)
{
    // CRC-16/CCITT-FALSE check value for ASCII "123456789" is 0x29B1.
    const uint8_t data[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    EXPECT_EQ(vmxDeckCrc16(data, sizeof(data)), 0x29B1U);
}

TEST(
    Crc16Test,
    EmptyInputReturnsInit
)
{
    EXPECT_EQ(vmxDeckCrc16(nullptr, 0U), VMXDECK_CRC16_INIT);
    const uint8_t dummy = 0x42U;
    EXPECT_EQ(vmxDeckCrc16(&dummy, 0U), VMXDECK_CRC16_INIT);
}

TEST(
    Crc16Test,
    IncrementalMatchesOneShot
)
{
    const uint8_t data[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};

    uint16_t crc = VMXDECK_CRC16_INIT;
    crc          = vmxDeckCrc16Update(crc, data, 4U);
    crc          = vmxDeckCrc16Update(crc, data + 4U, 5U);

    EXPECT_EQ(crc, vmxDeckCrc16(data, sizeof(data)));
}

TEST(
    Crc16Test,
    DetectsSingleBitFlip
)
{
    std::array<uint8_t, 16U> packet{};
    for (size_t i = 0U; i < packet.size(); ++i)
    {
        packet[i] = static_cast<uint8_t>((i * 13U) + 7U);
    }

    const uint16_t original = vmxDeckCrc16(packet.data(), packet.size());

    for (size_t byteIdx = 0U; byteIdx < packet.size(); ++byteIdx)
    {
        for (uint8_t bit = 0U; bit < 8U; ++bit)
        {
            auto corrupted      = packet;
            corrupted[byteIdx] ^= static_cast<uint8_t>(1U << bit);
            EXPECT_NE(
                vmxDeckCrc16(corrupted.data(), corrupted.size()), original
            );
        }
    }
}
