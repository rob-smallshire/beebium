// Copyright 2026 Robert Smallshire <robert@smallshire.org.uk>
//
// This file is part of Beebium.
//
// Beebium is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. Beebium is distributed in the hope that it will
// be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
// FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
// You should have received a copy of the GNU General Public License along with Beebium.
// If not, see <https://www.gnu.org/licenses/>.

// A PALPROM carrier (#335): one sideways ROM socket holding a 32K, 64K or
// 128K EPROM whose 16K window a PAL switches between banks when the CPU
// reads particular offsets in the window. Computer Concepts, Acornsoft, PRES,
// Watford Electronics and others shipped software this way.
//
// The carrier knows no scheme. What switches it is data, a PalpromSpec,
// which the ROM's library sidecar carries (its "palprom" block) and which
// compile_palprom expands, when the ROM is fitted, into a table with one
// entry per offset in the window: a read is a lookup and at most a compare.
// A spec is a list of triggers, each a (mask, match) pair on the offset and
// the bank it selects, a constant or the low N bits of the offset, and
// optionally the bank that must already be selected for it to act. Triggers
// are tried in order and the first that matches acts. Every scheme BeebEm
// and MAME model (after Nigel Barnes's work) is such a list.
//
// All switching is on reads: a write to the window does nothing. The switch
// takes effect on the read that triggers it, and that read is served from
// the bank it selects, as BeebEm does. The equations are reconstructed from
// behaviour, not from the PALs' fuse maps.
//
// The bank register powers up at 0. Break leaves it: the PALs have no reset
// line. That is unverified against hardware.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace beebium {

// How the window is served from the selected bank.
enum class PalpromWindow : uint8_t {
    // The whole 16K window is the selected 16K bank.
    Full16K,
    // The Watford carriers: the lower 8K of the window is always the image's
    // first 8K, and the upper 8K is the selected 8K bank (bank 0's upper half
    // is therefore the same bytes as the lower half).
    Upper8K,
};

struct PalpromTrigger {
    uint16_t mask = 0;
    uint16_t match = 0;
    // The bank selected: a constant, or, when address_bits is set, the low
    // address_bits bits of the offset read.
    uint8_t bank = 0;
    std::optional<uint8_t> address_bits;
    // When set, the trigger acts only while this bank is selected.
    std::optional<uint8_t> when_bank;
};

struct PalpromSpec {
    PalpromWindow window = PalpromWindow::Full16K;
    std::vector<PalpromTrigger> triggers;

    bool operator==(const PalpromSpec& other) const;
};

inline bool operator==(const PalpromTrigger& a, const PalpromTrigger& b) {
    return a.mask == b.mask && a.match == b.match && a.bank == b.bank &&
           a.address_bits == b.address_bits && a.when_bank == b.when_bank;
}

inline bool PalpromSpec::operator==(const PalpromSpec& other) const {
    return window == other.window && triggers == other.triggers;
}

// A bank's size in bytes for a window.
constexpr std::size_t palprom_bank_size(PalpromWindow window) {
    return window == PalpromWindow::Full16K ? 16384 : 8192;
}

// The window's name as a sidecar spells it.
constexpr const char* palprom_window_name(PalpromWindow window) {
    return window == PalpromWindow::Full16K ? "16k" : "upper-8k";
}

// The largest image a carrier takes.
inline constexpr std::size_t PALPROM_MAX_IMAGE_SIZE = 128 * 1024;

// A spec compiled against an image's size: the action for each offset, and
// for each bank too when a trigger has a precondition.
class PalpromTable {
public:
    static constexpr std::size_t window_size = 16384;
    // An entry: NONE, a constant bank (below 0x80), or ADDRESS_BITS | n.
    static constexpr uint8_t NONE = 0xFF;
    static constexpr uint8_t ADDRESS_BITS = 0x80;

    PalpromTable() = default;
    PalpromTable(std::vector<uint8_t> entries, bool per_bank, unsigned bank_count)
        : entries_(std::move(entries)), per_bank_(per_bank), bank_count_(bank_count) {}

    // The bank a read of `offset` selects while `bank` is selected: `bank`
    // itself when nothing acts.
    uint8_t next_bank(uint8_t bank, uint16_t offset) const {
        const uint8_t entry = entries_[per_bank_ ? (std::size_t{bank} << 14) | offset : offset];
        if (entry == NONE) return bank;
        if (entry & ADDRESS_BITS) {
            return static_cast<uint8_t>(offset & ((1u << (entry & 0x0F)) - 1));
        }
        return entry;
    }

    unsigned bank_count() const { return bank_count_; }

private:
    std::vector<uint8_t> entries_;
    bool per_bank_ = false;
    unsigned bank_count_ = 0;
};

