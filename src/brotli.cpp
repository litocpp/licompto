module;
#include <rstd/macro.hpp>
module licompto;

import :types;
import :huffman;
import :brotli;
import :brotli.dictionary;

using namespace rstd::prelude;
using rstd::alloc::SharedAllocator;

namespace licompto::brotli
{
template<typename T>
using Buffer = ::alloc::vec::Vec<T, SharedAllocator>;

using Table = CanonicalHuffmanView<15>;

struct Bits {
    slice<u8> bytes;
    usize     offset {};
    unsigned  buffered {}, available {};

    auto read(unsigned count) -> CodecResult<unsigned> {
        while (available < count) {
            if (offset == bytes.len()) return Err(Error::UnexpectedEof());
            buffered |= unsigned(bytes[offset++].to_primitive()) << available;
            available += 8;
        }
        const unsigned result = buffered & ((1u << count) - 1);
        buffered >>= count;
        available -= count;
        return Ok(result);
    }

    auto align() -> CodecResult<empty> {
        if (buffered != 0) return Err(Error::InvalidData());
        available = 0;
        return Ok(empty {});
    }

    auto aligned_bytes(usize count) -> CodecResult<slice<u8>> {
        rstd_try(align());
        if (count > bytes.len() - offset) return Err(Error::UnexpectedEof());
        auto data = bytes.subslice(offset, count);
        offset += count;
        return Ok(data);
    }

    auto window() -> CodecResult<usize> {
        unsigned width = 16;
        if (rstd_try(read(1))) {
            auto code = rstd_try(read(3));
            if (code != 0)
                width = 17 + code;
            else {
                code = rstd_try(read(3));
                if (code == 1) return Err(Error::InvalidData());
                width = code ? 8 + code : 17;
            }
        }
        return Ok(usize((1u << width) - 16));
    }

    auto count() -> CodecResult<unsigned> {
        if (! rstd_try(read(1))) return Ok(1u);
        const auto n = rstd_try(read(3));
        return Ok((1u << n) + 1 + rstd_try(read(n)));
    }

    auto table(mut_ref<u16[]> storage) -> CodecResult<Table> {
        array<unsigned, 704> lengths {};
        auto                 used = lengths.as_mut_slice().subslice(usize(), storage.len());
        rstd_try(read_brotli_prefix_lengths(*this, used));
        return Table::from_lengths(used.as_ref(), storage);
    }
};

struct Length {
    unsigned base, extra;

    auto read(Bits& bits) const -> CodecResult<unsigned> {
        return Ok(base + rstd_try(bits.read(extra)));
    }
};

template<unsigned N>
constexpr auto lengths(unsigned first, array<unsigned, N> widths) -> array<Length, N> {
    array<Length, N> result {};
    for (usize i {}; i < widths.len(); ++i) {
        result[i] = Length { first, widths[i] };
        first += 1u << widths[i];
    }
    return result;
}

constexpr auto block_lengths =
    lengths<26>(1, { 2u, 2u, 2u, 2u, 3u, 3u, 3u, 3u, 4u,  4u,  4u,  4u,  5u,
                     5u, 5u, 5u, 6u, 6u, 7u, 8u, 9u, 10u, 11u, 12u, 13u, 24u });
constexpr auto insert_lengths =
    lengths<24>(0, { 0u, 0u, 0u, 0u, 0u, 0u, 1u, 1u, 2u,  2u,  3u,  3u,
                     4u, 4u, 5u, 5u, 6u, 7u, 8u, 9u, 10u, 12u, 14u, 24u });
constexpr auto copy_lengths = lengths<24>(2, { 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 1u, 1u, 2u,  2u,
                                               3u, 3u, 4u, 4u, 5u, 5u, 6u, 7u, 8u, 9u, 10u, 24u });
constexpr array<unsigned, 11> insert_groups { 0u, 0u, 0u, 0u, 8u, 8u, 0u, 16u, 8u, 16u, 16u };
constexpr array<unsigned, 11> copy_groups { 0u, 8u, 0u, 8u, 0u, 8u, 16u, 0u, 16u, 8u, 16u };

struct BlockPosition {
    unsigned current {}, previous { 1 }, remaining {};
};

struct Blocks : BlockPosition {
    unsigned        count {};
    array<u16, 258> type_storage {};
    array<u16, 26>  length_storage {};
    Table           type_table, length_table;

