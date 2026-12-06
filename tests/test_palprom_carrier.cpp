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

// The PALPROM carrier (#335) against the ten switching schemes BeebEm's
// PALRom.cpp models, on synthetic images whose every bank is filled with its
// own byte, so the byte a read returns says which bank served it.

#include <beebium/devices/AliasedBankedMemory.hpp>
#include <beebium/devices/ConfigurableBankedMemory.hpp>
#include <beebium/devices/ConfigurableSlot.hpp>
#include <beebium/devices/PalpromCarrier.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

using namespace beebium;

namespace {

constexpr uint8_t bank_byte(unsigned bank) { return static_cast<uint8_t>(0xA0 + bank); }

// An image of `banks` banks of `bank_size` bytes, bank b filled with
// bank_byte(b).
std::vector<uint8_t> banked_image(unsigned banks, std::size_t bank_size) {
    std::vector<uint8_t> image(banks * bank_size);
    for (unsigned b = 0; b < banks; ++b) {
        std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(b * bank_size), bank_size,
                    bank_byte(b));
    }
    return image;
}

PalpromTrigger to(uint16_t mask, uint16_t match, uint8_t bank) {
    return PalpromTrigger{mask, match, bank, std::nullopt, std::nullopt};
}

PalpromTrigger to_when(uint16_t mask, uint16_t match, uint8_t bank, uint8_t when) {
    return PalpromTrigger{mask, match, bank, std::nullopt, when};
}

PalpromSpec full(std::vector<PalpromTrigger> triggers) {
    return PalpromSpec{PalpromWindow::Full16K, std::move(triggers)};
}

PalpromSpec upper(std::vector<PalpromTrigger> triggers) {
    return PalpromSpec{PalpromWindow::Upper8K, std::move(triggers)};
}

// The ten schemes, as their sidecars carry them.
PalpromSpec cciword() {
    return full({to(0x3FE0, 0x0060, 0), to(0x3FE0, 0x3FC0, 0), to(0x3FE0, 0x0040, 1),
                 to(0x3FE0, 0x3FA0, 1), to(0x3FE0, 0x3FE0, 1)});
}

PalpromSpec ccibase() {
    return full({to(0x3FE0, 0x3F80, 0), to(0x3FE0, 0x3FA0, 1), to(0x3FE0, 0x3FC0, 2),
                 to(0x3FE0, 0x3FE0, 3)});
}

PalpromSpec ccispell() {
    return full({to(0x3FFF, 0x3FE0, 0), to_when(0x3FE0, 0x3FC0, 1, 0),
                 to_when(0x3FE0, 0x3FA0, 2, 0), to_when(0x3FE0, 0x3F80, 3, 0),
                 to_when(0x3FE0, 0x3F60, 4, 0), to_when(0x3FE0, 0x3F40, 5, 0),
                 to_when(0x3FE0, 0x3F20, 6, 0), to_when(0x3FE0, 0x3F00, 7, 0)});
}

PalpromSpec acotrilogy() {
    PalpromTrigger t{0x3FF8, 0x3FF8, 0, uint8_t{2}, std::nullopt};
    return full({t});
}

PalpromSpec presabe() { return full({to(0x3FFC, 0x3FF8, 1), to(0x3FFC, 0x3FFC, 0)}); }

PalpromSpec presabep() { return full({to(0x3FFC, 0x3FF8, 0), to(0x3FFC, 0x3FFC, 1)}); }

PalpromSpec watqst() {
    return upper({to(0x3FE0, 0x0820, 2), to(0x3FE0, 0x11E0, 1), to(0x3FE0, 0x12C0, 3),
                  to(0x3FE0, 0x1340, 0)});
}

PalpromSpec watwap() {
    std::vector<PalpromTrigger> triggers;
    for (uint8_t n = 0; n < 8; ++n) {
        triggers.push_back(to(0x3FE0, static_cast<uint16_t>(0x1F00 + 0x20 * n), n));
    }
    return upper(std::move(triggers));
}

PalpromSpec watted() {
    return upper({to(0x3FE0, 0x1F80, 0), to(0x3FE0, 0x1FA0, 1), to(0x3FE0, 0x1FC0, 2),
                  to(0x3FE0, 0x1FE0, 3)});
}

PalpromSpec wwplusii() { return full({to(0x3FE0, 0x3F80, 0), to(0x3FE0, 0x3FA0, 1)}); }

