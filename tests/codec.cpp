#include <rstd/test/gtest.hpp>
import licompto;
import rstd;
using namespace rstd::prelude;
using namespace rstd::literals;

TEST(CanonicalHuffman, SupportsOrderedSymbolsAndIncompleteCodes) {
    using Codes = licompto::CanonicalHuffman<4>;
    const array<unsigned, 2> counts { 1u, 1u };
    const array<unsigned, 2> symbols { 93u, 7u };
    auto table = Codes::from_counts(counts.as_slice(), symbols.as_slice()).unwrap();
    EXPECT_FALSE(table.complete());
    EXPECT_EQ(table.max_length(), 2u);
    EXPECT_EQ(table.lookup(1, 0).unwrap(), u32(93));
    EXPECT_EQ(table.lookup(2, 2).unwrap(), u32(7));
    EXPECT_TRUE(table.lookup(2, 3).is_none());

    const array<unsigned, 2> oversubscribed { 2u, 1u };
    const array<unsigned, 3> symbols3 { 93u, 7u, 5u };
    EXPECT_TRUE(Codes::from_counts(oversubscribed.as_slice(), symbols3.as_slice()).is_err());
    EXPECT_TRUE(Codes::from_counts(counts.as_slice(), symbols3.as_slice()).is_err());
}

TEST(CanonicalHuffman, BuildsCompleteCodesFromIndexedLengths) {
    using Codes = licompto::CanonicalHuffman<4>;
    const array<unsigned, 4> lengths { 2u, 1u, 0u, 2u };
    auto                     table = Codes::from_lengths(lengths.as_slice()).unwrap();
    EXPECT_TRUE(table.complete());
    EXPECT_EQ(table.symbol_count(), 3u);
    EXPECT_EQ(table.lookup(1, 0).unwrap(), u32(1));
    EXPECT_EQ(table.lookup(2, 2).unwrap(), u32(0));
    EXPECT_EQ(table.lookup(2, 3).unwrap(), u32(3));
    EXPECT_TRUE(Codes::from_lengths(lengths.as_slice(), 1).is_err());
}

TEST(CanonicalHuffmanView, StoresOnlyAssignedSymbols) {
    using Codes = licompto::CanonicalHuffmanView<15>;
    array<unsigned, 2328> lengths {};
    lengths[usize(17)]   = 2;
    lengths[usize(300)]  = 1;
    lengths[usize(2327)] = 2;
    array<u16, 4> storage { u16(), u16(), u16(), u16(42) };
    auto          table = Codes::from_lengths(lengths.as_slice(), storage.as_mut_slice()).unwrap();
    EXPECT_TRUE(table.complete());
    EXPECT_EQ(table.symbol_count(), 3u);
    EXPECT_EQ(table.max_length(), 2u);
    EXPECT_EQ(table.lookup(1, 0).unwrap(), u32(300));
    EXPECT_EQ(table.lookup(2, 2).unwrap(), u32(17));
    EXPECT_EQ(table.lookup(2, 3).unwrap(), u32(2327));
    EXPECT_EQ(storage[usize(3)], u16(42));
}

TEST(CanonicalHuffmanView, ValidatesBeforeWritingStorage) {
    using Codes = licompto::CanonicalHuffmanView<15>;
    const array<unsigned, 3> valid { 1u, 2u, 2u };
    const array<unsigned, 3> oversubscribed { 1u, 1u, 1u };
    array<u16, 3>            storage { u16(41), u16(42), u16(43) };
    auto                     short_buffer = storage.as_mut_slice().subslice(usize(), usize(2));
    EXPECT_TRUE(Codes::from_lengths(valid.as_slice(), short_buffer).is_err());
    EXPECT_TRUE(Codes::from_lengths(valid.as_slice(), storage.as_mut_slice(), 1).is_err());
    EXPECT_TRUE(Codes::from_lengths(oversubscribed.as_slice(), storage.as_mut_slice()).is_err());
    EXPECT_EQ(storage[usize()], u16(41));
    EXPECT_EQ(storage[usize(1)], u16(42));
    EXPECT_EQ(storage[usize(2)], u16(43));
}

