"""Generate independent probe headers from the current scalar implementation."""

import argparse
from pathlib import Path


VARIANTS = {
    "scalar75": ("slots - slots / 4", None, None),
    "scalar62": ("slots / 2 + slots / 8", None, None),
    "scalar50": ("slots / 2", None, None),
    "scalar_distance4": ("slots - slots / 4", 4, False),
    "robin8": ("slots - slots / 4", 8, True),
    "robin4": ("slots - slots / 4", 4, True),
}


def replace_one(source, old, new):
    if source.count(old) != 1:
        raise ValueError(f"Unrecognized FlatTable source near {old!r}")
    return source.replace(old, new, 1)


def replace_method(source, method, following, replacement):
    begin = f"template<class Value>\n{method}"
    end = f"template<class Value>\n{following}"
    if source.count(begin) != 1 or source.count(end) != 1:
        raise ValueError(f"Unrecognized FlatTable method {method!r}")
    left = source.index(begin)
    right = source.index(end, left + len(begin))
    return source[:left] + replacement.strip() + "\n\n" + source[right:]


def add_resolved_erase(source):
    source = replace_one(
        source, "    void erase(std::int32_t key) noexcept;",
        "    void erase(std::int32_t key) noexcept;\n"
        "    bool take(std::int32_t key, Value& removed) noexcept;",
    )
    begin = source.index("template<class Value>\nvoid FlatTable<Value>::erase")
    end = source.index("template<class Value>\nvoid FlatTable<Value>::clear", begin)
    erase = source[begin:end]
    take = replace_one(erase, "void FlatTable<Value>::erase(std::int32_t key) noexcept",
                       "bool FlatTable<Value>::take(std::int32_t key, Value& removed) noexcept")
    take = replace_one(take, "        return;\n    }", "        return false;\n    }\n    removed = entries_[gap].value;")
    take = replace_one(take, "    --size_;\n}", "    --size_;\n    return true;\n}")
    return source[:end] + take + source[end:]


METADATA = """    static constexpr unsigned distanceBits = @BITS@;
    static constexpr unsigned tagBits = 8U - distanceBits;
    static constexpr unsigned tagMask = (1U << tagBits) - 1U;
    static constexpr unsigned largestCode = (1U << distanceBits) - 1U;
    static constexpr bool robinPlacement = @ROBIN@;

    static unsigned tagFor(std::uint32_t hash) noexcept {
        return (hash >> 28U) & tagMask;
    }

    static unsigned char controlFor(std::size_t distance, unsigned tag) noexcept {
        const auto code = distance >= largestCode - 1U ? largestCode : static_cast<unsigned>(distance) + 1U;
        return static_cast<unsigned char>((code << tagBits) | tag);
    }

    std::size_t distanceOf(std::size_t slot, unsigned control) const noexcept {
        const auto code = control >> tagBits;
        if (code != largestCode) {
            return code - 1U;
        }
        const auto mask = slots_ - 1U;
        return (slot - (hash(entries_[slot].key) & mask)) & mask;
    }

"""


FIND = """template<class Value>
std::size_t FlatTable<Value>::find(std::int32_t key) const noexcept {
    if (slots_ == 0) {
        return noSlot;
    }
    const auto mask = slots_ - 1U;
    const auto bits = hash(key);
    const auto tag = tagFor(bits);
    std::size_t distance = 0;
    for (auto slot = bits & mask; occupied_[slot]; slot = (slot + 1U) & mask, ++distance) {
        const auto control = occupied_[slot];
        if constexpr (robinPlacement) {
            const auto code = static_cast<unsigned>(control) >> tagBits;
            // A saturated code gives a lower bound. Use it only when exact.
            if (code != largestCode && code <= distance) {
                return noSlot;
            }
        }
        if ((control & tagMask) == tag && entries_[slot].key == key) {
            return slot;
        }
    }
    return noSlot;
}"""


