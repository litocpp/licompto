module licompto;
import :codec;
import :huffman;
import licrypto;

using namespace rstd::prelude;

namespace licompto
{

using Count = rstd::uint64_t;
using Size  = rstd::size_t;

constexpr array<unsigned, 29> length_base = { 3u,  4u,  5u,  6u,   7u,   8u,   9u,   10u,  11u, 13u,
                                              15u, 17u, 19u, 23u,  27u,  31u,  35u,  43u,  51u, 59u,
                                              67u, 83u, 99u, 115u, 131u, 163u, 195u, 227u, 258u };
constexpr array<unsigned, 29> length_extra   = { 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 1u, 1u,
                                                 1u, 1u, 2u, 2u, 2u, 2u, 3u, 3u, 3u, 3u,
                                                 4u, 4u, 4u, 4u, 5u, 5u, 5u, 5u, 0u };
constexpr array<unsigned, 30> distance_base  = { 1u,    2u,    3u,    4u,     5u,     7u,
                                                 9u,    13u,   17u,   25u,    33u,    49u,
                                                 65u,   97u,   129u,  193u,   257u,   385u,
                                                 513u,  769u,  1025u, 1537u,  2049u,  3073u,
                                                 4097u, 6145u, 8193u, 12289u, 16385u, 24577u };
constexpr array<unsigned, 30> distance_extra = { 0u, 0u, 0u,  0u,  1u,  1u,  2u,  2u,  3u,  3u,
                                                 4u, 4u, 5u,  5u,  6u,  6u,  7u,  7u,  8u,  8u,
                                                 9u, 9u, 10u, 10u, 11u, 11u, 12u, 12u, 13u, 13u };
constexpr array<unsigned, 19> code_order     = { 16u, 17u, 18u, 0u, 8u,  7u, 9u,  6u, 10u, 5u,
                                                 11u, 4u,  12u, 3u, 13u, 2u, 14u, 1u, 15u };

enum class Run
{
    Input,
    Output,
    Done,
    Error
};

struct Call {
    slice<u8>     input;
    mut_ref<u8[]> output;
    Count&        total_in;
    Count&        total_out;
    Count         max_output;
    Size          consumed = 0;
    Size          written  = 0;
    bool          failed   = false;
    Error         error    = Error::InvalidData();

    void fail(Error value) {
        failed = true;
        error  = rstd::move(value);
    }
    auto byte(unsigned& value) -> bool {
        if (consumed == input.len().to_primitive()) return false;
        if (total_in == ~Count(0)) {
            fail(Error::LimitExceeded());
            return false;
        }
        value = input[usize(consumed++)].to_primitive();
        ++total_in;
        return true;
    }
    auto space() -> bool {
        if (written == output.len().to_primitive()) return false;
        if (total_out >= max_output) {
            fail(Error::LimitExceeded());
            return false;
        }
        return true;
    }
    auto emit(unsigned value) -> bool {
        if (! space()) return false;
        output[usize(written++)] = u8(static_cast<unsigned char>(value));
        ++total_out;
        return true;
    }
    auto output_capacity() const -> Count {
        return rstd::min(Count(output.len().to_primitive() - written), max_output - total_out);
    }
    void write(const void* source, Size count) {
        [[unsafe]] { __builtin_memcpy(output.as_raw_ptr() + written, source, count); }
        written += count;
        total_out += count;
    }
};

enum class HuffmanAlphabet
{
    LiteralLength,
    Distance,
    CodeLength
};

template<unsigned Symbols, unsigned PrefixBits, HuffmanAlphabet Alphabet>
struct Huffman {
    static constexpr unsigned prefix_size = 1u << PrefixBits;

    struct Entry {
        rstd::uint32_t symbol : 9 {};
        rstd::uint32_t length : 4 {};
        rstd::uint32_t extra : 4 {};
        rstd::uint32_t base : 15 {};
    };
    static_assert(sizeof(Entry) == sizeof(rstd::uint32_t));

    CanonicalHuffman<Symbols, 15> codes;
    array<Entry, prefix_size>     prefix;

    auto build(slice<unsigned> lengths, bool empty, bool single, unsigned limit = 15) -> bool {
        auto built = decltype(codes)::from_lengths(lengths, limit);
        if (built.is_err()) return false;
        codes            = built.unwrap();
        auto       count = codes.symbol_count();
        const auto valid =
            count == 0 ? empty
                       : codes.complete() || (single && count == 1 && codes.max_length() == 1);
        if (! valid) return false;
        if (! codes.complete() || codes.max_length() > PrefixBits)
            for (auto& entry : prefix) entry = {};
        codes.visit_codes(PrefixBits, [&](unsigned symbol, unsigned length, unsigned code) {
            const auto reversed =
                unsigned(__builtin_bitreverse16(static_cast<rstd::uint16_t>(code))) >>
                (16 - length);
            Entry entry { symbol, length };
            if constexpr (Alphabet == HuffmanAlphabet::LiteralLength) {
                if (symbol >= 257 && symbol <= 285) {
                    const auto index = usize(symbol - 257);
                    entry.extra      = length_extra[index];
                    entry.base       = length_base[index];
                }
            } else if constexpr (Alphabet == HuffmanAlphabet::Distance) {
                if (symbol < 30) {
                    const auto index = usize(symbol);
                    entry.extra      = distance_extra[index];
                    entry.base       = distance_base[index];
                }
            }
            for (auto i = reversed; i < prefix_size; i += 1u << length) prefix[usize(i)] = entry;
        });
        return true;
    }
};

struct RawInflate {
    static constexpr unsigned window_size = 32768;
    static constexpr unsigned window_mask = window_size - 1;

    enum class State
    {
        Header,
        StoredLength,
        Stored,
        DynamicHeader,
        CodeLengths,
        Lengths,
        Repeat,
        Codes,
        Literal,
        LengthExtra,
        Distance,
        DistanceExtra,
        Copy,
        Done
    };
    State                  state     = State::Header;
    Count                  bits      = 0;
    unsigned               bit_count = 0;
    array<u8, window_size> window {};
    unsigned               position = 0, history = 0, window_limit = window_size;
    array<unsigned, 288>   literal_lengths {};
    array<unsigned, 32>    distance_lengths {};
    array<unsigned, 320>   lengths {};
    Huffman<288, 9, HuffmanAlphabet::LiteralLength> literal_tree;
    Huffman<32, 6, HuffmanAlphabet::Distance>       distance_tree;
    Huffman<19, 7, HuffmanAlphabet::CodeLength>     code_tree;
    unsigned                                        symbol_code = 0, symbol_length = 0;
    unsigned                                        hlit = 0, hdist = 0, hclen = 0, index = 0;
    unsigned repeat = 0, length = 0, distance = 0, symbol = 0;
    bool     final_block = false;