template<typename E, typename D>
void check_roundtrip() {
    auto bytes   = licompto::compress<E>("hello hello hello hello hello"_bytes).unwrap();
    auto decoded = licompto::decompress<D>(bytes.as_slice(), { { u64(1024) } }).unwrap();
    EXPECT_EQ(decoded.as_slice(), "hello hello hello hello hello"_bytes);
}
TEST(Deflate, Roundtrip) {
    check_roundtrip<licompto::DeflateEncoder, licompto::DeflateDecoder>();
}
TEST(Zlib, Roundtrip) {
    check_roundtrip<licompto::ZlibEncoder, licompto::ZlibDecoder>();
}
TEST(Gzip, Roundtrip) {
    check_roundtrip<licompto::GzipEncoder, licompto::GzipDecoder>();
}

TEST(Zlib, TrailerAdler32) {
    auto stream = licompto::compress<licompto::ZlibEncoder>("123456789"_bytes).unwrap();
    EXPECT_EQ(stream.as_slice().subslice(stream.len() - usize(4), usize(4)),
              "\x09\x1e\x01\xde"_bytes);

    stream[stream.len() - usize(1)] = u8(0xdf);
    auto decoded = licompto::decompress<licompto::ZlibDecoder>(stream.as_slice(), { { u64(9) } });
    ASSERT_TRUE(decoded.is_err());
    const auto error = decoded.unwrap_err();
    EXPECT_TRUE(error.is_ChecksumMismatch());
    EXPECT_EQ(error.input_offset(), u64(stream.len().to_primitive()));
    EXPECT_EQ(error.output_offset(), u64(9));
}

TEST(Gzip, TrailerCrc32AndSize) {
    const auto stream = licompto::compress<licompto::GzipEncoder>("123456789"_bytes).unwrap();
    EXPECT_EQ(stream.as_slice().subslice(stream.len() - usize(8), usize(8)),
              "\x26\x39\xf4\xcb\x09\x00\x00\x00"_bytes);
}

template<typename E, typename D>
void chunks(usize chunk, usize capacity, licompto::EncodeOptions options = {}) {
    Vec<u8> input;
    for (unsigned i = 0; i < 70000; ++i)
        input.push(u8(static_cast<rstd::uint8_t>((i * 31 + i / 257) % 251)));
    auto          encoder = E::make(options).unwrap();
    Vec<u8>       compressed;
    array<u8, 17> buffer;
    usize         position {};
    for (unsigned call = 0;; ++call) {
        ASSERT_TRUE(call < 1000000);
        auto remaining = input.len() - position;
        auto count     = remaining < chunk ? remaining : chunk;
        auto step      = encoder.process(input.as_slice().subslice(position, count),
                                         buffer.as_mut_slice().subslice(usize(), capacity),
                                         count == remaining ? licompto::EncodeAction::Finish
                                                            : licompto::EncodeAction::Continue);
        ASSERT_TRUE(step.is_ok());
        auto p = step.unwrap();
        ASSERT_TRUE(p.consumed <= count && p.written <= capacity);
        for (usize i {}; i < p.written; ++i) compressed.push(buffer[i]);
        position += p.consumed;
        if (p.status == licompto::StreamStatus::StreamEnd) break;
    }
    EXPECT_EQ(encoder.total_in(), u64(input.len().to_primitive()));
    auto    decoder = D::make({ { u64(input.len().to_primitive()) } }).unwrap();
    Vec<u8> decoded;
    position = usize();
    for (unsigned call = 0;; ++call) {
        ASSERT_TRUE(call < 1000000);
        auto remaining = compressed.len() - position;
        auto count     = remaining < chunk ? remaining : chunk;
        auto step      = decoder.process(compressed.as_slice().subslice(position, count),
                                         buffer.as_mut_slice().subslice(usize(), capacity),
                                         count == remaining ? licompto::InputEnd::End
                                                            : licompto::InputEnd::More);
        ASSERT_TRUE(step.is_ok());
        auto p = step.unwrap();
        ASSERT_TRUE(p.consumed <= count && p.written <= capacity);
        for (usize i {}; i < p.written; ++i) decoded.push(buffer[i]);
        position += p.consumed;
        if (p.status == licompto::StreamStatus::StreamEnd) break;
    }
    EXPECT_EQ(decoded.as_slice(), input.as_slice());
    EXPECT_EQ(decoder.total_out(), u64(input.len().to_primitive()));
}
TEST(Deflate, IncrementalAndCrossBlock) {
    chunks<licompto::DeflateEncoder, licompto::DeflateDecoder>(usize(1), usize(1));
}
TEST(Zlib, IncrementalAndCrossBlock) {
    chunks<licompto::ZlibEncoder, licompto::ZlibDecoder>(usize(31), usize(7));
}
TEST(Gzip, IncrementalAndCrossBlock) {
    chunks<licompto::GzipEncoder, licompto::GzipDecoder>(usize(53), usize(17));
}
TEST(Zlib, StoredIncrementalAndCrossBlock) {
    chunks<licompto::ZlibEncoder, licompto::ZlibDecoder>(
        usize(31), usize(7), { .compression = licompto::Compression::None });
}

