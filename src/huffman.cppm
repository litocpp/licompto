export module licompto:huffman;
import :types;

using namespace rstd::prelude;

export namespace licompto
{
template<unsigned Capacity, unsigned MaxBits = 16>
class CanonicalHuffman {
    static_assert(Capacity > 0);
    static_assert(MaxBits > 0 && MaxBits <= 16);

    unsigned counts_[MaxBits + 1] {};
    unsigned first_code_[MaxBits + 1] {};
    unsigned first_symbol_[MaxBits + 1] {};
    unsigned symbols_[Capacity] {};
    unsigned max_length_   = 0;
    unsigned symbol_count_ = 0;
    bool     complete_     = false;

    auto layout() noexcept -> bool {
        unsigned code = 0;
        for (unsigned length = 1; length <= MaxBits; ++length) {
            code <<= 1;
            auto count = counts_[length];
            if (count > (1u << length) - code || count > Capacity - symbol_count_) return false;
            first_code_[length]   = code;
            first_symbol_[length] = symbol_count_;
            if (count != 0) max_length_ = length;
            code += count;
            symbol_count_ += count;
        }
        complete_ = code == (1u << MaxBits);
        return true;
    }

public:
    // A zero length leaves the indexed symbol unassigned.
    static auto from_lengths(slice<unsigned> lengths, unsigned limit = MaxBits) noexcept
        -> CodecResult<CanonicalHuffman> {
        if (limit > MaxBits || lengths.len() > usize(Capacity)) return Err(Error::InvalidData());
        CanonicalHuffman result;
        for (auto length : lengths) {
            if (length > limit) return Err(Error::InvalidData());
            if (length != 0) ++result.counts_[length];
        }
        if (! result.layout()) return Err(Error::InvalidData());
        unsigned next[MaxBits + 1];
        for (unsigned length = 1; length <= MaxBits; ++length)
            next[length] = result.first_symbol_[length];
        for (usize index {}; index < lengths.len(); ++index) {
            auto length = lengths[index];
            if (length != 0)
                result.symbols_[next[length]++] = static_cast<unsigned>(index.to_primitive());
        }
        return Ok(rstd::move(result));
    }

    // Counts start at length one. Symbols follow canonical order within each length.
    static auto from_counts(slice<unsigned> counts, slice<unsigned> symbols) noexcept
        -> CodecResult<CanonicalHuffman> {
        if (counts.len() > usize(MaxBits)) return Err(Error::InvalidData());
        CanonicalHuffman result;
        for (usize index {}; index < counts.len(); ++index)
            result.counts_[index.to_primitive() + 1] = counts[index];
        if (! result.layout() || symbols.len() != usize(result.symbol_count_))
            return Err(Error::InvalidData());
        for (usize index {}; index < symbols.len(); ++index)
            result.symbols_[index.to_primitive()] = symbols[index];
        return Ok(rstd::move(result));
    }

    auto max_length() const noexcept -> unsigned { return max_length_; }
    auto symbol_count() const noexcept -> unsigned { return symbol_count_; }
    auto complete() const noexcept -> bool { return complete_; }

    // The caller supplies the bits in code order, with any unused high bits zero.
    auto lookup(unsigned length, unsigned code) const noexcept -> Option<u32> {
        if (length == 0 || length > max_length_ || code < first_code_[length]) return None();
        auto offset = code - first_code_[length];
        if (offset >= counts_[length]) return None();
        return Some(u32(symbols_[first_symbol_[length] + offset]));
    }
};
} // namespace licompto
