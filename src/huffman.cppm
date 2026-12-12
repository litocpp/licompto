export module licompto:huffman;
import :types;

using namespace rstd::prelude;

namespace licompto
{
template<unsigned MaxBits>
class CanonicalHuffmanLayout {
    static_assert(MaxBits > 0 && MaxBits <= 16);

    array<unsigned, MaxBits + 1> first_code_ {};
    array<unsigned, MaxBits + 2> first_symbol_ {};
    unsigned                     max_length_ = 0;
    bool                         complete_   = false;

public:
    static auto from_counts(slice<unsigned> counts) noexcept
        -> CodecResult<CanonicalHuffmanLayout> {
        if (counts.len() > usize(MaxBits)) return Err(Error::InvalidData());
        CanonicalHuffmanLayout result;
        unsigned               code = 0;
        for (unsigned length = 1; length <= MaxBits; ++length) {
            code <<= 1;
            const auto count = usize(length) <= counts.len() ? counts[usize(length - 1)] : 0u;
            if (count > (1u << length) - code) return Err(Error::InvalidData());
            result.first_code_[usize(length)]       = code;
            result.first_symbol_[usize(length + 1)] = result.first_symbol_[usize(length)] + count;
            if (count != 0) result.max_length_ = length;
            code += count;
        }
        result.complete_ = code == (1u << MaxBits);
        return Ok(result);
    }

    static auto from_lengths(slice<unsigned> lengths, unsigned limit) noexcept
        -> CodecResult<CanonicalHuffmanLayout> {
        if (limit > MaxBits) return Err(Error::InvalidData());
        array<unsigned, MaxBits> counts {};
        for (auto length : lengths) {
            if (length > limit) return Err(Error::InvalidData());
            if (length != 0) ++counts[usize(length - 1)];
        }
        return from_counts(counts.as_slice());
    }

    template<typename Store>
    void write_symbols(slice<unsigned> lengths, Store write) const noexcept {
        array<unsigned, MaxBits + 1> next;
        for (unsigned length = 1; length <= MaxBits; ++length)
            next[usize(length)] = first_symbol_[usize(length)];
        for (usize index {}; index < lengths.len(); ++index) {
            const auto length = lengths[index];
            if (length != 0) write(next[usize(length)]++, index);
        }
    }

    auto max_length() const noexcept -> unsigned { return max_length_; }
    auto symbol_count() const noexcept -> unsigned { return first_symbol_[usize(MaxBits + 1)]; }
    auto complete() const noexcept -> bool { return complete_; }

    void visit_codes(unsigned limit, auto visit) const noexcept {
        const auto last = rstd::min(limit, max_length_);
        for (unsigned length = 1; length <= last; ++length) {
            auto       code = first_code_[usize(length)];
            const auto end  = first_symbol_[usize(length + 1)];
            for (auto index = first_symbol_[usize(length)]; index < end; ++index)
                visit(usize(index), length, code++);
        }
    }

    auto lookup(unsigned length, unsigned code) const noexcept -> Option<usize> {
        if (length == 0 || length > max_length_ || code < first_code_[usize(length)]) return None();
        const auto offset = code - first_code_[usize(length)];
        const auto start  = first_symbol_[usize(length)];
        if (offset >= first_symbol_[usize(length + 1)] - start) return None();
        return Some(usize(start + offset));
    }
};
} // namespace licompto

export namespace licompto
{
template<unsigned Capacity, unsigned MaxBits = 16>
class CanonicalHuffman {
    static_assert(Capacity > 0);

