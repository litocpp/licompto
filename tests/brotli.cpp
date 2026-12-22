#include <rstd/test/gtest.hpp>
import licompto;

using namespace rstd::prelude;
using namespace rstd::literals;
using licompto::decode_brotli;

namespace
{
// Brotli 1.2.1, quality 11.
constexpr auto compressed = "\x1b\x40\x00\xe0\x8d\x54\xb5\xbf\x16\x7a\x93\xa3\x53\x69\x6c\x30"
                            "\x91\x03\xf6\xbe\xd4\x43\x3c\x6c\x8c\xbd\x6f\x42\xd8\x2d\x53\x33"
                            "\x97\xbc\x2e\xf0\xa8\xf1\xa2\xfa\x91\x02"_bytes;
constexpr auto expected = "compression dictionary Brotli information http://www.example.com/"_bytes;

void expect_decoded(slice<u8> input, slice<u8> plain) {
    auto decoded = decode_brotli(input, plain.len()).unwrap();
    EXPECT_EQ(decoded.as_slice(), plain);
}
} // namespace

TEST(Brotli, DecodesSingleStreamAndMetadata) {
    expect_decoded("\x06"_bytes, ""_bytes);
    expect_decoded("\x2c\x01tag\x03"_bytes, ""_bytes);
    expect_decoded("\x5a\x02tag"_bytes, ""_bytes);
    expect_decoded("\x0b\x05\x80hello world\x03"_bytes, "hello world"_bytes);
    expect_decoded(compressed, expected);
    expect_decoded("\x1b\x3b\x00\x00\x24\xc3\xc4\xc6\xe2\x9b\x20\x46\x03"_bytes,
                   "abcabcabcabcabcabcabcabcabcabcabcabcabcabcabcabcabcabcabcabc"_bytes);
}

TEST(Brotli, KeepsHistoryAndOutputLimitsAcrossBlocks) {
    constexpr auto data = "\x8b\x01\x80"
                          "abcd"
                          "\xb1\x00\x00\x40\x02\x20\x82\x08\x00"_bytes;
    expect_decoded(data, "abcdabcdabcdabcd"_bytes);
    auto error = decode_brotli(data, 15_usize).unwrap_err();
    EXPECT_TRUE(error.is_LimitExceeded());
    EXPECT_EQ(error.output_offset(), 4_u64);
}

TEST(Brotli, TransformsStaticDictionaryWords) {
    expect_decoded("\x62\x00\x00\x00\x44\x50\x08\x12\x10"_bytes, "time"_bytes);
    expect_decoded("\x62\x00\x00\x00\x44\x50\x08\x12\xa6\x01\x01"_bytes, "Life"_bytes);
    expect_decoded("\x62\x01\x00\x00\x44\x50\x04\x13\xaa\x03\x18"_bytes, "APPLICATIONS"_bytes);
    expect_decoded("\x22\x03\x00\x00\x44\x50\x10\x13\xa3\x8a\x01"_bytes,
                   "\xc2\xa0\" style=\"display:none;\">"_bytes);
    expect_decoded("\xc2\x00\x00\x00\x44\x50\x08\x12\xad\x01\x18"_bytes, " Life='"_bytes);
}

TEST(Brotli, EnforcesLimitsAndExactConsumption) {
    for (usize n {}; n < compressed.len(); ++n) {
        auto error = decode_brotli(compressed.subslice(usize(), n), expected.len()).unwrap_err();
        EXPECT_TRUE(error.is_UnexpectedEof());
        EXPECT_EQ(error.input_offset(), n.as_cast<u64>());
    }
    auto limited = decode_brotli(compressed, expected.len() - 1_usize).unwrap_err();
    EXPECT_TRUE(limited.is_LimitExceeded());
    EXPECT_EQ(limited.output_offset(), 0_u64);
    auto trailing = decode_brotli("\x0b\x05\x80hello world\x03\x06"_bytes, 11_usize).unwrap_err();
    EXPECT_TRUE(trailing.is_TrailingData());
    EXPECT_EQ(trailing.input_offset(), 15_u64);
    EXPECT_EQ(trailing.output_offset(), 11_u64);
    EXPECT_TRUE(decode_brotli("\x5a\x02ta"_bytes, 0_usize).unwrap_err().is_UnexpectedEof());
}

