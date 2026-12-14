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
    const unsigned             min_width;
    const unsigned             clear;
    const unsigned             end;
    const u64                  max_output;
    const LzwTermination       termination;
    unsigned                   width;
    unsigned                   next;
    unsigned                   previous = lzw_table_size;
    u8                         previous_head {};
    unsigned                   bit_buffer {}, bit_count {};
    usize                      pending {};
    u64                        total_in {}, total_out {};
    bool                       failed = false, done = false;
    array<u16, lzw_table_size> prefixes {};
    array<u8, lzw_table_size>  suffixes {};
    array<u8, lzw_table_size>  stack {};

    LzwState(unsigned min, u64 limit, LzwTermination stop) noexcept
        : min_width(min),
          clear(1u << min),
          end(clear + 1),
          max_output(limit),
          termination(stop),
          width(min + 1),
          next(end + 1) {}

    auto fail(Error error) -> CodecResult<Progress> {
        failed = true;
        return Err(rstd::move(error).at(total_in, total_out));
    }

    void reset() noexcept {
        width    = min_width + 1;
        next     = end + 1;
        previous = lzw_table_size;
    }

    auto expand(unsigned code) noexcept -> bool {
        const auto extends_previous = code == next;
        if (code > next || (extends_previous && previous == lzw_table_size)) return false;

        auto prefix = code;
        if (extends_previous) {
            stack[pending++] = previous_head;
            prefix           = previous;
        }
        while (prefix >= clear) {
            if (prefix <= end || prefix >= next || pending == stack.len()) return false;
            const auto index = usize(prefix);
            stack[pending++] = suffixes[index];
            prefix           = prefixes[index].to_primitive();
        }
        if (pending == stack.len()) return false;
        const auto head  = u8(prefix);
        stack[pending++] = head;

        if (previous != lzw_table_size && next < lzw_table_size) {
            prefixes[usize(next)] = u16(previous);
            suffixes[usize(next)] = head;
            ++next;
            if (width < lzw_max_width && next == (1u << width)) ++width;
        }
        previous      = code;
        previous_head = head;
        return true;
    }

    auto process(slice<u8> input, mut_ref<u8[]> output, InputEnd input_end)
        -> CodecResult<Progress> {
        if (failed) return Err(Error::InvalidState().at(total_in, total_out));
        if (done) return Ok(Progress { {}, {}, StreamStatus::StreamEnd });

        usize consumed {}, written {};
        for (;;) {
            while (pending != usize() && total_out < max_output) {
                if (written == output.len())
                    return Ok(Progress { consumed, written, StreamStatus::NeedOutput });
                output[written++] = stack[--pending];
                ++total_out;
            }

            if (total_out == max_output) {
                if (termination == LzwTermination::OutputSize) {
                    done = true;
                    return Ok(Progress { consumed, written, StreamStatus::StreamEnd });
                }
                if (pending != usize()) return fail(Error::LimitExceeded());
            }

            while (bit_count < width && consumed < input.len()) {
                if (total_in == u64::MAX) return fail(Error::LimitExceeded());
                bit_buffer |= unsigned(input[consumed++].to_primitive()) << bit_count;
                bit_count += 8;
                ++total_in;
            }
            if (bit_count < width) {
                if (input_end == InputEnd::End) return fail(Error::UnexpectedEof());
                return Ok(Progress { consumed, written, StreamStatus::NeedInput });
            }

            const auto code = bit_buffer & ((1u << width) - 1);
            bit_buffer >>= width;
            bit_count -= width;
            if (code == end) {
                if (termination == LzwTermination::OutputSize) return fail(Error::InvalidData());
                done = true;
                return Ok(Progress { consumed, written, StreamStatus::StreamEnd });
            }
            if (code == clear)
                reset();
            else if (! expand(code))
                return fail(Error::InvalidData());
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