    void reset(unsigned limit = window_size) {
        state       = State::Header;
        bits        = 0;
        bit_count   = 0;
        position    = 0;
        history     = 0;
        symbol_code = symbol_length = 0;
        window_limit                = limit;
    }
    auto take(Call& c, unsigned size, unsigned& value) -> bool {
        while (bit_count < size) {
            unsigned byte;
            if (! c.byte(byte)) return false;
            bits |= Count(byte) << bit_count;
            bit_count += 8;
        }
        value = static_cast<unsigned>(bits & ((Count(1) << size) - 1));
        bits >>= size;
        bit_count -= size;
        return true;
    }
    template<unsigned Symbols, unsigned PrefixBits, HuffmanAlphabet Alphabet>
    auto read_symbol(Call& c, const Huffman<Symbols, PrefixBits, Alphabet>& tree) -> int {
        if (symbol_length == 0) {
            // Look ahead without consuming any bytes past the matched symbol.
            auto lookahead     = bits;
            auto available     = bit_count;
            auto end           = c.input.len().to_primitive();
            auto lookahead_end = c.consumed;
            while (available < PrefixBits && lookahead_end < end) {
                lookahead |= Count(c.input[usize(lookahead_end++)].to_primitive()) << available;
                available += 8;
            }
            const auto entry = tree.prefix[usize(lookahead & (tree.prefix_size - 1))];
            if (entry.length != 0 && entry.length <= available) {
                auto count = entry.length <= bit_count ? 0u : (entry.length - bit_count + 7u) / 8u;
                if (count <= ~Count(0) - c.total_in) {
                    auto committed = bit_count + count * 8;
                    bits           = (lookahead & ((Count(1) << committed) - 1)) >> entry.length;
                    bit_count      = committed - entry.length;
                    c.consumed += count;
                    c.total_in += count;
                    return entry.symbol;
                }
            }
        }
        while (symbol_length < tree.codes.max_length()) {
            unsigned bit;
            if (! take(c, 1, bit)) return -1;
            symbol_code = (symbol_code << 1) | bit;
            ++symbol_length;
            auto decoded = tree.codes.lookup(symbol_length, symbol_code);
            if (decoded.is_some()) {
                symbol_code = symbol_length = 0;
                return static_cast<int>(decoded.unwrap().to_primitive());
            }
        }
        c.fail(Error::InvalidData());
        return -2;
    }
    auto has_history(unsigned back, Size produced) const noexcept -> bool {
        return back <= window_limit && (back <= history || back - history <= produced);
    }
    void copy_match_bytes(rstd::byte* out, Size produced, unsigned offset, unsigned count) const {
        auto remaining = count;
        // The match distance and capacity were checked before entering the copy.
        [[unsafe]] {
            if (offset > produced) {
                const auto  back  = offset - static_cast<unsigned>(produced);
                const auto  start = (position + window_size - back) & window_mask;
                const auto  older = rstd::min(remaining, back);
                const auto  first = rstd::min(older, window_size - start);
                const auto* ring  = window.as_slice().as_raw_ptr();
                __builtin_memcpy(out, ring + start, first);
                if (older != first) __builtin_memcpy(out + first, ring, older - first);
                out += older;
                remaining -= older;
            }
            if (remaining != 0) {
                if (remaining <= offset) {
                    __builtin_memcpy(out, out - offset, remaining);
                } else if (offset == 1) {
                    __builtin_memset(out, static_cast<unsigned char>(out[-1]), remaining);
                } else {
                    __builtin_memcpy(out, out - offset, offset);
                    for (auto copied = offset; copied < remaining;) {
                        const auto size = rstd::min(copied, remaining - copied);
                        __builtin_memcpy(out + copied, out, size);
                        copied += size;
                    }
                }
            }
        }
    }
    void copy_match(Call& c, Size output_begin, unsigned count) {
        [[unsafe]] {
            copy_match_bytes(
                c.output.as_raw_ptr() + c.written, c.written - output_begin, distance, count);
        }
        c.written += count;
        c.total_out += count;
        length -= count;
    }
    void save_history(const Call& c, Size produced) {
        if (produced == 0) return;
        const auto saved = static_cast<unsigned>(rstd::min(produced, Size(window_limit)));
        position         = (position + static_cast<unsigned>(produced & window_mask)) & window_mask;
        const auto start = (position + window_size - saved) & window_mask;
        const auto first = rstd::min(saved, window_size - start);
        [[unsafe]] {
            auto*       ring = window.as_mut_slice().as_raw_ptr();
            const auto* tail = c.output.as_ref().as_raw_ptr() + c.written - saved;
            __builtin_memcpy(ring + start, tail, first);
            if (first != saved) __builtin_memcpy(ring, tail + first, saved - first);
        }
        history = rstd::min(history + saved, window_limit);
    }
    void fixed() {
        for (unsigned i = 0; i < 288; ++i)
            literal_lengths[usize(i)] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        for (auto& value : distance_lengths) value = 5;
        literal_tree.build(literal_lengths.as_slice().subslice(usize(), usize(288)), false, false);
        distance_tree.build(distance_lengths.as_slice().subslice(usize(), usize(32)), false, false);
    }
    void fast_codes(Call& c, Size output_begin) {
        constexpr Size read_size = sizeof(Count);
        constexpr Size max_match = 258;
        const auto     read_capacity =
            rstd::min(Count(c.input.len().to_primitive() - c.consumed), ~Count(0) - c.total_in);
        const auto write_capacity =
            rstd::min(Count(c.output.len().to_primitive() - c.written), c.max_output - c.total_out);
        if (symbol_length != 0 || bit_count >= 8 || read_capacity < read_size ||
            write_capacity < max_match)
            return;

        auto       input_position  = c.consumed;
        auto       output_position = c.written;
        auto       hold            = bits;
        auto       held            = bit_count;
        const auto last_read       = input_position + static_cast<Size>(read_capacity) - read_size;
        const auto last_write = output_position + static_cast<Size>(write_capacity) - max_match;
        // Each iteration has room for one bounded word read and the longest legal match.
        [[unsafe]] {
            const auto* input     = c.input.as_raw_ptr();
            auto*       output    = c.output.as_raw_ptr();
            const auto* literals  = literal_tree.prefix.as_slice().as_raw_ptr();
            const auto* distances = distance_tree.prefix.as_slice().as_raw_ptr();
            while (input_position <= last_read && output_position <= last_write) {
                if (held < 48) {
                    Count next;
                    __builtin_memcpy(&next, input + input_position, read_size);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
                    next = __builtin_bswap64(next);
#endif
                    const auto refill = (56u - held) & ~7u;
                    hold |= (next & ((Count(1) << refill) - 1)) << held;
                    input_position += refill / 8;
                    held += refill;
                }
                const auto literal = literals[hold & (literal_tree.prefix_size - 1)];
                if (literal.length == 0 || literal.symbol == 256 || literal.symbol > 285) break;
                auto used = unsigned(literal.length);
                if (literal.symbol < 256) {
                    output[output_position++] = static_cast<rstd::byte>(literal.symbol);
                } else {
                    const auto match_length =
                        literal.base + unsigned((hold >> used) & ((1u << literal.extra) - 1));
                    used += literal.extra;
                    const auto entry = distances[(hold >> used) & (distance_tree.prefix_size - 1)];
                    if (entry.length == 0 || entry.symbol >= 30) break;
                    used += entry.length;
                    const auto match_distance =
                        entry.base + unsigned((hold >> used) & ((1u << entry.extra) - 1));
                    used += entry.extra;
                    const auto produced = output_position - output_begin;
                    if (! has_history(match_distance, produced)) break;
                    copy_match_bytes(
                        output + output_position, produced, match_distance, match_length);
                    output_position += match_length;
                }
                hold >>= used;
                held -= used;
            }
        }
        // Return unused whole bytes to the caller's buffer, including a potential trailer.
        input_position -= held / 8;
        bit_count = held % 8;
        bits      = hold & ((Count(1) << bit_count) - 1);
        c.total_in += input_position - c.consumed;
        c.total_out += output_position - c.written;
        c.consumed = input_position;
        c.written  = output_position;
    }
    auto run(Call& c) -> Run {
        const auto output_begin = c.written;
        const auto result       = decode_blocks(c, output_begin);
        if (! c.failed && (result == Run::Input || result == Run::Output))
            save_history(c, c.written - output_begin);
        return result;
    }
    auto decode_blocks(Call& c, Size output_begin) -> Run {
        unsigned value = 0;
        for (;;) {
            switch (state) {
            case State::Header:
                if (! take(c, 3, value)) return Run::Input;
                final_block = (value & 1) != 0;
                switch (value >> 1) {
                case 0:
                    bits      = 0;
                    bit_count = 0;
                    state     = State::StoredLength;
                    break;
                case 1:
                    fixed();
                    state = State::Codes;
                    break;
                case 2: state = State::DynamicHeader; break;
                default: c.fail(Error::InvalidData()); return Run::Error;
                }
                break;
            case State::StoredLength:
                if (! take(c, 32, value)) return Run::Input;
                if (((value & 65535u) ^ 65535u) != (value >> 16)) {
                    c.fail(Error::InvalidData());
                    return Run::Error;
                }
                length = value & 65535u;
                state  = State::Stored;
                break;
            case State::Stored:
                while (length != 0) {
                    if (! c.space()) return Run::Output;
                    const auto available = c.input.len().to_primitive() - c.consumed;
                    if (available == 0) return Run::Input;
                    const auto input_quota = ~Count(0) - c.total_in;
                    if (input_quota == 0) {
                        c.fail(Error::LimitExceeded());
                        return Run::Input;
                    }
                    const auto input_capacity = rstd::min(Count(available), input_quota);
                    const auto capacity       = rstd::min(input_capacity, c.output_capacity());
                    const auto count = static_cast<unsigned>(rstd::min(Count(length), capacity));
                    [[unsafe]] { c.write(c.input.as_raw_ptr() + c.consumed, count); }
                    c.consumed += count;
                    c.total_in += count;
                    length -= count;
                }
                state = final_block ? State::Done : State::Header;
                break;
            case State::DynamicHeader:
                if (! take(c, 14, value)) return Run::Input;
                hlit  = (value & 31) + 257;
                hdist = ((value >> 5) & 31) + 1;
                hclen = (value >> 10) + 4;
                if (hlit > 286) {
                    c.fail(Error::InvalidData());
                    return Run::Error;
                }
                for (unsigned i = 0; i < 19; ++i) lengths[usize(i)] = 0;
                index = 0;
                state = State::CodeLengths;
                break;
            case State::CodeLengths:
                while (index < hclen) {
                    if (! take(c, 3, value)) return Run::Input;
                    lengths[usize(code_order[usize(index++)])] = value;
                }
                if (! code_tree.build(
                        lengths.as_slice().subslice(usize(), usize(19)), false, false, 7)) {
                    c.fail(Error::InvalidData());
                    return Run::Error;
                }
                index = 0;
                state = State::Lengths;
                break;
            case State::Lengths:
                if (index == hlit + hdist) {
                    if (lengths[usize(256)] == 0 ||
                        ! literal_tree.build(
                            lengths.as_slice().subslice(usize(), usize(hlit)), false, true) ||
                        ! distance_tree.build(
                            lengths.as_slice().subslice(usize(hlit), usize(hdist)), true, true)) {
                        c.fail(Error::InvalidData());
                        return Run::Error;
                    }
                    state = State::Codes;
                    break;
                }
                {
                    auto next = read_symbol(c, code_tree);
                    if (next < 0) return next == -1 ? Run::Input : Run::Error;
                    if (next < 16) {
                        lengths[usize(index++)] = static_cast<unsigned>(next);
                        break;
                    }
                    if (next == 16 && index == 0) {
                        c.fail(Error::InvalidData());
                        return Run::Error;
                    }
                    repeat = static_cast<unsigned>(next);
                    state  = State::Repeat;
                }
                break;
            case State::Repeat:
                if (! take(c, repeat == 16 ? 2 : repeat == 17 ? 3 : 7, value)) return Run::Input;
                value += repeat == 18 ? 11 : 3;
                if (value > hlit + hdist - index) {
                    c.fail(Error::InvalidData());
                    return Run::Error;
                }
                {
                    auto previous = repeat == 16 ? lengths[usize(index - 1)] : 0;
                    while (value-- != 0) lengths[usize(index++)] = previous;
                }
                state = State::Lengths;
                break;
            case State::Codes: {
                fast_codes(c, output_begin);
                auto next = read_symbol(c, literal_tree);
                if (next < 0) return next == -1 ? Run::Input : Run::Error;
                symbol = static_cast<unsigned>(next);
                if (symbol < 256) {
                    if (c.emit(symbol)) continue;
                    state = State::Literal;
                    return Run::Output;
                }
                if (symbol == 256) {
                    state = final_block ? State::Done : State::Header;
                    break;
                }
                if (symbol > 285) {
                    c.fail(Error::InvalidData());
                    return Run::Error;
                }
                symbol -= 257;
                state = State::LengthExtra;
            } break;
            case State::Literal:
                if (! c.emit(symbol)) return Run::Output;
                state = State::Codes;
                break;
            case State::LengthExtra:
                if (! take(c, length_extra[usize(symbol)], value)) return Run::Input;
                length = length_base[usize(symbol)] + value;
                state  = State::Distance;
                break;
            case State::Distance: {
                auto next = read_symbol(c, distance_tree);
                if (next < 0) return next == -1 ? Run::Input : Run::Error;
                if (next >= 30) {
                    c.fail(Error::InvalidData());
                    return Run::Error;
                }
                symbol = static_cast<unsigned>(next);
                state  = State::DistanceExtra;
            } break;
            case State::DistanceExtra:
                if (! take(c, distance_extra[usize(symbol)], value)) return Run::Input;
                distance = distance_base[usize(symbol)] + value;
                if (! has_history(distance, c.written - output_begin)) {
                    c.fail(Error::InvalidData());
                    return Run::Error;
                }
                state = State::Copy;
                break;
            case State::Copy:
                while (length != 0) {
                    if (! c.space()) return Run::Output;
                    auto count = rstd::min(Count(length), c.max_output - c.total_out);
                    count      = rstd::min(count, Count(c.output.len().to_primitive() - c.written));
                    copy_match(c, output_begin, static_cast<unsigned>(count));
                }
                state = State::Codes;
                break;
            case State::Done:
                bits      = 0;
                bit_count = 0;
                return Run::Done;
            }
        }
    }
};

struct Token {
    unsigned short value;
    unsigned short distance;
};
struct RleCode {
    unsigned symbol;
    unsigned extra;
    unsigned size;
};

constexpr auto length_symbols = [] {
    array<unsigned char, 259> symbols {};
    unsigned                  symbol = 0;
    for (unsigned size = 3; size <= 258; ++size) {
        if (symbol + 1 < length_base.len().to_primitive() && size == length_base[usize(symbol + 1)])
            ++symbol;
        symbols[usize(size)] = static_cast<unsigned char>(symbol);
    }
    return symbols;
}();

auto distance_symbol(unsigned size) -> unsigned {
    const auto offset = size - 1;
    if (offset < 4) return offset;
    const auto highest = 31u - u32(offset).leading_zeros().to_primitive();
    return 2 * highest + ((offset >> (highest - 1)) & 1);
}

void make_lengths(slice<unsigned>     frequencies,
                  unsigned            size,
                  unsigned            limit,
                  mut_ref<unsigned[]> lengths) {
    array<unsigned, 576> weights {};
    array<unsigned, 576> parent {};
    array<unsigned, 288> used {};
    unsigned             count = 0;
    for (unsigned i = 0; i < size; ++i) {
        lengths[usize(i)] = 0;
        if (frequencies[usize(i)] != 0) used[usize(count++)] = i;
        weights[usize(i)] = frequencies[usize(i)];
        parent[usize(i)]  = 0;
    }
    if (count == 0) return;
    if (count == 1) {
        lengths[usize(used[usize(0)])] = 1;
        return;
    }
    auto nodes = size;
    for (unsigned merge = 1; merge < count; ++merge) {
        unsigned a = 576, b = 576;
        for (unsigned i = 0; i < nodes; ++i) {
            if (weights[usize(i)] == 0 || parent[usize(i)] != 0) continue;
            if (a == 576 || weights[usize(i)] < weights[usize(a)]) {
                b = a;
                a = i;
            } else if (b == 576 || weights[usize(i)] < weights[usize(b)])
                b = i;
        }
        weights[usize(nodes)] = weights[usize(a)] + weights[usize(b)];
        parent[usize(nodes)]  = 0;
        parent[usize(a)] = parent[usize(b)] = nodes;
        ++nodes;
    }
    bool overflow = false;
    for (unsigned i = 0; i < count; ++i) {
        unsigned depth = 0, node = used[usize(i)];
        while (parent[usize(node)] != 0) {
            ++depth;
            node = parent[usize(node)];
        }
        lengths[usize(used[usize(i)])] = depth;
        if (depth > limit) overflow = true;
    }
    if (! overflow) return;
    for (unsigned i = 1; i < count; ++i) {
        auto symbol = used[usize(i)];
        auto j      = i;
        while (j != 0 && frequencies[usize(used[usize(j - 1)])] < frequencies[usize(symbol)]) {
            used[usize(j)] = used[usize(j - 1)];
            --j;
        }
        used[usize(j)] = symbol;
    }
    unsigned depth = 0;
    while ((1u << (depth + 1)) <= count) ++depth;
    auto shorter = (1u << (depth + 1)) - count;
    for (unsigned i = 0; i < count; ++i)
        lengths[usize(used[usize(i)])] = i < shorter ? depth : depth + 1;
}

void make_codes(slice<unsigned> lengths, unsigned size, mut_ref<unsigned[]> codes) {
    array<unsigned, 16> counts {};
    array<unsigned, 16> next {};
    unsigned            code = 0;
    for (unsigned i = 0; i < size; ++i) ++counts[usize(lengths[usize(i)])];
    counts[usize(0)] = 0;
    for (unsigned i = 1; i <= 15; ++i) {
        code           = (code + counts[usize(i - 1)]) << 1;
        next[usize(i)] = code;
    }
    for (unsigned i = 0; i < size; ++i) {
        auto     value    = next[usize(lengths[usize(i)])]++;
        unsigned reversed = 0;
        for (unsigned bit = 0; bit < lengths[usize(i)]; ++bit) {
            reversed = (reversed << 1) | (value & 1);
            value >>= 1;
        }
        codes[usize(i)] = reversed;
    }
}

struct RawDeflate {
    array<unsigned char, 65536> data {};
    unsigned                    history = 0, filled = 0;
    array<Token, 32768>         tokens {};
    unsigned                    token_count = 0;
    array<int, 32768>           heads {};
    array<int, 65536>           previous {};
    array<unsigned, 286>        literal_freq {};
    array<unsigned, 30>         distance_freq {};
    array<unsigned, 288>        literal_lengths {};
    array<unsigned, 32>         distance_lengths {};
    array<unsigned, 19>         code_lengths {};
    array<unsigned, 288>        literal_codes {};
    array<unsigned, 32>         distance_codes {};
    array<unsigned, 19>         code_codes {};
    array<RleCode, 640>         rle {};
    unsigned                    rle_count = 0, hlit = 0, hdist = 0, hclen = 0;
    array<unsigned char, 65568> pending {};
    unsigned                    pending_size = 0, pending_position = 0;
    Count                       bits      = 0;
    unsigned                    bit_count = 0;

