module licompto:brotli.dictionary;
import :types;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace licompto::brotli
{
// RFC 7932 Appendix A, identical to the Brotli Authors' dictionary (LICENSE-BROTLI).
constexpr rstd::uint8_t dictionary[] = {
#embed "dictionary.bin"
};
static_assert(sizeof(dictionary) == 122784);

constexpr auto context_0 = "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x04\x04\x00\x00\x04\x00\x00"
                           "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
                           "\x08\x0c\x10\x0c\x0c\x14\x0c\x10\x18\x1c\x0c\x0c\x20\x0c\x24\x0c"
                           "\x2c\x2c\x2c\x2c\x2c\x2c\x2c\x2c\x2c\x2c\x20\x20\x18\x28\x1c\x0c"
                           "\x0c\x30\x34\x34\x34\x30\x34\x34\x34\x30\x34\x34\x34\x34\x34\x30"
                           "\x34\x34\x34\x34\x34\x30\x34\x34\x34\x34\x34\x18\x0c\x1c\x0c\x0c"
                           "\x0c\x38\x3c\x3c\x3c\x38\x3c\x3c\x3c\x38\x3c\x3c\x3c\x3c\x3c\x38"
                           "\x3c\x3c\x3c\x3c\x3c\x38\x3c\x3c\x3c\x3c\x3c\x18\x0c\x1c\x0c\x00"
                           "\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01"
                           "\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01"
                           "\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01"
                           "\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01\x00\x01"
                           "\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03"
                           "\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03"
                           "\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03"
                           "\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03\x02\x03"_bytes;
constexpr auto context_1 = "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
                           "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
                           "\x00\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
                           "\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x01\x01\x01\x01\x01\x01"
                           "\x01\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02"
                           "\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x01\x01\x01\x01\x01"
                           "\x01\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03"
                           "\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x01\x01\x01\x01\x00"
                           "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
                           "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
                           "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
                           "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
                           "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
                           "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
                           "\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02"
                           "\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02"_bytes;
constexpr auto context_2 = "\x00\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
                           "\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02"
                           "\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02"
                           "\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02\x02"
                           "\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03"
                           "\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03"
                           "\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03"
                           "\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03\x03"
                           "\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04"
                           "\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04"
                           "\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04"
                           "\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04\x04"
                           "\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05"
                           "\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05"
                           "\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05\x05"
                           "\x06\x06\x06\x06\x06\x06\x06\x06\x06\x06\x06\x06\x06\x06\x06\x07"_bytes;

enum class WordOp
{
    Identity,
    FermentFirst,
    FermentAll,
    OmitFirst,
    OmitLast
};
struct Transform {
    slice<u8> prefix, suffix;
    WordOp    op;
    unsigned  omit;
};

// RFC 7932, Appendix B. CRC-32 0x3d965f81.
constexpr array<Transform, 121> transforms {
    Transform { ""_bytes, ""_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, " "_bytes, WordOp::Identity, 0u },
    Transform { " "_bytes, " "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitFirst, 1u },
    Transform { ""_bytes, " "_bytes, WordOp::FermentFirst, 0u },
    Transform { ""_bytes, " the "_bytes, WordOp::Identity, 0u },
    Transform { " "_bytes, ""_bytes, WordOp::Identity, 0u },
    Transform { "s "_bytes, " "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, " of "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ""_bytes, WordOp::FermentFirst, 0u },
    Transform { ""_bytes, " and "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitFirst, 2u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitLast, 1u },
    Transform { ", "_bytes, " "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ", "_bytes, WordOp::Identity, 0u },
    Transform { " "_bytes, " "_bytes, WordOp::FermentFirst, 0u },
    Transform { ""_bytes, " in "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, " to "_bytes, WordOp::Identity, 0u },
    Transform { "e "_bytes, " "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "\""_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "."_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "\">"_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "\n"_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitLast, 3u },
    Transform { ""_bytes, "]"_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, " for "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitFirst, 3u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitLast, 2u },
    Transform { ""_bytes, " a "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, " that "_bytes, WordOp::Identity, 0u },
    Transform { " "_bytes, ""_bytes, WordOp::FermentFirst, 0u },
    Transform { ""_bytes, ". "_bytes, WordOp::Identity, 0u },
    Transform { "."_bytes, ""_bytes, WordOp::Identity, 0u },
    Transform { " "_bytes, ", "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitFirst, 4u },
    Transform { ""_bytes, " with "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "'"_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, " from "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, " by "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitFirst, 5u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitFirst, 6u },
    Transform { " the "_bytes, ""_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitLast, 4u },
    Transform { ""_bytes, ". The "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ""_bytes, WordOp::FermentAll, 0u },
    Transform { ""_bytes, " on "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, " as "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, " is "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitLast, 7u },
    Transform { ""_bytes, "ing "_bytes, WordOp::OmitLast, 1u },
    Transform { ""_bytes, "\n\t"_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ":"_bytes, WordOp::Identity, 0u },
    Transform { " "_bytes, ". "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "ed "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitFirst, 9u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitFirst, 7u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitLast, 6u },
    Transform { ""_bytes, "("_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ", "_bytes, WordOp::FermentFirst, 0u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitLast, 8u },
    Transform { ""_bytes, " at "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "ly "_bytes, WordOp::Identity, 0u },
    Transform { " the "_bytes, " of "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitLast, 5u },
    Transform { ""_bytes, ""_bytes, WordOp::OmitLast, 9u },
    Transform { " "_bytes, ", "_bytes, WordOp::FermentFirst, 0u },
    Transform { ""_bytes, "\""_bytes, WordOp::FermentFirst, 0u },
    Transform { "."_bytes, "("_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, " "_bytes, WordOp::FermentAll, 0u },
    Transform { ""_bytes, "\">"_bytes, WordOp::FermentFirst, 0u },
    Transform { ""_bytes, "=\""_bytes, WordOp::Identity, 0u },
    Transform { " "_bytes, "."_bytes, WordOp::Identity, 0u },
    Transform { ".com/"_bytes, ""_bytes, WordOp::Identity, 0u },
    Transform { " the "_bytes, " of the "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "'"_bytes, WordOp::FermentFirst, 0u },
    Transform { ""_bytes, ". This "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ","_bytes, WordOp::Identity, 0u },
    Transform { "."_bytes, " "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "("_bytes, WordOp::FermentFirst, 0u },
    Transform { ""_bytes, "."_bytes, WordOp::FermentFirst, 0u },
    Transform { ""_bytes, " not "_bytes, WordOp::Identity, 0u },
    Transform { " "_bytes, "=\""_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "er "_bytes, WordOp::Identity, 0u },
    Transform { " "_bytes, " "_bytes, WordOp::FermentAll, 0u },
    Transform { ""_bytes, "al "_bytes, WordOp::Identity, 0u },
    Transform { " "_bytes, ""_bytes, WordOp::FermentAll, 0u },
    Transform { ""_bytes, "='"_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "\""_bytes, WordOp::FermentAll, 0u },
    Transform { ""_bytes, ". "_bytes, WordOp::FermentFirst, 0u },
    Transform { " "_bytes, "("_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "ful "_bytes, WordOp::Identity, 0u },
    Transform { " "_bytes, ". "_bytes, WordOp::FermentFirst, 0u },
    Transform { ""_bytes, "ive "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "less "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "'"_bytes, WordOp::FermentAll, 0u },
    Transform { ""_bytes, "est "_bytes, WordOp::Identity, 0u },
    Transform { " "_bytes, "."_bytes, WordOp::FermentFirst, 0u },
    Transform { ""_bytes, "\">"_bytes, WordOp::FermentAll, 0u },
    Transform { " "_bytes, "='"_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ","_bytes, WordOp::FermentFirst, 0u },
    Transform { ""_bytes, "ize "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "."_bytes, WordOp::FermentAll, 0u },
    Transform { "\xc2\xa0"_bytes, ""_bytes, WordOp::Identity, 0u },
    Transform { " "_bytes, ","_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, "=\""_bytes, WordOp::FermentFirst, 0u },
    Transform { ""_bytes, "=\""_bytes, WordOp::FermentAll, 0u },
    Transform { ""_bytes, "ous "_bytes, WordOp::Identity, 0u },
    Transform { ""_bytes, ", "_bytes, WordOp::FermentAll, 0u },
    Transform { ""_bytes, "='"_bytes, WordOp::FermentFirst, 0u },
    Transform { " "_bytes, ","_bytes, WordOp::FermentFirst, 0u },
    Transform { " "_bytes, "=\""_bytes, WordOp::FermentAll, 0u },
    Transform { " "_bytes, ", "_bytes, WordOp::FermentAll, 0u },
    Transform { ""_bytes, ","_bytes, WordOp::FermentAll, 0u },
    Transform { ""_bytes, "("_bytes, WordOp::FermentAll, 0u },
    Transform { ""_bytes, ". "_bytes, WordOp::FermentAll, 0u },
    Transform { " "_bytes, "."_bytes, WordOp::FermentAll, 0u },
    Transform { ""_bytes, "='"_bytes, WordOp::FermentAll, 0u },
    Transform { " "_bytes, ". "_bytes, WordOp::FermentAll, 0u },
    Transform { " "_bytes, "=\""_bytes, WordOp::FermentFirst, 0u },
    Transform { " "_bytes, "='"_bytes, WordOp::FermentAll, 0u },
    Transform { " "_bytes, "='"_bytes, WordOp::FermentFirst, 0u },
};
} // namespace licompto::brotli