// Compile `spec` for an image of `image_size` bytes. Throws
// std::invalid_argument with a clause saying what is wrong ("its palprom trigger 2
// selects bank 4, and the image has 4 banks"), to follow "because".
inline PalpromTable compile_palprom(const PalpromSpec& spec, std::size_t image_size) {
    const std::size_t bank_size = palprom_bank_size(spec.window);
    const std::string window = palprom_window_name(spec.window);
    if (image_size > PALPROM_MAX_IMAGE_SIZE) {
        throw std::invalid_argument("its image is " + std::to_string(image_size / 1024) +
                                    "K, and a PALPROM is at most 128K");
    }
    if (image_size == 0 || image_size % bank_size != 0 || image_size / bank_size < 2) {
        throw std::invalid_argument("its image is " + std::to_string(image_size) +
                                    " bytes, which is not two or more " +
                                    std::to_string(bank_size / 1024) + "K banks for the '" +
                                    window + "' window");
    }
    const auto bank_count = static_cast<unsigned>(image_size / bank_size);
    if (spec.triggers.empty()) throw std::invalid_argument("its palprom block has no triggers");
    bool per_bank = false;
    for (std::size_t i = 0; i < spec.triggers.size(); ++i) {
        const auto& t = spec.triggers[i];
        const std::string which = "its palprom trigger " + std::to_string(i + 1);
        if (t.mask > 0x3FFF || t.match > 0x3FFF) {
            throw std::invalid_argument(which + " is outside &0000-&3FFF");
        }
        if ((t.match & t.mask) != t.match) {
            throw std::invalid_argument(which + " matches bits its mask does not test");
        }
        if (t.address_bits) {
            if (*t.address_bits < 1 || (1u << *t.address_bits) > bank_count) {
                throw std::invalid_argument(which + " takes the bank from " +
                                            std::to_string(*t.address_bits) +
                                            " address bits, and the image has " +
                                            std::to_string(bank_count) + " banks");
            }
        } else if (t.bank >= bank_count) {
            throw std::invalid_argument(which + " selects bank " + std::to_string(t.bank) +
                                        ", and the image has " + std::to_string(bank_count) +
                                        " banks");
        }
        if (t.when_bank) {
            if (*t.when_bank >= bank_count) {
                throw std::invalid_argument(which + " acts in bank " +
                                            std::to_string(*t.when_bank) +
                                            ", and the image has " +
                                            std::to_string(bank_count) + " banks");
            }
            per_bank = true;
        }
    }
    const std::size_t tables = per_bank ? bank_count : 1;
    std::vector<uint8_t> entries(tables * PalpromTable::window_size, PalpromTable::NONE);
    for (std::size_t current = 0; current < tables; ++current) {
        for (uint32_t offset = 0; offset < PalpromTable::window_size; ++offset) {
            for (const auto& t : spec.triggers) {
                if ((offset & t.mask) != t.match) continue;
                if (t.when_bank && *t.when_bank != current) continue;
                entries[(current << 14) | offset] =
                    t.address_bits ? static_cast<uint8_t>(PalpromTable::ADDRESS_BITS |
                                                          *t.address_bits)
                                   : t.bank;
                break;
            }
        }
    }
    return PalpromTable(std::move(entries), per_bank, bank_count);
}

// The carrier: the whole image, the bank register and the compiled table.
class PalpromCarrier {
public:
    // Throws std::invalid_argument as compile_palprom does.
    PalpromCarrier(std::span<const uint8_t> image, const PalpromSpec& spec)
        : image_(image.begin(), image.end()),
          window_(spec.window),
          table_(compile_palprom(spec, image.size())) {}

    // A CPU read of the window: switch first, then serve from the bank
    // selected after the switch.
    uint8_t read(uint16_t offset) {
        offset &= 0x3FFF;
        bank_ = table_.next_bank(bank_, offset);
        return serve(offset);
    }

    // The byte a read would return from the bank selected now, switching
    // nothing: for the debugger and SidewaysService.
    uint8_t peek(uint16_t offset) const { return serve(offset & 0x3FFF); }

    uint8_t bank() const { return bank_; }
    void set_bank(uint8_t bank) { bank_ = static_cast<uint8_t>(bank % table_.bank_count()); }
    unsigned bank_count() const { return table_.bank_count(); }
    PalpromWindow window() const { return window_; }
    std::size_t image_size() const { return image_.size(); }
    std::span<const uint8_t> image() const { return image_; }

private:
    uint8_t serve(uint16_t offset) const {
        if (window_ == PalpromWindow::Full16K) {
            return image_[(std::size_t{bank_} << 14) | offset];
        }
        if (offset < 0x2000) return image_[offset];
        return image_[(std::size_t{bank_} << 13) | (offset & 0x1FFF)];
    }

    std::vector<uint8_t> image_;
    PalpromWindow window_;
    PalpromTable table_;
    uint8_t bank_ = 0;
};

}  // namespace beebium