    void put(unsigned value, unsigned size) {
        bits |= Count(value) << bit_count;
        bit_count += size;
        while (bit_count >= 8) {
            pending[usize(pending_size++)] = static_cast<unsigned char>(bits);
            bits >>= 8;
            bit_count -= 8;
        }
    }
    void align() {
        if (bit_count != 0) pending[usize(pending_size++)] = static_cast<unsigned char>(bits);
        bits      = 0;
        bit_count = 0;
    }
    void byte(unsigned value) {
        pending[usize(pending_size++)] = static_cast<unsigned char>(value);
    }
    void integer(unsigned value, unsigned size, bool big = false) {
        for (unsigned i = 0; i < size; ++i) byte(value >> ((big ? size - 1 - i : i) * 8));
    }
    auto drain(Call& c) -> bool {
        if (pending_position < pending_size) {
            const auto count = static_cast<unsigned>(
                rstd::min(Count(pending_size - pending_position), c.output_capacity()));
            if (count != 0) {
                [[unsafe]] { c.write(pending.data() + pending_position, count); }
                pending_position += count;
            }
            if (pending_position < pending_size) {
                c.space();
                return false;
            }
        }
        pending_position = pending_size = 0;
        return true;
    }
    auto hash(unsigned position) const -> unsigned {
        return ((unsigned(data[usize(position)]) * 251u + data[usize(position + 1)]) * 251u +
                data[usize(position + 2)]) &
               32767u;
    }
    auto insert(unsigned position) -> int {
        const auto key            = usize(hash(position));
        const int  candidate      = heads[key];
        previous[usize(position)] = candidate;
        heads[key]                = static_cast<int>(position);
        return candidate;
    }
    template<typename Word>
    static auto read_match_word(const unsigned char* bytes) noexcept -> Word {
        Word value;
        [[unsafe]] { __builtin_memcpy(&value, bytes, sizeof(value)); }
        return value;
    }
    template<typename Word>
    static auto match_length(const unsigned char* query,
                             const unsigned char* candidate,
                             unsigned             maximum,
                             Count                query_word) -> unsigned {
        unsigned matched = sizeof(Word);
        // The prefix has matched and both positions have maximum readable bytes.
        [[unsafe]] {
            if (maximum - matched >= sizeof(Count)) {
                auto difference = u64(query_word ^ read_match_word<Count>(candidate + matched));
                for (;;) {
                    if (difference != u64()) {
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
                        return matched + difference.trailing_zeros().to_primitive() / 8;
#else
                        return matched + difference.leading_zeros().to_primitive() / 8;
#endif
                    }
                    matched += sizeof(Count);
                    if (maximum - matched < sizeof(Count)) break;
                    difference = u64(read_match_word<Count>(query + matched) ^
                                     read_match_word<Count>(candidate + matched));
                }
            }
            while (matched < maximum && query[matched] == candidate[matched]) ++matched;
        }
        return matched;
    }
    struct MatchSearch {
        int      candidate;
        int      oldest;
        unsigned probes;
        unsigned best = 2, distance = 0;