    auto length(Bits& bits) const -> CodecResult<unsigned> {
        const auto code = rstd_try(read_prefix_symbol(bits, length_table));
        return block_lengths[usize(code)].read(bits);
    }

    auto read(Bits& bits) -> CodecResult<empty> {
        count = rstd_try(bits.count());
        if (count != 1) {
            type_table = rstd_try(
                bits.table(type_storage.as_mut_slice().subslice(usize(), usize(count + 2))));
            length_table = rstd_try(bits.table(length_storage.as_mut_slice()));
            remaining    = rstd_try(length(bits));
        }
        return Ok(empty {});
    }

    auto next(Bits& bits) -> CodecResult<unsigned> {
        if (count == 1) return Ok(0u);
        if (remaining == 0) {
            const auto symbol = rstd_try(read_prefix_symbol(bits, type_table));
            const auto next   = symbol == 0 ? previous : symbol == 1 ? current + 1 : symbol - 2;
            previous          = current;
            current           = next == count ? 0 : next;
            remaining         = rstd_try(length(bits));
        }
        --remaining;
        return Ok(current);
    }
};

struct Trees {
    Buffer<u8>    contexts;
    Buffer<u16>   symbols;
    Buffer<Table> tables;
    unsigned      count {};

    explicit Trees(const SharedAllocator& allocator)
        : contexts(allocator.clone()), symbols(allocator.clone()), tables(allocator.clone()) {}

    auto read_map(Bits& bits, unsigned size) -> CodecResult<empty> {
        count = rstd_try(bits.count());
        if (count == 1) return Ok(empty {});
        if (count > size) return Err(Error::InvalidData());
        if (contexts.try_reserve_exact(usize(size)).is_err()) return Err(Error::Allocation());
        const auto      rle = rstd_try(bits.read(1)) ? 1u + rstd_try(bits.read(4)) : 0u;
        array<u16, 272> scratch {};
        const auto      codes =
            rstd_try(bits.table(scratch.as_mut_slice().subslice(usize(), usize(count + rle))));
        while (contexts.len() < usize(size)) {
            const auto code = rstd_try(read_prefix_symbol(bits, codes));
            if (code && code <= rle) {
                const auto zeros = (1u << code) + rstd_try(bits.read(code));
                if (usize(zeros) > usize(size) - contexts.len()) return Err(Error::InvalidData());
                for (unsigned i = 0; i < zeros; ++i) contexts.push(u8());
            } else {
                contexts.push(u8(code == 0 ? 0u : code - rle));
            }
        }
        const auto       mtf = rstd_try(bits.read(1));
        array<u8, 256>   order {};
        array<bool, 256> seen {};
        if (mtf)
            for (unsigned i = 0; i < count; ++i) order[usize(i)] = u8(i);
        unsigned used = 0;
        for (auto context : contexts.deref_mut()) {
            if (mtf) {
                auto     index = usize(u8(context).to_primitive());
                const u8 value = order[index];
                while (index > usize()) {
                    order[index] = order[index - usize(1)];
                    --index;
                }
                order[usize()] = value;
                context        = value;
            }
            const auto id = usize(u8(context).to_primitive());
            if (! seen[id]) {
                seen[id] = true;
                ++used;
            }
        }
        if (used != count) return Err(Error::InvalidData());
        return Ok(empty {});
    }