// Read `offset` and require the bank it leaves selected and the byte it
// returned, which comes from the bank after the switch.
void require_read(PalpromCarrier& carrier, uint16_t offset, unsigned bank) {
    INFO("offset " << offset << ", expecting bank " << bank);
    REQUIRE(carrier.read(offset) == bank_byte(bank));
    REQUIRE(carrier.bank() == bank);
}

}  // namespace

TEST_CASE("A PALPROM carrier powers up in bank 0", "[palprom]") {
    const auto image = banked_image(2, 16384);
    PalpromCarrier carrier(image, cciword());
    REQUIRE(carrier.bank() == 0);
    REQUIRE(carrier.bank_count() == 2);
    REQUIRE(carrier.read(0x1000) == bank_byte(0));
}

TEST_CASE("The CCI Inter-Word type carrier switches at both ends of the window", "[palprom]") {
    const auto image = banked_image(2, 16384);
    PalpromCarrier carrier(image, cciword());
    require_read(carrier, 0x3FE0, 1);  // served from bank 1: switch, then serve
    require_read(carrier, 0x3FFF, 1);
    require_read(carrier, 0x0060, 0);
    require_read(carrier, 0x0040, 1);
    require_read(carrier, 0x007F, 0);
    require_read(carrier, 0x3FA0, 1);
    require_read(carrier, 0x3FC0, 0);
    require_read(carrier, 0x3FDF, 0);
    require_read(carrier, 0x005F, 1);
    require_read(carrier, 0x1234, 1);  // nothing else switches
    require_read(carrier, 0x0020, 1);
}

TEST_CASE("The CCI Inter-Base carrier selects four banks at the top", "[palprom]") {
    const auto image = banked_image(4, 16384);
    PalpromCarrier carrier(image, ccibase());
    require_read(carrier, 0x3FE0, 3);
    require_read(carrier, 0x3FC0, 2);
    require_read(carrier, 0x3FA0, 1);
    require_read(carrier, 0x3F80, 0);
    require_read(carrier, 0x3FBF, 1);
    require_read(carrier, 0x3F7F, 1);
}

TEST_CASE("The CCI SpellMaster type carrier selects only from bank 0", "[palprom]") {
    const auto image = banked_image(8, 16384);
    PalpromCarrier carrier(image, ccispell());

    SECTION("each select trigger from bank 0, and the exact reset") {
        const uint16_t selects[] = {0x3FC0, 0x3FA0, 0x3F80, 0x3F60, 0x3F40, 0x3F20, 0x3F00};
        for (unsigned n = 1; n <= 7; ++n) {
            require_read(carrier, selects[n - 1], n);
            require_read(carrier, 0x3FE0, 0);
        }
    }
    SECTION("a select trigger is ignored outside bank 0") {
        require_read(carrier, 0x3FC0, 1);
        require_read(carrier, 0x3FA0, 1);
        require_read(carrier, 0x3F00, 1);
    }
    SECTION("only the exact &3FE0 resets") {
        require_read(carrier, 0x3F40, 5);
        require_read(carrier, 0x3FE1, 5);
        require_read(carrier, 0x3FFF, 5);
        require_read(carrier, 0x3FE0, 0);
        require_read(carrier, 0x3FE1, 0);
    }
}

TEST_CASE("The Acornsoft trilogy carrier takes the bank from the address", "[palprom]") {
    const auto image = banked_image(4, 16384);
    PalpromCarrier carrier(image, acotrilogy());
    require_read(carrier, 0x3FF9, 1);
    require_read(carrier, 0x3FFA, 2);
    require_read(carrier, 0x3FFB, 3);
    require_read(carrier, 0x3FF8, 0);
    require_read(carrier, 0x3FFF, 3);
    require_read(carrier, 0x3FFC, 0);
    require_read(carrier, 0x3FF7, 0);
    require_read(carrier, 0x1FF9, 0);
}

TEST_CASE("The PRES ABE and ABE Plus carriers are each other's mirror", "[palprom]") {
    const auto image = banked_image(2, 16384);
    SECTION("ABE") {
        PalpromCarrier carrier(image, presabe());
        require_read(carrier, 0x3FF8, 1);
        require_read(carrier, 0x3FFC, 0);
        require_read(carrier, 0x3FFB, 1);
        require_read(carrier, 0x3FFF, 0);
        require_read(carrier, 0x3FF7, 0);
    }
    SECTION("ABE Plus") {
        PalpromCarrier carrier(image, presabep());
        require_read(carrier, 0x3FFC, 1);
        require_read(carrier, 0x3FF8, 0);
        require_read(carrier, 0x3FFF, 1);
        require_read(carrier, 0x3FFB, 0);
    }
}