        auto has_candidate() const noexcept -> bool { return candidate >= oldest && probes != 0; }
    };
    template<typename Word>
    void find_matches(unsigned position, unsigned maximum, MatchSearch& search) const {
        constexpr unsigned width = sizeof(Word);
        [[unsafe]] {
            const auto* bytes  = data.data();
            const auto* query  = bytes + position;
            const auto* chain  = previous.data();
            const auto  prefix = read_match_word<Word>(query);
            const auto  query_word =
                maximum >= sizeof(Count) + width ? read_match_word<Count>(query + width) : Count();
            auto offset = search.best + 1 - width;
            auto suffix = read_match_word<Word>(query + offset);
            do {
                const auto  candidate = search.candidate;
                const auto* match     = bytes + candidate;
                search.candidate      = chain[candidate];
                --search.probes;
                if (read_match_word<Word>(match + offset) == suffix &&
                    read_match_word<Word>(match) == prefix) {
                    const auto count = match_length<Word>(query, match, maximum, query_word);
                    if (count > search.best) {
                        search.best     = count;
                        search.distance = position - static_cast<unsigned>(candidate);
                        if (count == maximum) return;
                        if constexpr (width < sizeof(Count)) {
                            if (count + 1 >= width * 2) return;
                        }
                        offset = count + 1 - width;
                        suffix = read_match_word<Word>(query + offset);
                    }
                }
            } while (search.has_candidate());
        }
    }
    auto find_match(unsigned position, unsigned end, unsigned probes, int candidate) const
        -> Token {
        const auto oldest = position > 32768 ? static_cast<int>(position - 32768) : 0;
        if (candidate < oldest) return {};

        const auto  maximum = end - position < 258 ? end - position : 258;
        MatchSearch search { candidate, oldest, probes };
        find_matches<rstd::uint16_t>(position, maximum, search);
        if (search.has_candidate() && search.best < maximum && search.best >= 3 && search.best < 7)
            find_matches<rstd::uint32_t>(position, maximum, search);
        if (search.has_candidate() && search.best < maximum && search.best >= 7)
            find_matches<Count>(position, maximum, search);
        return { static_cast<unsigned short>(search.best),
                 static_cast<unsigned short>(search.distance) };
    }
    void tokenize(Compression compression) {
        if (history < 3)
            for (auto& head : heads) head = -1;
        for (auto& value : literal_freq) value = 0;
        for (auto& value : distance_freq) value = 0;
        token_count               = 0;
        auto       end            = history + filled;
        const auto first_unhashed = history > 2 ? history - 2 : 0;
        for (unsigned i = first_unhashed; i < history && i + 2 < end; ++i) insert(i);
        auto probes = compression == Compression::Fast   ? 16u
                      : compression == Compression::Best ? 256u
                                                         : 64u;
        for (unsigned i = history; i < end;) {
            const auto match   = i + 2 < end ? find_match(i, end, probes, insert(i)) : Token {};
            unsigned   advance = 1;
            if (match.distance != 0) {
                advance                      = match.value;
                tokens[usize(token_count++)] = match;
                ++literal_freq[usize(257 + length_symbols[usize(advance)])];
                ++distance_freq[usize(distance_symbol(match.distance))];
            } else {
                tokens[usize(token_count++)] = Token { data[usize(i)], 0 };
                ++literal_freq[usize(data[usize(i)])];
            }
            for (unsigned j = 1; j < advance && i + j + 2 < end; ++j) insert(i + j);
            i += advance;
        }
        ++literal_freq[usize(256)];
    }
    void slide_matches(unsigned discard, unsigned keep) {
        const int offset = static_cast<int>(discard);
        for (auto& head : heads) head = head >= offset ? head - offset : -1;
        [[unsafe]] {
            auto* links = previous.data();
            // Retained positions have links up to the last two bytes of the completed block.
            for (unsigned i = 0; i + 2 < keep; ++i) {
                const int link = links[discard + i];
                links[i]       = link >= offset ? link - offset : -1;
            }
        }
    }
    auto cost(slice<unsigned> ll, slice<unsigned> dd) const -> Count {
        Count bits = 0;
        for (usize i {}; i < usize(257); ++i) bits += Count(literal_freq[i]) * ll[i];
        for (usize i {}; i < length_extra.len(); ++i)
            bits += Count(literal_freq[usize(257) + i]) * (ll[usize(257) + i] + length_extra[i]);
        for (usize i {}; i < distance_extra.len(); ++i)
            bits += Count(distance_freq[i]) * (dd[i] + distance_extra[i]);
        return bits;
    }
    void dynamic() {
        make_lengths(literal_freq.as_slice(), 286, 15, literal_lengths.as_mut_slice());
        make_lengths(distance_freq.as_slice(), 30, 15, distance_lengths.as_mut_slice());
        hlit = 286;
        while (hlit > 257 && literal_lengths[usize(hlit - 1)] == 0) --hlit;
        hdist = 30;
        while (hdist > 1 && distance_lengths[usize(hdist - 1)] == 0) --hdist;
        if (hdist == 1 && distance_lengths[usize()] == 0) distance_lengths[usize()] = 1;
        array<unsigned, 318> all {};
        array<unsigned, 19>  frequencies {};
        for (unsigned i = 0; i < hlit; ++i) all[usize(i)] = literal_lengths[usize(i)];
        for (unsigned i = 0; i < hdist; ++i) all[usize(hlit + i)] = distance_lengths[usize(i)];
        rle_count = 0;
        auto add  = [&](unsigned symbol, unsigned extra, unsigned size) {
            rle[usize(rle_count++)] = RleCode { symbol, extra, size };
            ++frequencies[usize(symbol)];
        };
        for (unsigned i = 0; i < hlit + hdist;) {
            auto     value = all[usize(i)];
            unsigned count = 1;
            while (i + count < hlit + hdist && all[usize(i + count)] == value) ++count;
            i += count;
            if (value != 0) {
                add(value, 0, 0);
                --count;
            }
            while (count != 0) {
                if (value == 0 && count >= 11) {
                    auto n = count < 138 ? count : 138;
                    add(18, n - 11, 7);
                    count -= n;
                } else if (value == 0 && count >= 3) {
                    auto n = count < 10 ? count : 10;
                    add(17, n - 3, 3);
                    count -= n;
                } else if (value != 0 && count >= 3) {
                    auto n = count < 6 ? count : 6;
                    add(16, n - 3, 2);
                    count -= n;
                } else {
                    add(value, 0, 0);
                    --count;
                }
            }
        }
        unsigned used = 0;
        for (auto f : frequencies)
            if (f != 0) ++used;
        if (used == 1)
            for (unsigned i = 0; i < 19; ++i)
                if (frequencies[usize(i)] == 0) {
                    frequencies[usize(i)] = 1;
                    break;
                }
        make_lengths(frequencies.as_slice(), 19, 7, code_lengths.as_mut_slice());
        hclen = 19;
        while (hclen > 4 && code_lengths[usize(code_order[usize(hclen - 1)])] == 0) --hclen;
    }
    void write_tokens() {
        make_codes(literal_lengths.as_slice(), 288, literal_codes.as_mut_slice());
        make_codes(distance_lengths.as_slice(), 32, distance_codes.as_mut_slice());
        for (unsigned i = 0; i < token_count; ++i) {
            auto token = tokens[usize(i)];
            if (token.distance == 0)
                put(literal_codes[usize(token.value)], literal_lengths[usize(token.value)]);
            else {
                const auto l = length_symbols[usize(token.value)];
                const auto d = distance_symbol(token.distance);
                put(literal_codes[usize(257 + l)], literal_lengths[usize(257 + l)]);
                put(token.value - length_base[usize(l)], length_extra[usize(l)]);
                put(distance_codes[usize(d)], distance_lengths[usize(d)]);
                put(token.distance - distance_base[usize(d)], distance_extra[usize(d)]);
            }
        }
        put(literal_codes[usize(256)], literal_lengths[usize(256)]);
    }
    void block(Compression compression, bool final) {
        unsigned method  = 0;
        auto stored_cost = Count(3 + ((8 - ((bit_count + 3) & 7)) & 7) + 32) + Count(filled) * 8;
        if (compression != Compression::None) {
            tokenize(compression);
            for (unsigned i = 0; i < 288; ++i)
                literal_lengths[usize(i)] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            for (auto& value : distance_lengths) value = 5;
            auto fixed_cost =
                Count(3) + cost(literal_lengths.as_slice(), distance_lengths.as_slice());
            dynamic();
            auto dynamic_cost = Count(3 + 14 + 3 * hclen) +
                                cost(literal_lengths.as_slice(), distance_lengths.as_slice());
            for (unsigned i = 0; i < rle_count; ++i)
                dynamic_cost += code_lengths[usize(rle[usize(i)].symbol)] + rle[usize(i)].size;
            method = fixed_cost < stored_cost ? 1 : 0;
            if (dynamic_cost < (method == 1 ? fixed_cost : stored_cost)) method = 2;
        }
        put((method << 1) | unsigned(final), 3);
        if (method == 0) {
            align();
            integer(filled, 2);
            integer(filled ^ 65535u, 2);
            [[unsafe]] {
                __builtin_memcpy(pending.data() + pending_size, data.data() + history, filled);
            }
            pending_size += filled;
        } else {
            if (method == 1) {
                for (unsigned i = 0; i < 288; ++i)
                    literal_lengths[usize(i)] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
                for (auto& value : distance_lengths) value = 5;
            } else {
                literal_lengths[usize(286)] = literal_lengths[usize(287)] = 0;
                distance_lengths[usize(30)] = distance_lengths[usize(31)] = 0;
                put(hlit - 257, 5);
                put(hdist - 1, 5);
                put(hclen - 4, 4);
                for (unsigned i = 0; i < hclen; ++i)
                    put(code_lengths[usize(code_order[usize(i)])], 3);
                make_codes(code_lengths.as_slice(), 19, code_codes.as_mut_slice());
                for (unsigned i = 0; i < rle_count; ++i) {
                    auto value = rle[usize(i)];
                    put(code_codes[usize(value.symbol)], code_lengths[usize(value.symbol)]);
                    put(value.extra, value.size);
                }
            }
            write_tokens();
        }
        if (compression != Compression::None) {
            const auto end     = history + filled;
            const auto keep    = end < 32768 ? end : 32768;
            const auto discard = end - keep;
            if (discard != 0) {
                for (unsigned i = 0; i < keep; ++i) data[usize(i)] = data[usize(discard + i)];
                if (! final) slide_matches(discard, keep);
            }
            history = keep;
        }
        filled = 0;
        if (final) align();
    }
    void sync_flush() {
        put(0, 3);
        align();
        integer(0, 2);
        integer(65535, 2);
    }
};

class PayloadChecksum {
    licrypto::Crc32Ieee crc_;
    licrypto::Adler32   adler_;

public:
    void update(Format format, slice<u8> bytes) noexcept {
        if (format == Format::Zlib)
            adler_.update(bytes);
        else if (format == Format::Gzip || format == Format::MultiGzip)
            crc_.update(bytes);
    }