TEST(Brotli, RejectsMalformedHeaderPrefixAndReferences) {
    EXPECT_TRUE(decode_brotli("\x11"_bytes, 0_usize).unwrap_err().is_InvalidData());
    EXPECT_TRUE(decode_brotli("\x86"_bytes, 0_usize).unwrap_err().is_InvalidData());
    EXPECT_TRUE(decode_brotli("\x1c"_bytes, 0_usize).unwrap_err().is_InvalidData());
    // Duplicate simple prefix symbols, a short dictionary word, and an invalid transform.
    EXPECT_TRUE(
        decode_brotli("\x62\x00\x00\x00\x54\x50\x10"_bytes, 4_usize).unwrap_err().is_InvalidData());
    EXPECT_TRUE(decode_brotli("\x62\x00\x00\x00\x44\x50\x00\x12\x10"_bytes, 4_usize)
                    .unwrap_err()
                    .is_InvalidData());
    EXPECT_TRUE(decode_brotli("\x62\x00\x00\x00\x44\x50\x08\x12\x30\x00\x00"_bytes, 4_usize)
                    .unwrap_err()
                    .is_InvalidData());
}

TEST(Brotli, UsesSharedAllocatorAndReleasesTables) {
    using rstd::alloc::BudgetAllocator;
    using rstd::alloc::SharedAllocator;
    auto small   = BudgetAllocator<>::try_make(16_usize).unwrap();
    auto refused = decode_brotli(compressed, expected.len(), SharedAllocator::make(small.clone()));
    EXPECT_TRUE(refused.unwrap_err().is_Allocation());
    EXPECT_EQ(small.statistics().live_bytes, 0_usize);
    auto budget = BudgetAllocator<>::try_make(64_usize * 1024_usize).unwrap();
    {
        auto result =
            decode_brotli(compressed, expected.len(), SharedAllocator::make(budget.clone()))
                .unwrap();
        EXPECT_EQ(result.as_slice(), expected);
        EXPECT_EQ(budget.statistics().live_bytes, result.capacity());
    }
    EXPECT_EQ(budget.statistics().live_bytes, 0_usize);
}

TEST(Brotli, ResumesCompressedAndRawStreamsWithMovingPrefixes) {
    const auto check = [](slice<u8> data, slice<u8> plain, bool preview) {
        auto decoder = licompto::BrotliDecoder::make(plain.len()).unwrap();
        bool partial = false;
        for (usize i {}; i <= data.len(); ++i) {
            Vec<u8> prefix;
            prefix.extend_from_slice(data.subslice(usize(), i));
            auto out = decoder.advance(prefix.as_slice());
            ASSERT_TRUE(out.is_ok());
            EXPECT_EQ(*out, plain.subslice(usize(), out->len()));
            partial |= i < data.len() && ! out->is_empty();
        }
        if (preview) EXPECT_TRUE(partial);
        ASSERT_TRUE(decoder.advance(data, licompto::InputEnd::End).is_ok());
        auto output = rstd::move(decoder).take_output().unwrap();
        EXPECT_EQ(output.as_slice(), plain);
    };
    check(compressed, expected, true);
    check("\x0b\x05\x80hello world\x03"_bytes, "hello world"_bytes, true);
    check("\x8b\x01\x80"
          "abcd"
          "\xb1\x00\x00\x40\x02\x20\x82\x08\x00"_bytes,
          "abcdabcdabcdabcd"_bytes,
          true);
    check("\x2c\x01tag\x03"_bytes, ""_bytes, false);
}

TEST(Brotli, ValidatesEndAfterProgress) {
    auto decoder = licompto::BrotliDecoder::make(11_usize).unwrap();
    auto bytes   = "\x0b\x05\x80hello world"_bytes;
    EXPECT_EQ(decoder.advance(bytes).unwrap(), "hello world"_bytes);
    EXPECT_TRUE(decoder.advance(bytes, licompto::InputEnd::End).unwrap_err().is_UnexpectedEof());
    EXPECT_TRUE(decoder.advance(bytes).unwrap_err().is_InvalidState());
    auto trailing = licompto::BrotliDecoder::make(11_usize).unwrap();
    ASSERT_TRUE(trailing.advance("\x06"_bytes).is_ok());
    EXPECT_TRUE(trailing.advance("\x06\x00"_bytes).unwrap_err().is_TrailingData());
}