PUT = """template<class Value>
void FlatTable<Value>::put(std::int32_t key, Value value) noexcept {
    assert(slots_ != 0);
    const auto mask = slots_ - 1U;
    const auto bits = hash(key);
    auto incomingTag = tagFor(bits);
    Entry incoming{key, value};
    std::size_t distance = 0;
    auto slot = bits & mask;
    while (occupied_[slot]) {
        const auto control = occupied_[slot];
        if ((control & tagMask) == incomingTag && entries_[slot].key == incoming.key) {
            entries_[slot].value = incoming.value;
            return;
        }
        if constexpr (robinPlacement) {
            const auto resident = distanceOf(slot, control);
            if (resident < distance) {
                // The early-out rule precludes a duplicate beyond the first swap.
                std::swap(entries_[slot], incoming);
                occupied_[slot] = controlFor(distance, incomingTag);
                incomingTag = control & tagMask;
                distance = resident;
            }
        }
        slot = (slot + 1U) & mask;
        ++distance;
    }
    assert(size_ < slots_ - slots_ / 4);
    entries_[slot] = incoming;
    occupied_[slot] = controlFor(distance, incomingTag);
    ++size_;
}"""


ERASE = """template<class Value>
void FlatTable<Value>::erase(std::int32_t key) noexcept {
    auto gap = find(key);
    if (gap == noSlot) {
        return;
    }
    const auto mask = slots_ - 1U;
    for (auto slot = (gap + 1U) & mask; occupied_[slot]; slot = (slot + 1U) & mask) {
        const auto control = occupied_[slot];
        const auto distance = distanceOf(slot, control);
        const auto shift = (slot - gap) & mask;
        if constexpr (robinPlacement) {
            if (distance == 0) {
                break;
            }
        }
        if (distance >= shift) {
            entries_[gap] = entries_[slot];
            occupied_[gap] = controlFor(distance - shift, control & tagMask);
            gap = slot;
        }
    }
    occupied_[gap] = 0;
    --size_;
}"""


def generate(source, limit, distance_bits, robin_placement):
    density = limit.replace("slots", "slots_")
    if distance_bits is not None:
        begin = source.index("    static unsigned char fingerprint(")
        end = source.index("    std::uint32_t hash(", begin)
        metadata = METADATA.replace("@BITS@", str(distance_bits)).replace(
            "@ROBIN@", "true" if robin_placement else "false"
        )
        source = source[:begin] + metadata + source[end:]
        source = replace_method(source, "std::size_t FlatTable<Value>::find", "bool FlatTable<Value>::get", FIND)
        source = replace_method(source, "void FlatTable<Value>::put", "void FlatTable<Value>::erase", PUT)
        source = replace_method(source, "void FlatTable<Value>::erase", "void FlatTable<Value>::clear", ERASE)
    source = replace_one(source, "while (pairs > slots - slots / 4)", f"while (pairs > {limit})")
    source = replace_one(source, "assert(size_ < slots_ - slots_ / 4)", f"assert(size_ < {density})")
    source = replace_one(source, "if (pairs > slots_ - slots_ / 4)", f"if (pairs > {density})")
    return replace_one(
        add_resolved_erase(source),
        "    bits ^= bits >> 16;\n    return bits;",
        """    bits ^= bits >> 16;
#ifdef OMP_INDEX_PROBE_SYNTHETIC
    // Synthetic test only. Cluster all homes before wraparound while keeping tag bits.
    return (bits & UINT32_C(0xfff00000)) | UINT32_C(0x000ffffc);
#else
    return bits;
#endif""",
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scalar_header", type=Path)
    parser.add_argument("build_headers", type=Path)
    args = parser.parse_args()
    source = args.scalar_header.read_text(encoding="utf-8")
    for name, variant in VARIANTS.items():
        path = args.build_headers / name / "core" / "flat_table.hpp"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(generate(source, *variant), encoding="utf-8")


if __name__ == "__main__":
    main()
