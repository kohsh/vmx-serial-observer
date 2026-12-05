#include <gtest/gtest.h>

#include <vso/wire_protocol/crc16.h>

#include <array>
#include <cstdint>

TEST(Crc16Test, StandardCheckVector)
{
    // CRC-16/CCITT-FALSE check value for ASCII "123456789" is 0x29B1.
    const uint8_t data[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    EXPECT_EQ(vso_crc16(data, sizeof(data)), 0x29B1u);
}

TEST(Crc16Test, EmptyInputReturnsInit)
{
    EXPECT_EQ(vso_crc16(nullptr, 0u), VSO_CRC16_INIT);
    const uint8_t dummy = 0x42u;
    EXPECT_EQ(vso_crc16(&dummy, 0u), VSO_CRC16_INIT);
}

TEST(Crc16Test, IncrementalMatchesOneShot)
{
    const uint8_t data[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};

    uint16_t crc = VSO_CRC16_INIT;
    crc = vso_crc16_update(crc, data, 4u);
    crc = vso_crc16_update(crc, data + 4u, 5u);

    EXPECT_EQ(crc, vso_crc16(data, sizeof(data)));
}

TEST(Crc16Test, DetectsSingleBitFlip)
{
    std::array<uint8_t, 16> packet{};
    for (size_t i = 0; i < packet.size(); ++i)
    {
        packet[i] = static_cast<uint8_t>(i * 13u + 7u);
    }

    const uint16_t original = vso_crc16(packet.data(), packet.size());

    for (size_t byteIdx = 0; byteIdx < packet.size(); ++byteIdx)
    {
        for (uint8_t bit = 0; bit < 8u; ++bit)
        {
            auto corrupted = packet;
            corrupted[byteIdx] ^= static_cast<uint8_t>(1u << bit);
            EXPECT_NE(vso_crc16(corrupted.data(), corrupted.size()), original);
        }
    }
}
