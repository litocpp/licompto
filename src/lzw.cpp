module licompto;
import :lzw;
import :types;

using namespace rstd::prelude;
using rstd::alloc::SharedAllocator;

namespace licompto
{
constexpr unsigned lzw_max_width  = 12;
constexpr unsigned lzw_table_size = 1u << lzw_max_width;

struct LzwState {
    using Count = rstd::uint64_t;
    using Size  = rstd::size_t;

    const unsigned                        min_width;
    const unsigned                        clear;
    const unsigned                        end;
    const Count                           max_output;
    const LzwTermination                  termination;
    unsigned                              width;
    unsigned                              next;
    unsigned                              previous = lzw_table_size;
    rstd::byte                            previous_head {};
    unsigned                              bit_buffer {}, bit_count {};
    unsigned                              pending {};
    Count                                 total_in {}, total_out {};
    bool                                  failed = false, done = false;
    array<rstd::uint16_t, lzw_table_size> prefixes {};
    array<rstd::byte, lzw_table_size>     suffixes {};
    array<rstd::byte, lzw_table_size>     stack {};

    LzwState(unsigned min, u64 limit, LzwTermination stop) noexcept
        : min_width(min),
          clear(1u << min),
          end(clear + 1),
          max_output(limit.to_primitive()),
          termination(stop),
          width(min + 1),
          next(end + 1) {}

    void reset() noexcept {
        width    = min_width + 1;
        next     = end + 1;
        previous = lzw_table_size;
    }

    auto process(slice<u8> input, mut_ref<u8[]> output, InputEnd input_end)
        -> CodecResult<Progress> {
        if (failed) return Err(Error::InvalidState().at(u64(total_in), u64(total_out)));
        if (done) return Ok(Progress { {}, {}, StreamStatus::StreamEnd });

        Size       consumed {}, written {};
        const auto remaining = max_output - total_out;
        const auto capacity  = Size(rstd::min(Count(output.len().to_primitive()), remaining));
        const auto available =
            Size(rstd::min(Count(input.len().to_primitive()), ~Count(0) - total_in));
        const auto finish = [&](StreamStatus status) -> CodecResult<Progress> {
            total_in += consumed;
            total_out += written;
            done = status == StreamStatus::StreamEnd;
            return Ok(Progress { usize(consumed), usize(written), status });
        };
        const auto fail = [&](Error error) -> CodecResult<Progress> {
            total_in += consumed;
            total_out += written;
            failed = true;
            return Err(rstd::move(error).at(u64(total_in), u64(total_out)));
        };

        [[unsafe]] {
            const auto* source = input.as_raw_ptr();
            auto*       dest   = output.as_raw_ptr();
            auto*       prefix = prefixes.data();
            auto*       suffix = suffixes.data();
            auto*       tail   = stack.data() + lzw_table_size;
            for (;;) {
                if (pending && written < capacity) {
                    const auto count = rstd::min(Size(pending), capacity - written);
                    __builtin_memcpy(dest + written, tail - pending, count);
                    pending -= unsigned(count);
                    written += count;
                }
                if (written == capacity) {
                    if (written == remaining) {
                        if (termination == LzwTermination::OutputSize)
                            return finish(StreamStatus::StreamEnd);
                        if (pending) return fail(Error::LimitExceeded());
                    }
                    if (pending) return finish(StreamStatus::NeedOutput);
                }

                while (bit_count < width) {
                    if (consumed == available) {
                        if (consumed != input.len().to_primitive())
                            return fail(Error::LimitExceeded());
                        if (input_end == InputEnd::End) return fail(Error::UnexpectedEof());
                        return finish(StreamStatus::NeedInput);
                    }
                    bit_buffer |= unsigned(source[consumed++]) << bit_count;
                    bit_count += 8;
                }
                const auto code = bit_buffer & ((1u << width) - 1);
                bit_buffer >>= width;
                bit_count -= width;
                if (code == clear) {
                    reset();
                    continue;
                }
                if (code == end) {
                    if (termination == LzwTermination::OutputSize)
                        return fail(Error::InvalidData());
                    return finish(StreamStatus::StreamEnd);
                }
                if (code > next || (code == next && previous == lzw_table_size))
                    return fail(Error::InvalidData());

                auto head = code;
                if (code < clear && written < capacity) {
                    dest[written++] = rstd::byte(code);
                } else if (code > end && code < next && prefix[code] < clear &&
                           capacity - written >= 2) {
                    head            = prefix[code];
                    dest[written++] = rstd::byte(head);
                    dest[written++] = suffix[code];
                } else {
                    // A dictionary entry only refers to an older code. Even the next-code
                    // case therefore fits in the 4096-byte stack, in forward output order.
                    auto* first = tail;
                    if (code == next) {
                        *--first = previous_head;
                        head     = previous;
                    }
                    while (head >= clear) {
                        *--first = suffix[head];
                        head     = prefix[head];
                    }
                    *--first = rstd::byte(head);
                    pending  = unsigned(tail - first);
                }
                if (previous != lzw_table_size && next < lzw_table_size) {
                    prefix[next] = rstd::uint16_t(previous);
                    suffix[next] = rstd::byte(head);
                    ++next;
                    if (width < lzw_max_width && next == (1u << width)) ++width;
                }
                previous      = code;
                previous_head = rstd::byte(head);
            }
        }
    }
};

LzwDecoder::LzwDecoder(StateBox state) noexcept: state_(Some(rstd::move(state))) {
}

LzwDecoder::LzwDecoder(LzwDecoder&& other) noexcept: state_(other.state_.take()) {
}

auto LzwDecoder::operator=(LzwDecoder&& other) noexcept -> LzwDecoder& {
    if (this != &other) state_ = other.state_.take();
    return *this;
}

LzwDecoder::~LzwDecoder() = default;

auto LzwDecoder::make(u8              min_code_size,
                      u64             max_output_bytes,
                      usize           max_working_bytes,
                      SharedAllocator allocator,
                      LzwTermination  termination) -> CodecResult<LzwDecoder> {
    if (min_code_size < u8(2) || min_code_size > u8(8)) return Err(Error::InvalidOptions());
    if (max_working_bytes < usize(sizeof(LzwState))) return Err(Error::LimitExceeded());
    auto boxed = StateBox::try_make_in(
        rstd::move(allocator), min_code_size.to_primitive(), max_output_bytes, termination);
    if (boxed.is_err()) return Err(Error::Allocation());
    return Ok(LzwDecoder(boxed.unwrap()));
}

auto LzwDecoder::process(slice<u8> input, mut_ref<u8[]> output, InputEnd end)
    -> CodecResult<Progress> {
    if (state_.is_none()) return Err(Error::InvalidState());
    return (*state_)->process(input, output, end);
}
} // namespace licompto