TEST(Deflate, StoredLimitsAfterOutputExhaustion) {
    const auto   input   = "hello"_bytes;
    const auto   stream  = "\x01\x05\x00\xfa\xffhello"_bytes;
    auto         encoder = licompto::DeflateEncoder::make(
                               { .compression = licompto::Compression::None, .max_output_bytes = u64(8) })
                               .unwrap();
    array<u8, 8> encoded;
    const auto   encoding =
        encoder.process(input, encoded.as_mut_slice(), licompto::EncodeAction::Finish).unwrap();
    EXPECT_EQ(encoding.status, licompto::StreamStatus::NeedOutput);
    EXPECT_EQ(encoding.consumed, usize(5));
    EXPECT_EQ(encoding.written, usize(8));
    EXPECT_EQ(encoded.as_slice(), stream.subslice(usize(), usize(8)));
    auto encode_limit = encoder.process({}, encoded.as_mut_slice(), licompto::EncodeAction::Finish);
    ASSERT_TRUE(encode_limit.is_err());
    const auto encode_error = encode_limit.unwrap_err();
    EXPECT_TRUE(encode_error.is_LimitExceeded());
    EXPECT_EQ(encode_error.input_offset(), u64(5));
    EXPECT_EQ(encode_error.output_offset(), u64(8));

    auto         decoder = licompto::DeflateDecoder::make({ { u64(3) } }).unwrap();
    array<u8, 3> decoded;
    const auto   decoding =
        decoder.process(stream, decoded.as_mut_slice(), licompto::InputEnd::End).unwrap();
    EXPECT_EQ(decoding.status, licompto::StreamStatus::NeedOutput);
    EXPECT_EQ(decoding.consumed, usize(8));
    EXPECT_EQ(decoding.written, usize(3));
    EXPECT_EQ(decoded.as_slice(), "hel"_bytes);
    auto decode_limit = decoder.process(
        stream.subslice(usize(8), usize(2)), decoded.as_mut_slice(), licompto::InputEnd::End);
    ASSERT_TRUE(decode_limit.is_err());
    const auto decode_error = decode_limit.unwrap_err();
    EXPECT_TRUE(decode_error.is_LimitExceeded());
    EXPECT_EQ(decode_error.input_offset(), u64(8));
    EXPECT_EQ(decode_error.output_offset(), u64(3));
}

