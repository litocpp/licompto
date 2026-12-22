module;
#include <rstd/macro.hpp>
export module licompto:brotli;
import :types;
import :huffman;

using namespace rstd::prelude;
using rstd::alloc::SharedAllocator;

namespace licompto::brotli
{
struct Stream;
}

export namespace licompto
{
class BrotliDecoder {
    using Storage = Box<brotli::Stream, SharedAllocator>;
    Option<Storage> stream_;
    explicit BrotliDecoder(Storage state) noexcept;

public:
    BrotliDecoder(BrotliDecoder&&) noexcept;
    auto operator=(BrotliDecoder&&) noexcept -> BrotliDecoder&;
    ~BrotliDecoder();
    static auto make(usize max_output_bytes, SharedAllocator allocator = {})
        -> CodecResult<BrotliDecoder>;
    // The input prefix may move. The returned output prefix is valid until the next call.
    auto advance(slice<u8> prefix, InputEnd end = InputEnd::More) -> CodecResult<slice<u8>>;
    auto take_output() && -> CodecResult<::alloc::vec::Vec<u8, SharedAllocator>>;
};

// Decodes exactly one RFC 7932 stream. The allocator owns the output and temporary tables.
auto decode_brotli(slice<u8> input, usize max_output_bytes, SharedAllocator allocator = {})
    -> CodecResult<::alloc::vec::Vec<u8, SharedAllocator>>;

inline constexpr array<unsigned, 18> brotli_code_length_order { 1u,  2u,  3u,  4u,  0u,  5u,
                                                                17u, 6u,  16u, 7u,  8u,  9u,
                                                                10u, 11u, 12u, 13u, 14u, 15u };
// Bits::read(n) returns Result<unsigned, E> with an E::InvalidData() constructor.
template<typename Bits>
auto read_prefix_symbol(Bits& bits, const CanonicalHuffmanView<15>& table)
    -> decltype(bits.read(1)) {
    using Failure = typename decltype(bits.read(1))::error_type;
    if (table.symbol_count() == 1)
        return Ok(table.lookup(table.max_length(), 0).unwrap().to_primitive());
    unsigned code = 0;
    for (unsigned length = 1; length <= table.max_length(); ++length) {
        code = (code << 1) | rstd_try(bits.read(1));
        if (auto symbol = table.lookup(length, code)) return Ok(symbol->to_primitive());
    }
    return Err(Failure::InvalidData());
}

// The alphabet is implicit for a single symbol. The destination is initially all zeros.
template<typename Bits>
auto read_brotli_prefix_lengths(Bits& bits, mut_ref<unsigned[]> lengths) ->
    typename decltype(bits.read(1))::template rebind<empty> {
    using Failure = typename decltype(bits.read(1))::error_type;
    if (lengths.len() == usize() || lengths.len() > usize(65536))
        return Err(Failure::InvalidData());
    if (lengths.len() == usize(1)) {
        lengths[usize()] = 1;
        return Ok(empty {});
    }
    const auto skip = rstd_try(bits.read(2));
    if (skip == 1) {
        const auto      count = 1 + rstd_try(bits.read(2));
        const auto      width = 32u - u32(static_cast<unsigned>(lengths.len().to_primitive()) - 1)
                                          .leading_zeros()
                                          .to_primitive();
        array<usize, 4> indices {};
        for (unsigned i = 0; i < count; ++i) {
            const auto index = usize(rstd_try(bits.read(width)));
            if (index >= lengths.len() || lengths[index]) return Err(Failure::InvalidData());
            indices[usize(i)] = index;
            lengths[index]    = count < 3 ? 1 : 2;
        }
        if (count == 3) lengths[indices[usize(0)]] = 1;
        if (count == 4 && rstd_try(bits.read(1))) {
            lengths[indices[usize(0)]] = 1;
            lengths[indices[usize(2)]] = 3;
            lengths[indices[usize(3)]] = 3;
        }
        return Ok(empty {});
    }
    auto read_code_length = [&]() -> decltype(bits.read(1)) {
        switch (rstd_try(bits.read(2))) {
        case 0: return Ok(0u);
        case 1: return Ok(4u);
        case 2: return Ok(3u);
        default:
            if (! rstd_try(bits.read(1))) return Ok(2u);
            return Ok(rstd_try(bits.read(1)) ? 5u : 1u);
        }
    };

    array<unsigned, 18> meta_lengths {};
    int                 space = 32;
    for (usize i(skip); i < brotli_code_length_order.len() && space > 0; ++i) {
        const auto size = rstd_try(read_code_length());
        if (size) space -= 32 >> size;
        meta_lengths[usize(brotli_code_length_order[i])] = size;
    }
    array<u16, 18> storage {};
    auto           parsed =
        CanonicalHuffmanView<15>::from_lengths(meta_lengths.as_slice(), storage.as_mut_slice(), 5);
    if (parsed.is_err() || (! parsed->complete() && parsed->symbol_count() != 1))
        return Err(Failure::InvalidData());

    space                 = 1 << 15;
    unsigned last_nonzero = 8;
    unsigned repeated = 0, repeat = 0;
    usize    next {};
    while (space > 0 && next < lengths.len()) {
        const auto token  = rstd_try(read_prefix_symbol(bits, *parsed));
        unsigned   length = token, count = 1;
        if (token < 16) {
            repeat = 0;
            if (length) last_nonzero = length;
        } else {
            const auto extra = token - 14;
            length           = token == 16 ? last_nonzero : 0;
            if (length != repeated) repeat = 0;
            repeated            = length;
            const auto previous = repeat;
            // Consecutive repeat tokens extend the same run.
            if (repeat) repeat = (repeat - 2) << extra;
            repeat += 3 + rstd_try(bits.read(extra));
            count = repeat - previous;
        }
        if (usize(count) > lengths.len() - next) return Err(Failure::InvalidData());
        if (length) space -= static_cast<int>(count << (15 - length));
        for (unsigned i = 0; i < count; ++i) lengths[next++] = length;
    }
    if (space != 0) return Err(Failure::InvalidData());
    return Ok(empty {});
}

} // namespace licompto
