export module licompto:lzw;
import :types;

using namespace rstd::prelude;
using rstd::alloc::SharedAllocator;

namespace licompto
{
struct LzwState;
}

export namespace licompto
{
enum class LzwTermination
{
    EndCode,
    OutputSize
};

// LSB-first LZW with GIF code widths, clear codes, and deferred dictionary resets.
class LzwDecoder {
    using StateBox = Box<LzwState, SharedAllocator>;
    Option<StateBox> state_;
    explicit LzwDecoder(StateBox state) noexcept;

public:
    LzwDecoder(const LzwDecoder&)                    = delete;
    auto operator=(const LzwDecoder&) -> LzwDecoder& = delete;
    LzwDecoder(LzwDecoder&& other) noexcept;
    auto operator=(LzwDecoder&& other) noexcept -> LzwDecoder&;
    ~LzwDecoder();

    // The minimum code size is between 2 and 8. The working limit covers decoder state.
    static auto make(u8              min_code_size,
                     u64             max_output_bytes,
                     usize           max_working_bytes,
                     SharedAllocator allocator   = {},
                     LzwTermination  termination = LzwTermination::EndCode)
        -> CodecResult<LzwDecoder>;

    // OutputSize stops at exactly max_output_bytes, even within a code expansion.
    // StreamEnd consumes through the byte containing the last required code.
    auto process(slice<u8> input, mut_ref<u8[]> output, InputEnd end = InputEnd::More)
        -> CodecResult<Progress>;
};
} // namespace licompto
