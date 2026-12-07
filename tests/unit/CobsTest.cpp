/**
 * @file CobsTest.cpp
 * @brief Unit tests for wire_protocol COBS encoding and decoding.
 */

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <gtest/gtest.h>
#include <vso/wire_protocol/cobs.h>
#include <vso/wire_protocol/vmx_serial_if.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

/* ========================================================================== */
/* Static Function Implementations                                            */
/* ========================================================================== */

namespace
{

void expectRoundTrip(const std::vector<uint8_t> &input)
{
    std::vector<uint8_t> encoded(VSO_COBS_MAX_ENCODED_SIZE(input.size()));
    size_t               encodedLen = 0U;

    ASSERT_TRUE(vsoCobsEncode(input.empty() ? nullptr : input.data(),
                              input.size(), encoded.data(), encoded.size(),
                              &encodedLen));

    ASSERT_GT(encodedLen, 0U);
    ASSERT_LE(encodedLen, encoded.size());
    encoded.resize(encodedLen);

    // Encoded COBS output must never contain 0x00.
    EXPECT_EQ(std::ranges::find(encoded, 0x00U), encoded.end());

    std::vector<uint8_t> decoded(input.size() + 4U, 0xAAU);
    size_t               decodedLen = 0U;

    ASSERT_TRUE(vsoCobsDecode(encoded.data(), encoded.size(), decoded.data(),
                              decoded.size(), &decodedLen));

    decoded.resize(decodedLen);
    EXPECT_EQ(decoded, input);
}

} // namespace

/* ========================================================================== */
/* Tests                                                                      */
/* ========================================================================== */

TEST(CobsTest, EmptyInput)
{
    expectRoundTrip({});
}

TEST(CobsTest, SingleAndMultipleZeros)
{
    expectRoundTrip({0x00U});
    expectRoundTrip({0x00U, 0x00U});
    expectRoundTrip({0x00U, 0x00U, 0x00U, 0x00U});
}

TEST(CobsTest, MixedDataAndZeros)
{
    expectRoundTrip({0x11U, 0x22U, 0x00U, 0x33U});
    expectRoundTrip({0x00U, 0x11U, 0x00U});
    expectRoundTrip({0x11U, 0x00U, 0x00U, 0x00U});
    expectRoundTrip({0x01U, 0x02U, 0x03U, 0x04U, 0x05U});
}

TEST(CobsTest, Exact254NonZeroBytes)
{
    std::vector<uint8_t> data(254U);
    for (size_t i = 0U; i < data.size(); ++i)
    {
        data[i] = static_cast<uint8_t>((i % 253U) + 1U);
    }
    expectRoundTrip(data);
}

TEST(CobsTest, Over254NonZeroBytes)
{
    std::vector<uint8_t> data(300U);
    for (size_t i = 0U; i < data.size(); ++i)
    {
        data[i] = static_cast<uint8_t>((i % 250U) + 1U);
    }
    expectRoundTrip(data);
}

TEST(CobsTest, RejectsInvalidDecodeInputs)
{
    std::array<uint8_t, 16U> out{};
    size_t                   outLen = 0U;

    // Empty input
    const uint8_t dummy = 0x01U;
    EXPECT_FALSE(vsoCobsDecode(&dummy, 0U, out.data(), out.size(), &outLen));

    // Embedded zero byte
    const std::array<uint8_t, 3U> embeddedZero = {0x03U, 0x11U, 0x00U};
    EXPECT_FALSE(vsoCobsDecode(embeddedZero.data(), embeddedZero.size(),
                               out.data(), out.size(), &outLen));

    // Leading zero code
    const std::array<uint8_t, 2U> leadingZero = {0x00U, 0x11U};
    EXPECT_FALSE(vsoCobsDecode(leadingZero.data(), leadingZero.size(),
                               out.data(), out.size(), &outLen));

    // Truncated block (code says 4 bytes follow, only 2 present)
    const std::array<uint8_t, 3U> truncated = {0x05U, 0x11U, 0x22U};
    EXPECT_FALSE(vsoCobsDecode(truncated.data(), truncated.size(), out.data(),
                               out.size(), &outLen));

    // Output capacity too small
    const std::array<uint8_t, 4U> valid = {0x04U, 0x11U, 0x22U, 0x33U};
    EXPECT_FALSE(
        vsoCobsDecode(valid.data(), valid.size(), out.data(), 2U, &outLen));
}

TEST(CobsTest, RejectsInsufficientEncodeCapacity)
{
    const std::array<uint8_t, 4U> in = {0x01U, 0x02U, 0x03U, 0x04U};
    std::array<uint8_t, 4U>       out{};
    size_t                        outLen = 0U;

    EXPECT_FALSE(
        vsoCobsEncode(in.data(), in.size(), out.data(), out.size(), &outLen));
}
