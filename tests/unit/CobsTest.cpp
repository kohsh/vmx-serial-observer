#include <gtest/gtest.h>

#include <vso/wire_protocol/vmx_serial_if.h>
#include <vso/wire_protocol/cobs.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace
{

void expectRoundTrip(const std::vector<uint8_t> &input)
{
    std::vector<uint8_t> encoded(VSO_COBS_MAX_ENCODED_SIZE(input.size()));
    size_t encodedLen = 0;

    ASSERT_TRUE(vso_cobs_encode(
        input.empty() ? nullptr : input.data(),
        input.size(),
        encoded.data(),
        encoded.size(),
        &encodedLen));

    ASSERT_GT(encodedLen, 0u);
    ASSERT_LE(encodedLen, encoded.size());
    encoded.resize(encodedLen);

    // Encoded COBS output must never contain 0x00.
    EXPECT_EQ(std::find(encoded.begin(), encoded.end(), 0x00u), encoded.end());

    std::vector<uint8_t> decoded(input.size() + 4u, 0xAAu);
    size_t decodedLen = 0;

    ASSERT_TRUE(vso_cobs_decode(
        encoded.data(),
        encoded.size(),
        decoded.data(),
        decoded.size(),
        &decodedLen));

    decoded.resize(decodedLen);
    EXPECT_EQ(decoded, input);
}

} // namespace

TEST(CobsTest, EmptyInput)
{
    expectRoundTrip({});
}

TEST(CobsTest, SingleAndMultipleZeros)
{
    expectRoundTrip({0x00});
    expectRoundTrip({0x00, 0x00});
    expectRoundTrip({0x00, 0x00, 0x00, 0x00});
}

TEST(CobsTest, MixedDataAndZeros)
{
    expectRoundTrip({0x11, 0x22, 0x00, 0x33});
    expectRoundTrip({0x00, 0x11, 0x00});
    expectRoundTrip({0x11, 0x00, 0x00, 0x00});
    expectRoundTrip({0x01, 0x02, 0x03, 0x04, 0x05});
}

TEST(CobsTest, Exact254NonZeroBytes)
{
    std::vector<uint8_t> data(254u);
    for (size_t i = 0; i < data.size(); ++i)
    {
        data[i] = static_cast<uint8_t>((i % 253u) + 1u);
    }
    expectRoundTrip(data);
}

TEST(CobsTest, Over254NonZeroBytes)
{
    std::vector<uint8_t> data(300u);
    for (size_t i = 0; i < data.size(); ++i)
    {
        data[i] = static_cast<uint8_t>((i % 250u) + 1u);
    }
    expectRoundTrip(data);
}

TEST(CobsTest, RejectsInvalidDecodeInputs)
{
    std::array<uint8_t, 16> out{};
    size_t outLen = 0;

    // Empty input
    const uint8_t dummy = 0x01;
    EXPECT_FALSE(vso_cobs_decode(&dummy, 0, out.data(), out.size(), &outLen));

    // Embedded zero byte
    const std::array<uint8_t, 3> embeddedZero = {0x03, 0x11, 0x00};
    EXPECT_FALSE(vso_cobs_decode(embeddedZero.data(), embeddedZero.size(), out.data(), out.size(), &outLen));

    // Leading zero code
    const std::array<uint8_t, 2> leadingZero = {0x00, 0x11};
    EXPECT_FALSE(vso_cobs_decode(leadingZero.data(), leadingZero.size(), out.data(), out.size(), &outLen));

    // Truncated block (code says 4 bytes follow, only 2 present)
    const std::array<uint8_t, 3> truncated = {0x05, 0x11, 0x22};
    EXPECT_FALSE(vso_cobs_decode(truncated.data(), truncated.size(), out.data(), out.size(), &outLen));

    // Output capacity too small
    const std::array<uint8_t, 4> valid = {0x04, 0x11, 0x22, 0x33};
    EXPECT_FALSE(vso_cobs_decode(valid.data(), valid.size(), out.data(), 2, &outLen));
}

TEST(CobsTest, RejectsInsufficientEncodeCapacity)
{
    const std::array<uint8_t, 4> in = {0x01, 0x02, 0x03, 0x04};
    std::array<uint8_t, 4> out{};
    size_t outLen = 0;

    EXPECT_FALSE(vso_cobs_encode(in.data(), in.size(), out.data(), out.size(), &outLen));
}