TEST_CASE("The Watford Quest carrier switches only the upper 8K", "[palprom]") {
    const auto image = banked_image(4, 8192);
    PalpromCarrier carrier(image, watqst());
    // The triggers lie in the fixed lower half, which always reads bank 0's
    // first 8K, whatever is selected.
    REQUIRE(carrier.read(0x0820) == bank_byte(0));
    REQUIRE(carrier.bank() == 2);
    REQUIRE(carrier.read(0x2000) == bank_byte(2));
    REQUIRE(carrier.read(0x11E0) == bank_byte(0));
    REQUIRE(carrier.read(0x3FFF) == bank_byte(1));
    REQUIRE(carrier.read(0x12C0) == bank_byte(0));
    REQUIRE(carrier.read(0x2ABC) == bank_byte(3));
    REQUIRE(carrier.read(0x1340) == bank_byte(0));
    REQUIRE(carrier.bank() == 0);
    REQUIRE(carrier.read(0x3000) == bank_byte(0));
}

TEST_CASE("A Watford carrier's bank 0 upper half is its lower half", "[palprom]") {
    std::vector<uint8_t> image(32768);
    for (std::size_t i = 0; i < image.size(); ++i) image[i] = static_cast<uint8_t>(i * 7 + (i >> 8));
    PalpromCarrier carrier(image, watqst());
    for (uint16_t offset = 0; offset < 0x2000; offset += 0x111) {
        REQUIRE(carrier.peek(static_cast<uint16_t>(0x2000 + offset)) == image[offset]);
    }
    carrier.read(0x0820);
    REQUIRE(carrier.peek(0x2005) == image[2 * 8192 + 5]);
    REQUIRE(carrier.peek(0x0005) == image[5]);
}

TEST_CASE("The Watford Wapping Editor carrier selects eight 8K banks", "[palprom]") {
    const auto image = banked_image(8, 8192);
    PalpromCarrier carrier(image, watwap());
    for (unsigned n = 0; n < 8; ++n) {
        carrier.read(static_cast<uint16_t>(0x1F00 + 0x20 * n + 3));
        REQUIRE(carrier.bank() == n);
        REQUIRE(carrier.read(0x2400) == bank_byte(n));
        REQUIRE(carrier.read(0x0400) == bank_byte(0));
    }
}

TEST_CASE("The Watford TED carrier selects four 8K banks", "[palprom]") {
    const auto image = banked_image(4, 8192);
    PalpromCarrier carrier(image, watted());
    const uint16_t selects[] = {0x1FE0, 0x1FC0, 0x1FA0, 0x1F80};
    for (unsigned i = 0; i < 4; ++i) {
        carrier.read(selects[i]);
        REQUIRE(carrier.bank() == 3 - i);
        REQUIRE(carrier.read(0x3800) == bank_byte(3 - i));
    }
    carrier.read(0x1F7F);
    REQUIRE(carrier.bank() == 0);
}

TEST_CASE("The Wordwise Plus II type carrier selects two banks", "[palprom]") {
    const auto image = banked_image(2, 16384);
    PalpromCarrier carrier(image, wwplusii());
    require_read(carrier, 0x3FA0, 1);
    require_read(carrier, 0x3FC0, 1);
    require_read(carrier, 0x3FE0, 1);
    require_read(carrier, 0x3F80, 0);
    require_read(carrier, 0x3F9F, 0);
}

TEST_CASE("Triggers are tried in order and the first that matches acts", "[palprom]") {
    const auto image = banked_image(4, 16384);
    PalpromCarrier carrier(image, full({to(0x3FFF, 0x3FE0, 2), to(0x3FE0, 0x3FE0, 3)}));
    require_read(carrier, 0x3FE0, 2);
    require_read(carrier, 0x3FE1, 3);
}

TEST_CASE("A peek of a PALPROM switches nothing", "[palprom]") {
    const auto image = banked_image(2, 16384);
    PalpromCarrier carrier(image, cciword());
    REQUIRE(carrier.peek(0x3FE0) == bank_byte(0));
    REQUIRE(carrier.bank() == 0);
}

