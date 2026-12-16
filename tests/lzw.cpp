#include <rstd/test/gtest.hpp>
import licompto;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace
{
constexpr usize working_limit(32 * 1024);

struct CodeWriter {
    Vec<u8>  bytes;
    unsigned buffered {}, bits {};

    void push(unsigned code, unsigned width) {
        buffered |= code << bits;
        bits += width;
        while (bits >= 8) {
            bytes.push(u8(buffered & 255u));
            buffered >>= 8;
            bits -= 8;
        }
    }

    auto finish() && -> Vec<u8> {
        if (bits != 0) bytes.push(u8(buffered));
        return rstd::move(bytes);
    }
};

void expect_fragmented(slice<u8> encoded, slice<u8> expected) {
    auto decoder =
        licompto::LzwDecoder::make(u8(2), u64(expected.len().to_primitive()), working_limit)
            .unwrap();
    Vec<u8>      output;
    array<u8, 1> byte {};
    usize        offset {};
    for (;;) {
        auto remaining = encoded.len() - offset;
        auto count     = rstd::cmp::min(remaining, usize(1));
        auto progress  = decoder.process(encoded.subslice(offset, count),
                                         byte.as_mut_slice(),
                                         count == remaining ? licompto::InputEnd::End
                                                            : licompto::InputEnd::More);
        ASSERT_TRUE(progress.is_ok());
        auto step = progress.unwrap();
        offset += step.consumed;
        if (step.written != usize()) output.push(byte[usize()]);
        if (step.status == licompto::StreamStatus::StreamEnd) break;
        ASSERT_TRUE(step.consumed != usize() || step.written != usize());
    }
    EXPECT_EQ(offset, encoded.len());
    EXPECT_EQ(output.as_slice(), expected);
}
} // namespace

TEST(Lzw, ReadsSelfReferentialCodesAcrossInputAndOutputBoundaries) {
    CodeWriter writer;
    writer.push(4, 3);
    writer.push(0, 3);
    writer.push(6, 3);
    writer.push(7, 3);
    writer.push(8, 4);
    writer.push(5, 4);
    auto encoded = rstd::move(writer).finish();
    expect_fragmented(encoded.as_slice(), "\0\0\0\0\0\0\0\0\0\0"_bytes);
}

TEST(Lzw, KeepsMixedPrefixesInOrderAcrossShortWrites) {
    CodeWriter writer;
    writer.push(4, 3);
    writer.push(1, 3);
    writer.push(2, 3);
    writer.push(6, 3);
    writer.push(8, 4);
    writer.push(7, 4);
    writer.push(5, 4);
    auto           encoded  = rstd::move(writer).finish();
    constexpr auto expected = "\x01\x02\x01\x02\x01\x02\x01\x02\x01"_bytes;
    expect_fragmented(encoded.as_slice(), expected);

    auto decoder = licompto::LzwDecoder::make(u8(2), u64(9), working_limit).unwrap();
    auto paused  = decoder.process(encoded.as_slice(), {}).unwrap();
    ASSERT_TRUE(paused.status == licompto::StreamStatus::NeedOutput);
    EXPECT_EQ(paused.written, usize());
    EXPECT_EQ(paused.consumed, usize(1));
    array<u8, 9> output {};
    auto rest = encoded.as_slice().subslice(paused.consumed, encoded.len() - paused.consumed);
    auto done = decoder.process(rest, output.as_mut_slice(), licompto::InputEnd::End).unwrap();
    EXPECT_TRUE(done.status == licompto::StreamStatus::StreamEnd);
    EXPECT_EQ(done.written, expected.len());
    EXPECT_EQ(output.as_slice(), expected);
}

TEST(Lzw, RejectsOldCodesAfterClearAtTheExactOffsets) {
    CodeWriter writer;
    writer.push(4, 3);
    writer.push(1, 3);
    writer.push(2, 3);
    writer.push(6, 3);
    writer.push(4, 4);
    writer.push(6, 3);
    auto          encoded = rstd::move(writer).finish();
    auto          decoder = licompto::LzwDecoder::make(u8(2), u64(10), working_limit).unwrap();
    array<u8, 10> output {};
    auto          result = decoder.process(encoded.as_slice(), output.as_mut_slice());
    ASSERT_TRUE(result.is_err());
    const auto& error = result.unwrap_err();
    EXPECT_TRUE(error.is_InvalidData());
    EXPECT_EQ(error.input_offset(), u64(3));
    EXPECT_EQ(error.output_offset(), u64(4));
    auto again = decoder.process({}, {});
    ASSERT_TRUE(again.is_err());
    EXPECT_TRUE(again.unwrap_err().is_InvalidState());
    EXPECT_EQ(again.unwrap_err().output_offset(), u64(4));
}

