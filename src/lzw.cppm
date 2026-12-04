export module licompto:lzw;
import :types;

using namespace rstd::prelude;

namespace licompto
{
struct LzwState;
}

export namespace licompto
{
// LSB-first LZW with GIF code widths, clear codes, and deferred dictionary resets.
class LzwDecoder {
    Option<Box<LzwState>> state_;
    explicit LzwDecoder(Box<LzwState> state) noexcept;

public:
    LzwDecoder(const LzwDecoder&)                    = delete;
    auto operator=(const LzwDecoder&) -> LzwDecoder& = delete;
    LzwDecoder(LzwDecoder&& other) noexcept;
    auto operator=(LzwDecoder&& other) noexcept -> LzwDecoder&;
    ~LzwDecoder();

    // The minimum code size is between 2 and 8. The working limit covers decoder state.
    static auto make(u8 min_code_size, u64 max_output_bytes, usize max_working_bytes)
        -> CodecResult<LzwDecoder>;

    // StreamEnd consumes through the byte containing the end code.
    auto process(slice<u8> input, mut_ref<u8[]> output, InputEnd end = InputEnd::More)
        -> CodecResult<Progress>;
};
} // namespace licompto