TEST_CASE("A sideways slot with a PALPROM fitted reads through it", "[palprom]") {
    const auto image = banked_image(2, 16384);
    ConfigurableSlot slot;
    slot.fit_carrier(std::make_shared<PalpromCarrier>(image, cciword()), "inter-word");
    REQUIRE(slot.type() == SlotType::Rom);
    REQUIRE(slot.is_populated());
    REQUIRE(slot.image_name() == "inter-word");
    REQUIRE(slot.carrier() != nullptr);

    SECTION("a read switches; a peek does not") {
        REQUIRE(slot.peek(0x3FE0) == bank_byte(0));
        REQUIRE(slot.read(0x3FE0) == bank_byte(1));
        REQUIRE(slot.peek(0x0000) == bank_byte(1));
    }
    SECTION("writes do nothing") {
        slot.write(0x3FE0, 0x55);
        slot.write(0x1000, 0x55);
        REQUIRE(slot.carrier()->bank() == 0);
        REQUIRE(slot.read(0x1000) == bank_byte(0));
    }
    SECTION("the slot's own bytes are bank 0's, for its header") {
        REQUIRE(slot.data()[0x1000] == bank_byte(0));
    }
    SECTION("refitting the slot takes the carrier out") {
        slot.set_type(SlotType::Rom);
        REQUIRE(slot.carrier() == nullptr);
    }
}

TEST_CASE("A PALPROM in a Model B socket and a ROM/RAM board slot", "[palprom]") {
    const auto image = banked_image(2, 16384);
    SECTION("Model B") {
        AliasedBankedMemory memory;
        memory.fit_sideways_carrier(13, std::make_shared<PalpromCarrier>(image, cciword()), "x");
        memory.select_bank(13);
        REQUIRE(memory.peek(0x3FE0) == bank_byte(0));
        REQUIRE(memory.peek_bank(13, 0x3FE0) == bank_byte(0));
        REQUIRE(memory.read(0x3FE0) == bank_byte(1));
        REQUIRE(memory.read(0x0000) == bank_byte(1));
        REQUIRE(memory.slot_info(13).type == SlotType::Rom);
    }
    SECTION("ROM/RAM board") {
        ConfigurableBankedMemory memory;
        memory.fit_sideways_carrier(5, std::make_shared<PalpromCarrier>(image, cciword()), "x");
        memory.select_bank(5);
        REQUIRE(memory.peek(0x3FE0) == bank_byte(0));
        REQUIRE(memory.peek_bank(5, 0x3FE0) == bank_byte(0));
        REQUIRE(memory.read(0x3FE0) == bank_byte(1));
        REQUIRE(memory.read(0x0000) == bank_byte(1));
    }
}

TEST_CASE("A malformed PALPROM spec is refused with a reason", "[palprom]") {
    using Catch::Matchers::Equals;
    auto refusal = [](const PalpromSpec& spec, std::size_t size) -> std::string {
        try {
            compile_palprom(spec, size);
        } catch (const std::invalid_argument& e) {
            return e.what();
        }
        return "";
    };
    REQUIRE_THAT(refusal(cciword(), 16384),
                 Equals("its image is 16384 bytes, which is not two or more 16K banks for "
                        "the '16k' window"));
    REQUIRE_THAT(refusal(cciword(), 40000),
                 Equals("its image is 40000 bytes, which is not two or more 16K banks for "
                        "the '16k' window"));
    REQUIRE_THAT(refusal(watted(), 8192),
                 Equals("its image is 8192 bytes, which is not two or more 8K banks for the "
                        "'upper-8k' window"));
    REQUIRE_THAT(refusal(cciword(), 256 * 1024),
                 Equals("its image is 256K, and a PALPROM is at most 128K"));
    REQUIRE_THAT(refusal(full({}), 32768), Equals("its palprom block has no triggers"));
    REQUIRE_THAT(refusal(full({to(0x7FE0, 0x3FE0, 1)}), 32768),
                 Equals("its palprom trigger 1 is outside &0000-&3FFF"));
    REQUIRE_THAT(refusal(full({to(0x3FE0, 0x3FE0, 0), to(0x3FE0, 0x3FE1, 1)}), 32768),
                 Equals("its palprom trigger 2 matches bits its mask does not test"));
    REQUIRE_THAT(refusal(full({to(0x3FE0, 0x3FE0, 2)}), 32768),
                 Equals("its palprom trigger 1 selects bank 2, and the image has 2 banks"));
    REQUIRE_THAT(refusal(full({to_when(0x3FE0, 0x3FE0, 1, 2)}), 32768),
                 Equals("its palprom trigger 1 acts in bank 2, and the image has 2 banks"));
    REQUIRE_THAT(refusal(full({PalpromTrigger{0x3FF8, 0x3FF8, 0, uint8_t{2}, std::nullopt}}),
                         32768),
                 Equals("its palprom trigger 1 takes the bank from 2 address bits, and the "
                        "image has 2 banks"));
}