    auto value(Format format) const noexcept -> unsigned {
        return (format == Format::Zlib ? adler_.value() : crc_.value()).to_primitive();
    }
};

struct EncoderState {
    Format          format;
    EncodeOptions   options;
    RawDeflate      raw;
    PayloadChecksum checksum;
    Count           total_in = 0, total_out = 0;
    bool            header = false, failed = false, done = false, ending = false, flushing = false;
    bool            final_input = false;
    Size            remaining   = 0;
    explicit EncoderState(Format f, EncodeOptions o): format(f), options(o) {}
};

struct DecoderState {
    enum class State
    {
        Header,
        GzipExtraLength,
        GzipExtra,
        GzipName,
        GzipComment,
        GzipCrc,
        Dictionary,
        Body,
        Trailer,
        Between,
        Done
    };
    Format              format;
    DecodeOptions       options;
    RawInflate          raw;
    State               state = State::Header;
    PayloadChecksum     checksum;
    licrypto::Crc32Ieee header_crc;
    Count total_in = 0, total_out = 0, header_bytes = 0, members = 0, member_output = 0;
    array<unsigned char, 10> fields {};
    unsigned                 field_size = 0, extra = 0, flags = 0;
    GzipHeader               gzip_header;
    bool                     has_header = false, failed = false, final_input = false;
    Size                     remaining = 0;
    explicit DecoderState(Format f, DecodeOptions o): format(f), options(o) {
        raw.window_limit = 1u << o.max_window_bits;
        if (f == Format::Deflate) state = State::Body;
    }
    auto header_byte(Call& c, unsigned& value, bool checksum = true) -> bool {
        if (! c.byte(value)) return false;
        if (header_bytes >= options.limits.max_header_bytes.to_primitive()) {
            c.fail(Error::LimitExceeded());
            return false;
        }
        ++header_bytes;
        if (checksum) {
            auto byte = array<u8, 1> { u8(value) };
            header_crc.update(byte.as_slice());
        }
        return true;
    }
    void after_extra() {
        state      = (flags & 8)    ? State::GzipName
                     : (flags & 16) ? State::GzipComment
                     : (flags & 2)  ? State::GzipCrc
                                    : State::Body;
        field_size = 0;
    }
    void after_name() {
        state      = (flags & 16) ? State::GzipComment : (flags & 2) ? State::GzipCrc : State::Body;
        field_size = 0;
    }
    void after_comment() {
        state      = (flags & 2) ? State::GzipCrc : State::Body;
        field_size = 0;
    }
    auto run(Call& c) -> Run {
        unsigned value = 0;
        for (;;) {
            switch (state) {
            case State::Header:
                if (format == Format::Zlib) {
                    while (field_size < 2) {
                        if (! c.byte(value)) return Run::Input;
                        fields[usize(field_size++)] = static_cast<unsigned char>(value);
                    }
                    auto cmf = fields[usize(0)], flg = fields[usize(1)];
                    if ((cmf & 15) != 8 || (cmf >> 4) > 7 ||
                        ((unsigned(cmf) * 256 + flg) % 31) != 0) {
                        c.fail(Error::InvalidData());
                        return Run::Error;
                    }
                    if (unsigned(cmf >> 4) + 8 > options.max_window_bits) {
                        c.fail(Error::LimitExceeded());
                        return Run::Error;
                    }
                    raw.window_limit = 1u << (unsigned(cmf >> 4) + 8);
                    state            = (flg & 32) != 0 ? State::Dictionary : State::Body;
                    field_size       = 0;
                } else {
                    if (field_size == 0 && members >= options.limits.max_members.to_primitive()) {
                        c.fail(Error::LimitExceeded());
                        return Run::Error;
                    }
                    while (field_size < 10) {
                        if (! header_byte(c, value)) return Run::Input;
                        fields[usize(field_size++)] = static_cast<unsigned char>(value);
                    }
                    if (fields[usize(0)] != 31 || fields[usize(1)] != 139 ||
                        fields[usize(2)] != 8 || (fields[usize(3)] & 224) != 0) {
                        c.fail(Error::InvalidData());
                        return Run::Error;
                    }
                    ++members;
                    flags          = fields[usize(3)];
                    unsigned mtime = 0;
                    for (unsigned i = 0; i < 4; ++i)
                        mtime |= unsigned(fields[usize(4 + i)]) << (i * 8);
                    gzip_header = GzipHeader { u32(mtime), u8(fields[usize(9)]), u8(flags) };
                    has_header  = true;
                    field_size  = 0;
                    if ((flags & 4) != 0)
                        state = State::GzipExtraLength;
                    else
                        after_extra();
                }
                break;
            case State::GzipExtraLength:
                while (field_size < 2) {
                    if (! header_byte(c, value)) return Run::Input;
                    fields[usize(field_size++)] = static_cast<unsigned char>(value);
                }
                extra = unsigned(fields[usize(0)]) | (unsigned(fields[usize(1)]) << 8);
                state = State::GzipExtra;
                break;
            case State::GzipExtra:
                while (extra != 0) {
                    if (! header_byte(c, value)) return Run::Input;
                    --extra;
                }
                after_extra();
                break;
            case State::GzipName:
                do {
                    if (! header_byte(c, value)) return Run::Input;
                } while (value != 0);
                after_name();
                break;
            case State::GzipComment:
                do {
                    if (! header_byte(c, value)) return Run::Input;
                } while (value != 0);
                after_comment();
                break;
            case State::GzipCrc:
                while (field_size < 2) {
                    if (! header_byte(c, value, false)) return Run::Input;
                    fields[usize(field_size++)] = static_cast<unsigned char>(value);
                }
                if ((header_crc.value().to_primitive() & 65535u) !=
                    (unsigned(fields[usize(0)]) | (unsigned(fields[usize(1)]) << 8))) {
                    c.fail(Error::ChecksumMismatch());
                    return Run::Error;
                }
                field_size = 0;
                state      = State::Body;
                break;
            case State::Dictionary:
                while (field_size < 4) {
                    if (! c.byte(value)) return Run::Input;
                    fields[usize(field_size++)] = static_cast<unsigned char>(value);
                }
                value = 0;
                for (unsigned i = 0; i < 4; ++i) value = (value << 8) | fields[usize(i)];
                c.fail(Error::DictionaryRequired(u32(value)));
                return Run::Error;
            case State::Body: {
                auto before = c.written;
                auto status = raw.run(c);
                auto bytes  = c.output.as_ref().subslice(usize(before), usize(c.written - before));
                checksum.update(format, bytes);
                member_output += c.written - before;
                if (status != Run::Done) return status;
                if (format == Format::Deflate) {
                    state = State::Done;
                    break;
                }
                state      = State::Trailer;
                field_size = 0;
            } break;
            case State::Trailer: {
                auto required = format == Format::Zlib ? 4u : 8u;
                while (field_size < required) {
                    if (! c.byte(value)) return Run::Input;
                    fields[usize(field_size++)] = static_cast<unsigned char>(value);
                }
                unsigned check = 0;
                if (format == Format::Zlib)
                    for (unsigned i = 0; i < 4; ++i) check = (check << 8) | fields[usize(i)];
                else
                    for (unsigned i = 0; i < 4; ++i) check |= unsigned(fields[usize(i)]) << (i * 8);
                if (check != checksum.value(format)) {
                    c.fail(Error::ChecksumMismatch());
                    return Run::Error;
                }
                if (required == 8) {
                    unsigned size = 0;
                    for (unsigned i = 0; i < 4; ++i)
                        size |= unsigned(fields[usize(4 + i)]) << (i * 8);
                    if (size != static_cast<unsigned>(member_output)) {
                        c.fail(Error::ChecksumMismatch());
                        return Run::Error;
                    }
                }
                state = format == Format::MultiGzip ? State::Between : State::Done;
            } break;
            case State::Between:
                if (c.consumed == c.input.len().to_primitive()) return Run::Input;
                raw.reset(1u << options.max_window_bits);
                checksum = {};
                header_crc.reset();
                member_output = 0;
                field_size    = 0;
                state         = State::Header;
                break;
            case State::Done: return Run::Done;
            }
        }
    }
};

auto make_encoder(Format format, EncodeOptions options) -> CodecResult<EncoderState*> {
    if (format == Format::MultiGzip || static_cast<unsigned>(options.compression) > 3)
        return Err(Error::InvalidOptions());
    auto state = Box<EncoderState>::try_make(format, options);
    if (state.is_err()) return Err(Error::Allocation());
    return Ok(rstd::move(state.unwrap_unchecked()).into_raw().as_raw_ptr());
}
auto make_decoder(Format                              format,
                  DecodeOptions                       options,
                  const rstd::alloc::SharedAllocator& allocator) -> CodecResult<DecoderState*> {
    if (options.max_window_bits < 8 || options.max_window_bits > 15 ||
        ((format == Format::Gzip || format == Format::MultiGzip) &&
         options.limits.max_members == u64(0)))
        return Err(Error::InvalidOptions());
    auto state = Box<DecoderState, rstd::alloc::SharedAllocator>::try_make_in(
        allocator.clone(), format, options);
    if (state.is_err()) return Err(Error::Allocation());
    auto parts = rstd::move(state.unwrap_unchecked()).into_raw_with_allocator();
    return Ok(parts.get<0>().as_raw_ptr());
}
auto decoder_workspace_bytes() noexcept -> usize {
    return usize(sizeof(DecoderState));
}
void destroy_encoder(EncoderState* state) noexcept {
    if (state) {
        [[unsafe]] {
            auto box =
                Box<EncoderState>::from_raw(rstd::mut_ptr<EncoderState>::from_raw_parts(state));
        }
    }
}
void destroy_decoder(DecoderState* state, rstd::alloc::SharedAllocator allocator) noexcept {
    if (state) {
        [[unsafe]] {
            auto box = Box<DecoderState, rstd::alloc::SharedAllocator>::from_raw_in(
                rstd::mut_ptr<DecoderState>::from_raw_parts(state), rstd::move(allocator));
        }
    }
}
auto encoder_total_in(const EncoderState* state) noexcept -> u64 {
    [[unsafe]] { return u64(state ? state->total_in : 0); }
}
auto encoder_total_out(const EncoderState* state) noexcept -> u64 {
    [[unsafe]] { return u64(state ? state->total_out : 0); }
}
auto decoder_total_in(const DecoderState* state) noexcept -> u64 {
    [[unsafe]] { return u64(state ? state->total_in : 0); }
}
auto decoder_total_out(const DecoderState* state) noexcept -> u64 {
    [[unsafe]] { return u64(state ? state->total_out : 0); }
}
auto decoder_header(const DecoderState* state) noexcept -> Option<GzipHeader> {
    [[unsafe]] {
        return state && state->has_header ? Some(GzipHeader(state->gzip_header)) : None();
    }
}

auto encode(EncoderState* state, slice<u8> input, mut_ref<u8[]> output, EncodeAction action)
    -> CodecResult<Progress> {
    if (! state) return Err(Error::InvalidState());
    mut_ref<EncoderState> s;
    [[unsafe]] { s = mut_ref<EncoderState>::from_raw_parts(state); }
    if (s->failed || s->done || static_cast<unsigned>(action) > 2 ||
        (s->final_input &&
         (action != EncodeAction::Finish || input.len().to_primitive() != s->remaining)) ||
        (s->flushing && action != EncodeAction::SyncFlush))
        return Err(Error::InvalidState());
    if (action == EncodeAction::Finish) s->final_input = true;
    Call c { input, output, s->total_in, s->total_out, s->options.max_output_bytes.to_primitive() };
    auto result = [&](StreamStatus status) -> CodecResult<Progress> {
        s->remaining = c.input.len().to_primitive() - c.consumed;
        if (c.failed) {
            s->failed = true;
            return Err(rstd::move(c.error).at(u64(c.total_in), u64(c.total_out)));
        }
        return Ok(Progress { usize(c.consumed), usize(c.written), status });
    };
    for (;;) {
        if (! s->raw.drain(c)) return result(StreamStatus::NeedOutput);
        if (s->ending) {
            s->done = true;
            return result(StreamStatus::StreamEnd);
        }
        if (s->flushing) {
            s->flushing = false;
            return result(StreamStatus::FlushComplete);
        }
        if (! s->header) {
            s->header = true;
            if (s->format == Format::Zlib) {
                unsigned flag = s->options.compression == Compression::Fast   ? 0
                                : s->options.compression == Compression::Best ? 192
                                                                              : 128;
                flag += 31 - ((0x7800u + flag) % 31);
                s->raw.byte(0x78);
                s->raw.byte(flag);
            } else if (s->format == Format::Gzip) {
                s->raw.byte(31);
                s->raw.byte(139);
                s->raw.byte(8);
                s->raw.byte(0);
                s->raw.integer(s->options.gzip_mtime.to_primitive(), 4);
                s->raw.byte(0);
                s->raw.byte(s->options.gzip_os.to_primitive());
            }
            if (s->raw.pending_size != 0) continue;
        }
        auto before    = c.consumed;
        auto room      = 32768u - s->raw.filled;
        auto available = c.input.len().to_primitive() - c.consumed;
        auto count     = available < room ? static_cast<unsigned>(available) : room;
        if (Count(count) > ~Count(0) - s->total_in) {
            c.fail(Error::LimitExceeded());
            return result(StreamStatus::Progress);
        }
        auto accepted = c.input.subslice(usize(before), usize(count));
        if (count != 0) {
            [[unsafe]] {
                __builtin_memcpy(s->raw.data.data() + s->raw.history + s->raw.filled,
                                 accepted.as_raw_ptr(),
                                 count);
            }
        }
        s->checksum.update(s->format, accepted);
        s->raw.filled += count;
        c.consumed += count;
        s->total_in += count;
        bool exhausted = c.consumed == c.input.len().to_primitive();
        if (s->raw.filled == 32768 || (exhausted && action != EncodeAction::Continue)) {
            bool final = exhausted && action == EncodeAction::Finish;
            if (s->raw.filled != 0 || final) s->raw.block(s->options.compression, final);
            if (final) {
                if (s->format == Format::Zlib)
                    s->raw.integer(s->checksum.value(s->format), 4, true);
                else if (s->format == Format::Gzip) {
                    s->raw.integer(s->checksum.value(s->format), 4);
                    s->raw.integer(static_cast<unsigned>(s->total_in), 4);
                }
                s->ending = true;
            } else if (exhausted && action == EncodeAction::SyncFlush) {
                s->raw.sync_flush();
                s->flushing = true;
            }
            continue;
        }
        return result(c.consumed != 0 || c.written != 0 ? StreamStatus::Progress
                                                        : StreamStatus::NeedInput);
    }
}

auto decode(DecoderState* state, slice<u8> input, mut_ref<u8[]> output, InputEnd end)
    -> CodecResult<Progress> {
    if (! state) return Err(Error::InvalidState());
    mut_ref<DecoderState> s;
    [[unsafe]] { s = mut_ref<DecoderState>::from_raw_parts(state); }
    if (s->failed || s->state == DecoderState::State::Done || static_cast<unsigned>(end) > 1 ||
        (s->final_input && (end != InputEnd::End || input.len().to_primitive() != s->remaining)))
        return Err(Error::InvalidState());
    if (end == InputEnd::End) s->final_input = true;
    Call c {
        input, output, s->total_in, s->total_out, s->options.limits.max_output_bytes.to_primitive()
    };
    auto status  = s->run(c);
    s->remaining = c.input.len().to_primitive() - c.consumed;
    if (! c.failed && status == Run::Input && end == InputEnd::End) {
        if (s->state == DecoderState::State::Between) {
            s->state = DecoderState::State::Done;
            status   = Run::Done;
        } else
            c.fail(Error::UnexpectedEof());
    }
    if (c.failed || status == Run::Error) {
        s->failed = true;
        return Err(rstd::move(c.error).at(u64(c.total_in), u64(c.total_out)));
    }
    return Ok(Progress { usize(c.consumed),
                         usize(c.written),
                         status == Run::Done     ? StreamStatus::StreamEnd
                         : status == Run::Output ? StreamStatus::NeedOutput
                                                 : StreamStatus::NeedInput });
}

} // namespace licompto