    auto read(Bits& bits, unsigned alphabet) -> CodecResult<empty> {
        const auto capacity = usize(count) * usize(alphabet);
        if (symbols.try_reserve_exact(capacity).is_err() ||
            tables.try_reserve_exact(usize(count)).is_err())
            return Err(Error::Allocation());
        symbols.resize_with(capacity, [] {
            return u16();
        });
        for (unsigned i = 0; i < count; ++i)
            tables.push(rstd_try(
                bits.table(symbols.deref_mut().subslice(usize(i * alphabet), usize(alphabet)))));
        return Ok(empty {});
    }

    auto symbol(Bits& bits, unsigned context) const -> CodecResult<unsigned> {
        const auto index =
            contexts.is_empty() ? usize() : usize(contexts[usize(context)].to_primitive());
        return read_prefix_symbol(bits, tables[index]);
    }
};

auto literal_context(unsigned mode, const Buffer<u8>& output) -> unsigned {
    const auto     n = output.len();
    const unsigned a = n == usize() ? 0u : output[n - usize(1)].to_primitive();
    if (mode == 0) return a & 63;
    if (mode == 1) return a >> 2;
    const unsigned b = n < usize(2) ? 0u : output[n - usize(2)].to_primitive();
    if (mode == 2) return context_0[usize(a)].to_primitive() | context_1[usize(b)].to_primitive();
    return (context_2[usize(a)].to_primitive() << 3) | context_2[usize(b)].to_primitive();
}

constexpr array<unsigned, 25> dictionary_bits { 0u,  0u,  0u,  0u,  10u, 10u, 11u, 11u, 10u,
                                                10u, 10u, 10u, 10u, 9u,  9u,  8u,  7u,  7u,
                                                8u,  7u,  7u,  6u,  6u,  5u,  5u };
constexpr auto                dictionary_offsets = [] {
    array<usize, 25> offsets {};
    usize            next {};
    for (unsigned n = 4; n <= 24; ++n) {
        offsets[usize(n)] = next;
        next += usize(n << dictionary_bits[usize(n)]);
    }
    return offsets;
}();

auto dictionary_data() -> slice<u8> {
    [[unsafe]] {
        return slice<u8>::from_raw_parts(reinterpret_cast<const rstd::byte*>(dictionary),
                                         usize(sizeof(dictionary)));
    }
}

struct Model {
    Blocks               literals, commands, distances;
    unsigned             postfix {}, direct {};
    array<unsigned, 256> modes {};
    Trees                literal_trees, command_trees, distance_trees;

    explicit Model(const SharedAllocator& allocator)
        : literal_trees(allocator), command_trees(allocator), distance_trees(allocator) {}

    auto read(Bits& bits) -> CodecResult<empty> {
        rstd_try(literals.read(bits));
        rstd_try(commands.read(bits));
        rstd_try(distances.read(bits));
        postfix = rstd_try(bits.read(2));
        direct  = rstd_try(bits.read(4)) << postfix;
        for (unsigned i = 0; i < literals.count; ++i) modes[usize(i)] = rstd_try(bits.read(2));
        rstd_try(literal_trees.read_map(bits, literals.count * 64));
        rstd_try(distance_trees.read_map(bits, distances.count * 4));
        command_trees.count = commands.count;
        rstd_try(literal_trees.read(bits, 256));
        rstd_try(command_trees.read(bits, 704));
        return distance_trees.read(bits, 16 + direct + (48u << postfix));
    }
};

struct Stream {
    Bits               bits;
    usize              limit;
    SharedAllocator    allocator;
    Buffer<u8>         output { allocator.clone() };
    usize              window {};
    array<unsigned, 4> recent { 4u, 11u, 15u, 16u };

    auto reserve(usize n) -> CodecResult<empty> {
        if (n > output.capacity() - output.len()) {
            const auto target = rstd::min(
                limit,
                rstd::cmp::max(output.capacity().saturating_mul(usize(2)), output.len() + n));
            if (output.try_reserve_exact(target - output.len()).is_err())
                return Err(Error::Allocation());
        }
        return Ok(empty {});
    }