TEST(Lzw, ExpandsTheLongestPrefixAcrossBuffers) {
    CodeWriter writer;
    writer.push(4, 3);
    writer.push(1, 3);
    unsigned width = 3;
    for (unsigned code = 6; code < 4096; ++code) {
        if (code == (1u << width)) ++width;
        writer.push(code, width);
    }
    writer.push(5, 12);
    auto            encoded = rstd::move(writer).finish();
    constexpr usize expected(4091 * 4092 / 2);
    auto            decoder =
        licompto::LzwDecoder::make(u8(2), u64(expected.to_primitive()), working_limit).unwrap();
    array<u8, 4096> output {};
    usize           offset {}, total {};
    for (;;) {
        auto step = decoder
                        .process(encoded.as_slice().subslice(offset, encoded.len() - offset),
                                 output.as_mut_slice(),
                                 licompto::InputEnd::End)
                        .unwrap();
        offset += step.consumed;
        total += step.written;
        ASSERT_TRUE(step.written > usize());
        EXPECT_EQ(output[step.written - usize(1)], u8(1));
        if (step.status == licompto::StreamStatus::StreamEnd) break;
        ASSERT_TRUE(step.status == licompto::StreamStatus::NeedOutput);
    }
    EXPECT_EQ(total, expected);
    EXPECT_EQ(offset, encoded.len());
}

TEST(Lzw, GrowsToTwelveBitsAndDefersClearOnFullDictionary) {
    CodeWriter writer;
    Vec<u8>    expected;
    writer.push(4, 3);
    for (unsigned width = 3; width <= 12; ++width) {
        // With two literal bits, three literals precede width four. Each later
        // width accounts for half of its code space before the next increase.
        unsigned count = width == 3 ? 3 : 1u << (width - 1);
        if (width == 12) count += 8;
        for (unsigned i = 0; i < count; ++i) {
            const auto symbol = expected.len().to_primitive() & 1u;
            writer.push(unsigned(symbol), width);
            expected.push(u8(symbol));
        }
    }
    writer.push(6, 12);
    expected.push(u8());
    expected.push(u8(1));
    writer.push(4, 12);
    writer.push(3, 3);
    expected.push(u8(3));
    writer.push(5, 3);
    auto encoded = rstd::move(writer).finish();
    expect_fragmented(encoded.as_slice(), expected.as_slice());
}

TEST(Lzw, FinishesAtEndCodeWithAnExactlyFilledOutput) {
    auto         decoder = licompto::LzwDecoder::make(u8(2), u64(1), working_limit).unwrap();
    array<u8, 1> output {};
    auto         result =
        decoder.process("\x44\x01tail"_bytes, output.as_mut_slice(), licompto::InputEnd::End);
    ASSERT_TRUE(result.is_ok());
    auto progress = result.unwrap();
    EXPECT_EQ(progress.consumed, usize(2));
    EXPECT_EQ(progress.written, usize(1));
    EXPECT_TRUE(progress.status == licompto::StreamStatus::StreamEnd);
    EXPECT_EQ(output[usize()], u8());

    auto after = decoder.process("tail"_bytes, {}).unwrap();
    EXPECT_TRUE(after.status == licompto::StreamStatus::StreamEnd);
    EXPECT_EQ(after.consumed, usize());
}

TEST(Lzw, OutputSizeStopsBeforeTheNextCode) {
    auto         decoder = licompto::LzwDecoder::make(
                               u8(2), u64(1), working_limit, {}, licompto::LzwTermination::OutputSize)
                               .unwrap();
    array<u8, 2> output {};
    auto         progress =
        decoder.process("\xcc\x01"_bytes, output.as_mut_slice(), licompto::InputEnd::End).unwrap();
    EXPECT_TRUE(progress.status == licompto::StreamStatus::StreamEnd);
    EXPECT_EQ(progress.consumed, usize(1));
    EXPECT_EQ(progress.written, usize(1));
    EXPECT_EQ(output[usize()], u8(1));
    auto after = decoder.process("tail"_bytes, {}).unwrap();
    EXPECT_TRUE(after.status == licompto::StreamStatus::StreamEnd);
    EXPECT_EQ(after.consumed, usize());

    auto empty = licompto::LzwDecoder::make(
                     u8(2), u64(), working_limit, {}, licompto::LzwTermination::OutputSize)
                     .unwrap();
    auto zero  = empty.process("tail"_bytes, {}).unwrap();
    EXPECT_TRUE(zero.status == licompto::StreamStatus::StreamEnd);
    EXPECT_EQ(zero.consumed, usize());
    EXPECT_EQ(zero.written, usize());
}