TEST(Deflate, InvalidTruncatedAndLimits) {
    auto invalid = licompto::decompress<licompto::DeflateDecoder>("\x07"_bytes, { { u64(100) } });
    ASSERT_TRUE(invalid.is_err());
    EXPECT_TRUE(invalid.unwrap_err().is_InvalidData());
    EXPECT_EQ(invalid.unwrap_err().input_offset(), u64(1));
    EXPECT_EQ(invalid.unwrap_err().output_offset(), u64());
    auto bad_length = licompto::decompress<licompto::DeflateDecoder>("\x01\x01\x00\x00\x00"_bytes,
                                                                     { { u64(100) } });
    ASSERT_TRUE(bad_length.is_err());
    auto compressed  = licompto::compress<licompto::DeflateEncoder>("123456789"_bytes).unwrap();
    auto short_input = compressed.as_slice().subslice(usize(), compressed.len() - usize(1));
    auto truncated = licompto::decompress<licompto::DeflateDecoder>(short_input, { { u64(100) } });
    ASSERT_TRUE(truncated.is_err());
    EXPECT_TRUE(truncated.unwrap_err().is_UnexpectedEof());
    auto limited =
        licompto::decompress<licompto::DeflateDecoder>(compressed.as_slice(), { { u64(8) } });
    ASSERT_TRUE(limited.is_err());
    EXPECT_TRUE(limited.unwrap_err().is_LimitExceeded());
    EXPECT_EQ(limited.unwrap_err().output_offset(), u64(8));
    licompto::EncodeOptions options;
    options.max_output_bytes = u64(1);
    EXPECT_TRUE(licompto::compress<licompto::GzipEncoder>("abc"_bytes, options).is_err());
}

TEST(Zlib, DictionaryRequestCarriesIdAndPositions) {
    auto result = licompto::decompress<licompto::ZlibDecoder>("\x78\x20\x12\x34\x56\x78"_bytes,
                                                              { { u64(100) } });
    ASSERT_TRUE(result.is_err());
    const auto& error = result.unwrap_err();
    ASSERT_TRUE(error.is_DictionaryRequired());
    EXPECT_EQ(error.as_DictionaryRequired().dictionary_id, u32(0x12345678));
    EXPECT_EQ(error.input_offset(), u64(6));
    EXPECT_EQ(error.output_offset(), u64());
    EXPECT_TRUE(rstd::as<rstd::error::Error>(error).source().is_none());
    EXPECT_EQ(
        rstd::format("{}", error),
        "compression error preset dictionary required at input 6, output 0 (dictionary 305419896)"_str);
}

TEST(Gzip, TailChecksumAndMembers) {
    auto bytes    = licompto::compress<licompto::GzipEncoder>("first"_bytes).unwrap();
    auto original = bytes.len();
    bytes.push(u8('!'));
    EXPECT_TRUE(
        licompto::decompress<licompto::GzipDecoder>(bytes.as_slice(), { { u64(100) } }).is_err());
    auto prefix =
        licompto::decompress_prefix<licompto::GzipDecoder>(bytes.as_slice(), { { u64(100) } })
            .unwrap();
    EXPECT_EQ(prefix.consumed, original);
    bytes.pop();
    auto second = licompto::compress<licompto::GzipEncoder>("second"_bytes).unwrap();
    for (auto b : second) bytes.push(b);
    auto both = licompto::decompress<licompto::MultiGzipDecoder>(bytes.as_slice(), { { u64(100) } })
                    .unwrap();
    EXPECT_EQ(both.as_slice(), "firstsecond"_bytes);
    auto limited = licompto::decompress<licompto::MultiGzipDecoder>(
        bytes.as_slice(), { { u64(100), u64(1000), u64(1) } });
    ASSERT_TRUE(limited.is_err());
    EXPECT_TRUE(limited.unwrap_err().is_LimitExceeded());
    bytes[bytes.len() - usize(8)] = bytes[bytes.len() - usize(8)] ^ u8(1);
    EXPECT_TRUE(licompto::decompress<licompto::MultiGzipDecoder>(bytes.as_slice(), { { u64(100) } })
                    .is_err());
}