    auto word(unsigned length, usize id, usize end) -> CodecResult<empty> {
        if (length < 4 || length > 24) return Err(Error::InvalidData());
        const auto width = dictionary_bits[usize(length)];
        const auto index = static_cast<unsigned>(id.to_primitive()) & ((1u << width) - 1);
        const auto op    = usize(id.to_primitive() >> width);
        if (op >= transforms.len()) return Err(Error::InvalidData());
        const auto& transform = transforms[op];
        auto        start     = dictionary_offsets[usize(length)] + usize(index * length);
        if (transform.omit) {
            const auto count = rstd::min(length, transform.omit);
            if (transform.op == WordOp::OmitFirst) start += usize(count);
            length -= count;
        }
        const auto n = transform.prefix.len() + usize(length) + transform.suffix.len();
        if (n > end - output.len()) return Err(Error::InvalidData());
        rstd_try(reserve(n));
        output.extend_from_slice(transform.prefix);
        auto pos = output.len();
        output.extend_from_slice(dictionary_data().subslice(start, usize(length)));
        if (transform.op == WordOp::FermentFirst || transform.op == WordOp::FermentAll) {
            while (pos < output.len()) {
                const auto value = u8(output[pos]).to_primitive();
                if (value < 192) {
                    if (value >= 'a' && value <= 'z') output[pos] = u8(value ^ 32);
                    ++pos;
                } else {
                    const auto offset = usize(value < 224 ? 1 : 2);
                    if (offset < output.len() - pos)
                        output[pos + offset] = u8(output[pos + offset]) ^ u8(value < 224 ? 32 : 5);
                    pos += offset + usize(1);
                }
                if (transform.op == WordOp::FermentFirst) break;
            }
        }
        output.extend_from_slice(transform.suffix);
        return Ok(empty {});
    }

    auto distance(unsigned code, unsigned direct, unsigned postfix) -> CodecResult<unsigned> {
        if (code < 4) return Ok(recent[usize(code)]);
        if (code < 16) {
            const auto last  = recent[usize(code < 10 ? 0 : 1)];
            const auto delta = (code - 4) % 6 / 2 + 1;
            if (code & 1) return Ok(last + delta);
            if (last <= delta) return Err(Error::InvalidData());
            return Ok(last - delta);
        }
        code -= 16;
        if (code < direct) return Ok(code + 1);
        code -= direct;
        const auto hi = code >> postfix, lo = code & ((1u << postfix) - 1);
        const auto n      = 1 + (hi >> 1);
        const auto offset = ((2u + (hi & 1)) << n) - 4;
        const auto more   = rstd_try(bits.read(n));
        return Ok(((offset + more) << postfix) + lo + direct + 1);
    }

    enum class State
    {
        Window,
        Header,
        Skip,
        Raw,
        Tables,
        Command,
        Literal,
        Distance,
        Done
    };
    State         state = State::Window;
    Option<Model> model;
    usize         received {}, retry {}, block_end {}, skip {}, literals_left {};
    unsigned      copy_length {}, command_code {};
    bool          last {}, final {}, command_progress {};

    void finish_block() {
        model = None();
        state = last ? State::Done : State::Header;
    }

    auto header() -> CodecResult<empty> {
        last = rstd_try(bits.read(1)) != 0;
        if (last && rstd_try(bits.read(1))) {
            finish_block();
            return Ok(empty {});
        }
        const auto nibbles = rstd_try(bits.read(2)) + 4;
        if (nibbles == 7) {
            if (rstd_try(bits.read(1))) return Err(Error::InvalidData());
            const auto count  = rstd_try(bits.read(2));
            const auto length = rstd_try(bits.read(8 * count));
            if (count > 1 && ! (length >> ((count - 1) * 8))) return Err(Error::InvalidData());
            rstd_try(bits.align());
            skip  = usize(count ? length + 1 : 0);
            state = State::Skip;
            return Ok(empty {});
        }
        const auto raw = rstd_try(bits.read(nibbles * 4));
        if (nibbles > 4 && ! (raw >> ((nibbles - 1) * 4))) return Err(Error::InvalidData());
        const auto size = usize(raw + 1);
        if (size > limit - output.len()) return Err(Error::LimitExceeded());
        block_end = output.len() + size;
        if (! last && rstd_try(bits.read(1))) {
            rstd_try(bits.align());
            state = State::Raw;
        } else
            state = State::Tables;
        return Ok(empty {});
    }