TEST(Lzw, OutputSizeStopsWithinAnExpansionAcrossBuffers) {
    // Clear, 1, 6 expands to three ones.
    auto         decoder = licompto::LzwDecoder::make(
                               u8(2), u64(2), working_limit, {}, licompto::LzwTermination::OutputSize)
                               .unwrap();
    array<u8, 1> output {};
    auto         first = decoder.process("\x8c\x01"_bytes, output.as_mut_slice()).unwrap();
    ASSERT_TRUE(first.status == licompto::StreamStatus::NeedOutput);
    EXPECT_EQ(first.consumed, usize(2));
    EXPECT_EQ(first.written, usize(1));
    EXPECT_EQ(output[usize()], u8(1));
    auto last = decoder.process({}, output.as_mut_slice(), licompto::InputEnd::End).unwrap();
    EXPECT_TRUE(last.status == licompto::StreamStatus::StreamEnd);
    EXPECT_EQ(last.consumed, usize());
    EXPECT_EQ(last.written, usize(1));
    EXPECT_EQ(output[usize()], u8(1));

    auto         strict = licompto::LzwDecoder::make(u8(2), u64(2), working_limit).unwrap();
    array<u8, 2> pair {};
    auto         excess = strict.process("\x8c\x01"_bytes, pair.as_mut_slice());
    ASSERT_TRUE(excess.is_err());
    EXPECT_TRUE(excess.unwrap_err().is_LimitExceeded());
}

TEST(Lzw, OutputSizeRejectsAnEarlyEndCode) {
    auto         decoder = licompto::LzwDecoder::make(
                               u8(2), u64(2), working_limit, {}, licompto::LzwTermination::OutputSize)
                               .unwrap();
    array<u8, 2> output {};
    auto         short_stream = decoder.process("\x4c\x01"_bytes, output.as_mut_slice());
    ASSERT_TRUE(short_stream.is_err());
    EXPECT_TRUE(short_stream.unwrap_err().is_InvalidData());
}

TEST(Lzw, ReportsTruncationInvalidCodeAndLimits) {
    auto working = licompto::LzwDecoder::make(u8(2), u64(1), usize(1));
    ASSERT_TRUE(working.is_err());
    EXPECT_TRUE(working.unwrap_err().is_LimitExceeded());
    auto width = licompto::LzwDecoder::make(u8(1), u64(1), working_limit);
    ASSERT_TRUE(width.is_err());
    EXPECT_TRUE(width.unwrap_err().is_InvalidOptions());

    array<u8, 2> output {};
    auto         truncated = licompto::LzwDecoder::make(u8(2), u64(1), working_limit).unwrap();
    auto         short_input =
        truncated.process("\x04"_bytes, output.as_mut_slice(), licompto::InputEnd::End);
    ASSERT_TRUE(short_input.is_err());
    const auto& short_error = short_input.unwrap_err();
    EXPECT_TRUE(short_error.is_UnexpectedEof());
    EXPECT_EQ(short_error.input_offset(), u64(1));

    auto invalid  = licompto::LzwDecoder::make(u8(2), u64(1), working_limit).unwrap();
    auto bad_code = invalid.process("\x3c"_bytes, output.as_mut_slice());
    ASSERT_TRUE(bad_code.is_err());
    EXPECT_TRUE(bad_code.unwrap_err().is_InvalidData());

    auto too_much = licompto::LzwDecoder::make(u8(2), u64(), working_limit).unwrap();
    auto exceeded = too_much.process("\x44\x01"_bytes, {}, licompto::InputEnd::End);
    ASSERT_TRUE(exceeded.is_err());
    EXPECT_TRUE(exceeded.unwrap_err().is_LimitExceeded());
}

TEST(Lzw, ChargesAndReleasesStateThroughTheSuppliedAllocator) {
    using rstd::alloc::BudgetAllocator;
    using rstd::alloc::SharedAllocator;
    auto small   = BudgetAllocator<>::try_make(usize(1)).unwrap();
    auto refused = licompto::LzwDecoder::make(
        u8(2), u64(1), working_limit, SharedAllocator::make(small.clone()));
    ASSERT_TRUE(refused.is_err());
    EXPECT_TRUE(refused.unwrap_err().is_Allocation());
    EXPECT_EQ(small.statistics().live_bytes, usize());

    auto budget = BudgetAllocator<>::try_make(working_limit).unwrap();
    {
        auto       original = licompto::LzwDecoder::make(
                                  u8(2), u64(1), working_limit, SharedAllocator::make(budget.clone()))
                                  .unwrap();
        const auto live     = budget.statistics().live_bytes;
        ASSERT_TRUE(live > usize());
        auto moved = rstd::move(original);
        EXPECT_EQ(budget.statistics().live_bytes, live);
        array<u8, 1> output {};
        auto         result =
            moved.process("\x44\x01"_bytes, output.as_mut_slice(), licompto::InputEnd::End);
        ASSERT_TRUE(result.is_ok());
        EXPECT_TRUE(result.unwrap().status == licompto::StreamStatus::StreamEnd);
    }
    EXPECT_EQ(budget.statistics().live_bytes, usize());
}