    CanonicalHuffmanLayout<MaxBits> layout_;
    array<unsigned, Capacity>       symbols_ {};

public:
    // Uses bounded scratch space and a balanced fallback for overlong trees.
    static auto build_lengths(slice<unsigned>     frequencies,
                              mut_ref<unsigned[]> lengths,
                              unsigned            limit = MaxBits) noexcept -> CodecResult<empty> {
        if (! limit || limit > MaxBits || frequencies.len() > usize(Capacity) ||
            lengths.len() < frequencies.len())
            return Err(Error::InvalidData());
        const auto size = static_cast<unsigned>(frequencies.len().to_primitive());
        array<rstd::uint64_t, Capacity * 2> weights {};
        array<unsigned, Capacity * 2>       parent {};
        array<unsigned, Capacity>           used {};
        unsigned                            count = 0;
        for (unsigned i = 0; i < size; ++i) {
            lengths[usize(i)] = 0;
            if (frequencies[usize(i)] != 0) used[usize(count++)] = i;
            weights[usize(i)] = frequencies[usize(i)];
            parent[usize(i)]  = 0;
        }
        if (count > (1u << limit)) return Err(Error::InvalidData());
        if (count == 0) return Ok(empty {});
        if (count == 1) {
            lengths[usize(used[usize(0)])] = 1;
            return Ok(empty {});
        }
        auto nodes = size;
        for (unsigned merge = 1; merge < count; ++merge) {
            unsigned a = Capacity * 2, b = Capacity * 2;
            for (unsigned i = 0; i < nodes; ++i) {
                if (weights[usize(i)] == 0 || parent[usize(i)] != 0) continue;
                if (a == Capacity * 2 || weights[usize(i)] < weights[usize(a)]) {
                    b = a;
                    a = i;
                } else if (b == Capacity * 2 || weights[usize(i)] < weights[usize(b)])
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
        if (! overflow) return Ok(empty {});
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
        return Ok(empty {});
    }

    // A zero length leaves the indexed symbol unassigned.
    static auto from_lengths(slice<unsigned> lengths, unsigned limit = MaxBits) noexcept
        -> CodecResult<CanonicalHuffman> {
        if (lengths.len() > usize(Capacity)) return Err(Error::InvalidData());
        auto layout = CanonicalHuffmanLayout<MaxBits>::from_lengths(lengths, limit);
        if (layout.is_err()) return Err(layout.unwrap_err());
        CanonicalHuffman result;
        result.layout_ = layout.unwrap();
        result.layout_.write_symbols(lengths, [&result](unsigned offset, usize index) {
            result.symbols_[usize(offset)] = static_cast<unsigned>(index.to_primitive());
        });
        return Ok(rstd::move(result));
    }

    // Counts start at length one. Symbols follow canonical order within each length.
    static auto from_counts(slice<unsigned> counts, slice<unsigned> symbols) noexcept
        -> CodecResult<CanonicalHuffman> {
        auto layout = CanonicalHuffmanLayout<MaxBits>::from_counts(counts);
        if (layout.is_err()) return Err(layout.unwrap_err());
        CanonicalHuffman result;
        result.layout_ = layout.unwrap();
        if (symbols.len() != usize(result.symbol_count()) || symbols.len() > usize(Capacity))
            return Err(Error::InvalidData());
        for (usize index {}; index < symbols.len(); ++index)
            result.symbols_[index] = symbols[index];
        return Ok(rstd::move(result));
    }

    auto max_length() const noexcept -> unsigned { return layout_.max_length(); }
    auto symbol_count() const noexcept -> unsigned { return layout_.symbol_count(); }
    auto complete() const noexcept -> bool { return layout_.complete(); }

    void visit_codes(unsigned limit, auto visit) const noexcept {
        layout_.visit_codes(limit, [&](usize index, unsigned length, unsigned code) {
            visit(symbols_[index], length, code);
        });
    }

    // The caller supplies the bits in code order, with any unused high bits zero.
    auto lookup(unsigned length, unsigned code) const noexcept -> Option<u32> {
        auto index = layout_.lookup(length, code);
        if (index.is_none()) return None();
        return Some(u32(symbols_[*index]));
    }
};

template<unsigned MaxBits = 16>
class CanonicalHuffmanView {
    CanonicalHuffmanLayout<MaxBits> layout_;
    slice<u16>                      symbols_;

public:
    // Storage must outlive this view and stay unchanged while the view is in use.
    // Only assigned symbols use storage. A zero length leaves its symbol unassigned.
    static auto from_lengths(slice<unsigned> lengths,
                             mut_ref<u16[]>  storage [[clang::lifetimebound]],
                             unsigned        limit = MaxBits) noexcept
        -> CodecResult<CanonicalHuffmanView> {
        if (lengths.len() > usize(65536)) return Err(Error::InvalidData());
        auto layout = CanonicalHuffmanLayout<MaxBits>::from_lengths(lengths, limit);
        if (layout.is_err()) return Err(layout.unwrap_err());
        CanonicalHuffmanView result;
        result.layout_   = layout.unwrap();
        const auto count = usize(result.symbol_count());
        if (storage.len() < count) return Err(Error::InvalidData());
        result.layout_.write_symbols(lengths, [&storage](unsigned offset, usize index) {
            storage[usize(offset)] = u16(static_cast<rstd::uint16_t>(index.to_primitive()));
        });
        result.symbols_ = storage.as_ref().subslice(usize(), count);
        return Ok(result);
    }

    auto max_length() const noexcept -> unsigned { return layout_.max_length(); }
    auto symbol_count() const noexcept -> unsigned { return layout_.symbol_count(); }
    auto complete() const noexcept -> bool { return layout_.complete(); }

    // The caller supplies the bits in code order, with any unused high bits zero.
    auto lookup(unsigned length, unsigned code) const noexcept -> Option<u32> {
        auto index = layout_.lookup(length, code);
        if (index.is_none()) return None();
        return Some(u32(symbols_[*index].to_primitive()));
    }
};
} // namespace licompto