TEST(Deflate, ZeroOutputAndMoveState) {
    auto encoded = licompto::compress<licompto::DeflateEncoder>("abc"_bytes).unwrap();
    auto decoder = licompto::DeflateDecoder::make({ { u64(3) } }).unwrap();
    auto blocked = decoder.process(encoded.as_slice(), {}, licompto::InputEnd::End).unwrap();
    EXPECT_EQ(blocked.written, usize());
    EXPECT_EQ(blocked.status, licompto::StreamStatus::NeedOutput);
    auto state = rstd::move(decoder);
    EXPECT_TRUE(decoder.process({}, {}).is_err());
    auto input = encoded.as_slice().subslice(blocked.consumed, encoded.len() - blocked.consumed);
    array<u8, 3> output;
    auto complete = state.process(input, output.as_mut_slice(), licompto::InputEnd::End).unwrap();
    EXPECT_EQ(complete.status, licompto::StreamStatus::StreamEnd);
    EXPECT_EQ(output.as_slice(), "abc"_bytes);
    auto empty         = licompto::compress<licompto::DeflateEncoder>({}).unwrap();
    auto empty_decoder = licompto::DeflateDecoder::make({ { u64(0) } }).unwrap();
    EXPECT_EQ(empty_decoder.process(empty.as_slice(), {}, licompto::InputEnd::End).unwrap().status,
              licompto::StreamStatus::StreamEnd);
}

TEST(Deflate, FixedEndCodeKeepsFollowingByte) {
    const auto input = "\x9b\x30\x71\xd2\xe4\x29\x53\x01\xff"_bytes;
    auto decoded     = licompto::decompress_prefix<licompto::DeflateDecoder>(input, { { u64(6) } });
    ASSERT_TRUE(decoded.is_ok());
    EXPECT_EQ(decoded.unwrap().bytes.as_slice(), "\x90\x91\x92\x93\x94\x95"_bytes);
    EXPECT_EQ(decoded.unwrap().consumed, usize(8));
}

TEST(Deflate, FastLookupReturnsUnusedWholeBytes) {
    const auto     input   = "\x9b\x30\x71\xd2\xe4\x29\x53\x01unused bytes"_bytes;
    auto           decoder = licompto::DeflateDecoder::make({ { u64(512) } }).unwrap();
    array<u8, 512> output;
    auto step = decoder.process(input, output.as_mut_slice(), licompto::InputEnd::End).unwrap();
    EXPECT_EQ(step.status, licompto::StreamStatus::StreamEnd);
    EXPECT_EQ(step.consumed, usize(8));
    EXPECT_EQ(step.written, usize(6));
    EXPECT_EQ(output.as_slice().subslice(usize(), step.written), "\x90\x91\x92\x93\x94\x95"_bytes);
}

TEST(Deflate, FastLookupReadsMatchExtraBits) {
    const auto     input    = "\x4b\x4c\x4a\x4e\x49\x4d\x4b\xcf\x20\x96\x06\x00"
                              "unused bytes"_bytes;
    const auto     expected = "abcdefghabcdefghabcdefghabcdefghabcdefghabcdefgh"_bytes;
    auto           decoder  = licompto::DeflateDecoder::make({ { u64(512) } }).unwrap();
    array<u8, 512> output;
    auto step = decoder.process(input, output.as_mut_slice(), licompto::InputEnd::End).unwrap();
    EXPECT_EQ(step.status, licompto::StreamStatus::StreamEnd);
    EXPECT_EQ(step.consumed, usize(12));
    EXPECT_EQ(step.written, expected.len());
    EXPECT_EQ(output.as_slice().subslice(usize(), step.written), expected);
}

TEST(Deflate, FastLookupKeepsReservedCodeErrorOffsets) {
    const array<slice<u8>, 2> inputs {
        "\x4b\x1c\x03"
        "unused bytes"_bytes,
        "\x4b\x04\x3e"
        "unused bytes"_bytes,
    };
    for (auto input : inputs) {
        auto           decoder = licompto::DeflateDecoder::make({ { u64(512) } }).unwrap();
        array<u8, 512> output;
        auto result = decoder.process(input, output.as_mut_slice(), licompto::InputEnd::End);
        ASSERT_TRUE(result.is_err());
        const auto error = result.unwrap_err();
        EXPECT_TRUE(error.is_InvalidData());
        EXPECT_EQ(error.input_offset(), u64(3));
        EXPECT_EQ(error.output_offset(), u64(1));
    }
}