    auto command() -> CodecResult<empty> {
        const auto offset    = bits.offset;
        const auto available = bits.available;
        const auto type      = rstd_try(model->commands.next(bits));
        const auto code =
            rstd_try(read_prefix_symbol(bits, model->command_trees.tables[usize(type)]));
        const auto group  = usize(code >> 6);
        const auto insert = usize(
            rstd_try(insert_lengths[usize(insert_groups[group] + ((code >> 3) & 7))].read(bits)));
        copy_length = rstd_try(copy_lengths[usize(copy_groups[group] + (code & 7))].read(bits));
        if (insert > block_end - output.len()) return Err(Error::InvalidData());
        command_progress =
            insert != usize() || bits.offset != offset || bits.available != available;
        command_code  = code;
        literals_left = insert;
        state         = insert != usize() ? State::Literal : State::Distance;
        return Ok(empty {});
    }

    auto literal() -> CodecResult<empty> {
        const auto type    = rstd_try(model->literals.next(bits));
        const auto mode    = model->modes[usize(type)];
        const auto context = model->literal_trees.count == 1 ? 0 : literal_context(mode, output);
        const auto value   = rstd_try(model->literal_trees.symbol(bits, type * 64 + context));
        if (output.len() == output.capacity())
            rstd_try(reserve(rstd::min(literals_left, usize(4096))));
        output.push(u8(value));
        if (--literals_left == usize()) {
            if (output.len() == block_end)
                finish_block();
            else
                state = State::Distance;
        }
        return Ok(empty {});
    }

    auto copy() -> CodecResult<empty> {
        const auto before    = output.len();
        const auto offset    = bits.offset;
        const auto available = bits.available;
        unsigned   symbol    = 0;
        if (command_code >= 128) {
            const auto type = rstd_try(model->distances.next(bits));
            symbol          = rstd_try(
                model->distance_trees.symbol(bits, type * 4 + rstd::min(copy_length - 2, 3u)));
        }
        const auto back    = usize(rstd_try(distance(symbol, model->direct, model->postfix)));
        const auto maximum = rstd::min(window, output.len());
        if (back > maximum) {
            rstd_try(word(copy_length, back - maximum - usize(1), block_end));
            if (! command_progress && output.len() == before && bits.offset == offset &&
                bits.available == available)
                return Err(Error::InvalidData());
        } else {
            if (usize(copy_length) > block_end - output.len()) return Err(Error::InvalidData());
            if (symbol)
                recent = { static_cast<unsigned>(back.to_primitive()),
                           recent[usize()],
                           recent[usize(1)],
                           recent[usize(2)] };
            rstd_try(reserve(usize(copy_length)));
            for (unsigned i = 0; i < copy_length; ++i) output.push(u8(output[output.len() - back]));
        }
        if (output.len() == block_end)
            finish_block();
        else
            state = State::Command;
        return Ok(empty {});
    }

    auto step() -> CodecResult<empty> {
        switch (state) {
        case State::Window:
            window = rstd_try(bits.window());
            state  = State::Header;
            break;
        case State::Header: return header();
        case State::Raw:
        case State::Skip: {
            const auto left  = state == State::Raw ? block_end - output.len() : skip;
            const auto count = rstd::min(left, bits.bytes.len() - bits.offset);
            if (left != usize() && count == usize()) return Err(Error::UnexpectedEof());
            auto data = rstd_try(bits.aligned_bytes(count));
            if (state == State::Raw) {
                rstd_try(reserve(count));
                output.extend_from_slice(data);
            } else
                skip -= count;
            if (left == count) finish_block();
            break;
        }
        case State::Tables:
            model = Some(Model(allocator));
            rstd_try(model->read(bits));
            state = State::Command;
            break;
        case State::Command: return command();
        case State::Literal: return literal();
        case State::Distance: return copy();
        case State::Done: return Err(Error::InvalidState());
        }
        return Ok(empty {});
    }

    auto run(slice<u8> prefix, InputEnd end) -> CodecResult<empty> {
        if (prefix.len() < received || final) return Err(Error::InvalidState());
        received = prefix.len();
        final    = end == InputEnd::End;
        if (! final && received < retry) return Ok(empty {});
        bits.bytes = prefix;
        while (state != State::Done) {
            const auto     saved = bits;
            BlockPosition  unused;
            BlockPosition& position = state == State::Command    ? model->commands
                                      : state == State::Literal  ? model->literals
                                      : state == State::Distance ? model->distances
                                                                 : unused;
            const auto     cursor   = position;
            auto           status   = step();
            if (status) continue;
            if (final || ! status.as_ref().unwrap_err().is_UnexpectedEof()) return status;
            if (state == State::Tables) {
                model = None();
                // Bound repeated work while the entropy tables are incomplete.
                retry = received.saturating_add(
                    rstd::cmp::max(usize(1), (received - saved.offset) / usize(4)));
            }
            position   = cursor;
            bits       = saved;
            bits.bytes = {};
            return Ok(empty {});
        }
        rstd_try(bits.align());
        if (bits.offset != bits.bytes.len()) return Err(Error::TrailingData());
        bits.bytes = {};
        return Ok(empty {});
    }
};
} // namespace licompto::brotli

namespace licompto
{
BrotliDecoder::BrotliDecoder(Storage state) noexcept: stream_(Some(rstd::move(state))) {
}
BrotliDecoder::BrotliDecoder(BrotliDecoder&& other) noexcept: stream_(other.stream_.take()) {
}
auto BrotliDecoder::operator=(BrotliDecoder&& other) noexcept -> BrotliDecoder& {
    if (this != &other) stream_ = other.stream_.take();
    return *this;
}
BrotliDecoder::~BrotliDecoder() = default;

auto BrotliDecoder::make(usize limit, SharedAllocator allocator) -> CodecResult<BrotliDecoder> {
    auto control = allocator.clone();
    auto made    = Storage::try_make_in(rstd::move(control),
                                        brotli::Stream { {}, limit, rstd::move(allocator) });
    if (! made) return Err(Error::Allocation());
    return Ok(BrotliDecoder(made.unwrap()));
}

auto BrotliDecoder::advance(slice<u8> prefix, InputEnd end) -> CodecResult<slice<u8>> {
    if (! stream_) return Err(Error::InvalidState());
    auto& stream = **stream_;
    auto  result = stream.run(prefix, end);
    if (! result) {
        auto error = result.unwrap_err().at(stream.bits.offset.as_cast<u64>(),
                                            stream.output.len().as_cast<u64>());
        stream_    = None();
        return Err(rstd::move(error));
    }
    return Ok(stream.output.as_slice());
}

auto BrotliDecoder::take_output() && -> CodecResult<brotli::Buffer<u8>> {
    if (! stream_ || ! (*stream_)->final) return Err(Error::InvalidState());
    auto state = stream_.take().unwrap();
    return Ok(rstd::move(state->output));
}

auto decode_brotli(slice<u8> input, usize max_output_bytes, SharedAllocator allocator)
    -> CodecResult<brotli::Buffer<u8>> {
    brotli::Stream stream { {}, max_output_bytes, rstd::move(allocator) };
    auto           result = stream.run(input, InputEnd::End);
    if (result.is_err())
        return Err(result.unwrap_err().at(stream.bits.offset.as_cast<u64>(),
                                          stream.output.len().as_cast<u64>()));
    return Ok(rstd::move(stream.output));
}
} // namespace licompto