TEST(Deflate, LongCodesReplaceFixedPrefixTable) {
    const auto input = "\x8a\x00\x14\x80\x07\x48\x92\x24\x49\x92\x24\x81\xc4\xa2\xe6\x91"
                       "\xf5\xff\x0f\x17\xfe\xf7\x3f\xff"_bytes;
    auto decoded = licompto::decompress_prefix<licompto::DeflateDecoder>(input, { { u64(512) } });
    ASSERT_TRUE(decoded.is_ok());
    EXPECT_EQ(decoded.unwrap().bytes.as_slice(), "X\t"_bytes);
    EXPECT_EQ(decoded.unwrap().consumed, usize(23));
}

TEST(Deflate, ResumesOverlappingMatchFromPreviousOutput) {
    const auto    input   = "\x4b\x4c\x4a\x4e\x1c\x45\xc4\x21\x00"_bytes;
    auto          decoder = licompto::DeflateDecoder::make({ { u64(300) }, 8 }).unwrap();
    array<u8, 13> first;
    auto part = decoder.process(input, first.as_mut_slice(), licompto::InputEnd::End).unwrap();
    ASSERT_EQ(part.status, licompto::StreamStatus::NeedOutput);
    ASSERT_EQ(part.written, usize(13));

    array<u8, 287> second;
    auto           remaining = input.subslice(part.consumed, input.len() - part.consumed);
    auto tail = decoder.process(remaining, second.as_mut_slice(), licompto::InputEnd::End).unwrap();
    EXPECT_EQ(tail.status, licompto::StreamStatus::StreamEnd);
    EXPECT_EQ(tail.written, usize(287));
    EXPECT_EQ(part.consumed + tail.consumed, input.len());
    for (usize i {}; i < first.as_slice().len(); ++i)
        EXPECT_EQ(first[i], "abc"_bytes[i % usize(3)]);
    for (usize i {}; i < second.as_slice().len(); ++i)
        EXPECT_EQ(second[i], "abc"_bytes[(i + part.written) % usize(3)]);
}

TEST(Deflate, EnforcesWindowLimitInsideCurrentOutput) {
    Vec<u8> original;
    for (unsigned i = 0; i < 514; ++i) original.push(u8(static_cast<unsigned char>(i % 257)));
    auto compressed = licompto::compress<licompto::DeflateEncoder>(original.as_slice()).unwrap();
    auto limited =
        licompto::decompress<licompto::DeflateDecoder>(compressed.as_slice(), { { u64(514) }, 8 });
    ASSERT_TRUE(limited.is_err());
    EXPECT_TRUE(limited.unwrap_err().is_InvalidData());
    EXPECT_EQ(limited.unwrap_err().output_offset(), u64(257));
}

TEST(CanonicalHuffman, BuildsBoundedLengthsFromFrequencies) {
    using Codes = licompto::CanonicalHuffman<6, 4>;
    const array<unsigned, 6> counts { 1u, 0u, 1u, 4u, 0xffffffffu, 6u };
    array<unsigned, 6>       lengths {};
    ASSERT_TRUE(Codes::build_lengths(counts.as_slice(), lengths.as_mut_slice(), 3).is_ok());
    EXPECT_EQ(lengths[1_usize], 0u);
    EXPECT_EQ(lengths[4_usize], 2u);
    EXPECT_TRUE(Codes::from_lengths(lengths.as_slice()).unwrap().complete());
    EXPECT_TRUE(Codes::build_lengths(counts.as_slice(), lengths.as_mut_slice(), 2).is_err());
    EXPECT_TRUE(
        Codes::build_lengths(counts.as_slice(), lengths.as_mut_slice().subslice(0_usize, 4_usize))
            .is_err());
}
