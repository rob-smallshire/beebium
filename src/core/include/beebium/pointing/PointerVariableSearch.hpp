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

#ifndef BEEBIUM_POINTING_POINTER_VARIABLE_SEARCH_HPP
#define BEEBIUM_POINTING_POINTER_VARIABLE_SEARCH_HPP

#include "GuestRam.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace beebium {

// Where a guest keeps one coordinate of its pointer. A value is at
// `origin + scale * value` in graphics units; a search finds only those that
// are in graphics units already.
struct PointerVariable {
    std::string region;
    uint32_t address;
    int units_per_count;
    int lowest;  // of the values seen
    int highest;
    double scale = 1.0;
    double origin = 0.0;
};

// Finds the word of guest RAM holding one coordinate of the guest's pointer,
// by watching what moves when the mouse does. It only reads.
//
// The counts the mouse emits are judged in batches of one direction. The word
// moves the way the counts went, by no more than they account for, and stays
// still while only the other axis moves. It may move by less: software loses
// counts when it polls the mouse, and stops its pointer at the screen's edge.
// So the units a count adds are learned from the size of the word's steps,
// which a lost count does not change, and not from how far it went.
//
// All of RAM is read only while searching. Once found, a word is all that is
// read, and each batch goes on testing it. If it stops following the mouse, the
// words known or found before are tried ahead of another search, since the
// likely cause is that the guest's software has changed.
class PointerVariableSearch {
public:
    // The coordinate runs from 0 to below `limit`.
    explicit PointerVariableSearch(int limit) : limit_(limit) {}

    // The variables the guest's software is documented to keep, tried before
    // searching and followed ahead of any other.
    void know(std::vector<PointerVariable> variables) { known_ = std::move(variables); }

    // A variable found by an earlier search, tried before searching, believed after one batch instead of
    // several.
    void remember(PointerVariable variable) {
        std::erase_if(remembered_, [&](const PointerVariable& v) {
            return v.region == variable.region && v.address == variable.address;
        });
        remembered_.insert(remembered_.begin(), std::move(variable));
        if (remembered_.size() > MOST_REMEMBERED) remembered_.pop_back();
    }

    // Once a frame. `requested` and `emitted` are the counts asked of this axis
    // and worked off by it since the start, and `other_emitted` the other
    // axis's.
    void frame(const GuestRam& ram, int64_t requested, int64_t emitted, int64_t other_emitted) {
        for (auto& candidate : candidates_) candidate.sample(ram.word(candidate.offset));
        if (pause_ > 0) {
            --pause_;
            return;
        }
        const int64_t step = emitted - last_emitted_;
        last_emitted_ = emitted;
        if (!in_batch_) {
            // Nothing is read until the mouse is used.
            if (requested != 0) begin_batch(ram, requested, emitted, other_emitted);
            return;
        }
        if ((step > 0 && direction_ < 0) || (step < 0 && direction_ > 0)) {
            begin_batch(ram, requested, emitted, other_emitted);
            return;
        }
        if (step != 0) direction_ = step > 0 ? 1 : -1;

        const int64_t counts = emitted - first_emitted_;
        const bool still = first_requested_ == first_emitted_ && requested == first_requested_;
        if (std::llabs(counts) >= BATCH_COUNTS) {
            if (candidates_.empty()) {
                find_candidates(ram, counts);
            } else {
                judge([&](const Candidate& c) { return c.follows(counts, limit_); });
            }
        } else if (still && std::llabs(other_emitted - first_other_emitted_) >= BATCH_COUNTS) {
            judge([](const Candidate& c) {
                return c.value == c.first_value ? Verdict::Still : Verdict::Miss;
            });
        } else {
            return;
        }
        if (stage_ != Stage::Tracking) confirm(ram);
        if (candidates_.empty()) next_stage();
        if (pause_ > 0) return;
        begin_batch(ram, requested, emitted, other_emitted);
    }

    // In graphics units.
    struct Found {
        double position;
        double units_per_count;
    };
    std::optional<Found> found() const {
        if (stage_ != Stage::Tracking) return std::nullopt;
        const auto& best = *std::min_element(candidates_.begin(), candidates_.end(), preferred);
        return Found{best.origin + best.scale * best.value,
                     std::abs(best.scale) * best.units_per_count()};
    }

    // Every variable found by searching, now or before, the one followed first.
    std::vector<PointerVariable> variables(const GuestRam& ram) const {
        PointerVariableSearch latest(*this);
        latest.remember_candidates(ram);
        return latest.remembered_;
    }

private:
    static constexpr int BATCH_COUNTS = 16;
    static constexpr int BATCHES_TO_CONFIRM = 4;
    static constexpr size_t MOST_REMEMBERED = 8;
    static constexpr int MISSES_TO_DROP = 2;
    // Batches each way a found word may ignore before it is taken to be out of
    // use. A pointer the guest is holding ignores them one way only.
    static constexpr int IGNORED_TO_DROP = 2;
    static constexpr int FRAMES_BETWEEN_SEARCHES = 25;
    // Counts the word may be ahead or behind by at each end of a batch.
    static constexpr int SLACK_COUNTS = 2;
    static constexpr int MAX_UNITS_PER_COUNT = 16;
    // A change of less than this is the mouse's, whatever the units.
    static constexpr int LEAST_LEAP = 128;
    static constexpr int MOST_COUNTS_A_FRAME = 12;

    enum class Stage {
        Recalling,  // trying the words remembered
        Scanning,   // all of RAM, then the words that have passed so far
        Tracking,   // reading the words found
    };

    enum class Verdict {
        Moved,    // as the counts say it should
        AtEdge,   // it did not, and is as far that way as it has been
        Ignored,  // it did not
        Still,    // and there were no counts
        Miss,
    };

    struct Candidate {
        size_t offset;
        int first_value;  // at the start of the batch
        int value;
        int lowest;
        int highest;
        unsigned steps;  // every change's size, ORed
        int ups = 0;
        int downs = 0;
        int misses = 0;   // in a row
        int ups_ignored = 0;  // since it last moved
        int downs_ignored = 0;
        bool known = false;
        bool doubted = false;
        double scale = 1.0;  // as a PointerVariable's
        double origin = 0.0;

        int range() const { return highest - lowest; }

        // The largest power of two that every step is a multiple of.
        int units_per_count() const {
            return static_cast<int>(
                std::min<unsigned>(steps & (0u - steps), MAX_UNITS_PER_COUNT));
        }

        // The guest writes a word a byte at a time, so one read between the
        // two is out by 256. No frame's counts move it so far, so a leap is
        // believed when the next frame bears it out.
        void sample(int now) {
            doubted = !doubted && std::abs(now - value) >
                                      std::max(LEAST_LEAP, units_per_count() * MOST_COUNTS_A_FRAME);
            if (doubted) return;
            steps |= static_cast<unsigned>(std::abs(now - value));
            value = now;
            lowest = std::min(lowest, now);
            highest = std::max(highest, now);
        }

        Verdict follows(int64_t counts, int limit) const {
            const bool rising = (counts > 0) == (scale > 0);
            const int moved = rising ? value - first_value : first_value - value;
            if (value >= limit || moved < 0 || units_per_count() < (known ? 1 : 2) ||
                moved > units_per_count() * (std::llabs(counts) + SLACK_COUNTS)) {
                return Verdict::Miss;
            }
            if (moved > 0) return Verdict::Moved;
            return value == (rising ? highest : lowest) ? Verdict::AtEdge : Verdict::Ignored;
        }
    };

    // The one to follow first: the one still moving, then the one known, then
    // the one that has been furthest, as a program's copy may be kept from
    // where the ROM's goes.
    static bool preferred(const Candidate& a, const Candidate& b) {
        const int a_ignored = a.ups_ignored + a.downs_ignored;
        const int b_ignored = b.ups_ignored + b.downs_ignored;
        if (a_ignored != b_ignored) return a_ignored < b_ignored;
        if (a.known != b.known) return a.known;
        return a.range() > b.range();
    }

    void begin_batch(const GuestRam& ram, int64_t requested, int64_t emitted,
                     int64_t other_emitted) {
        in_batch_ = true;
        direction_ = 0;
        first_requested_ = requested;
        first_emitted_ = emitted;
        first_other_emitted_ = other_emitted;
        if (candidates_.empty() && stage_ == Stage::Recalling) {
            recall(ram);
            if (candidates_.empty()) stage_ = Stage::Scanning;
        }
        if (candidates_.empty()) ram.copy_to(before_);
        for (auto& c : candidates_) c.first_value = c.value;
    }

    void find_candidates(const GuestRam& ram, int64_t counts) {
        ram.copy_to(after_);
        const int most = MAX_UNITS_PER_COUNT * static_cast<int>(std::llabs(counts) + SLACK_COUNTS);
        for (size_t i = 0; i + 1 < after_.size(); ++i) {
            const int from = before_[i] | (before_[i + 1] << 8);
            const int to = after_[i] | (after_[i + 1] << 8);
            const int moved = counts > 0 ? to - from : from - to;
            if (moved <= 0 || moved > most || (moved & 1) || from >= limit_ || to >= limit_) continue;
            Candidate c{i, to, to, std::min(from, to), std::max(from, to),
                        static_cast<unsigned>(moved)};
            ++(counts > 0 ? c.ups : c.downs);
            candidates_.push_back(c);
        }
    }

    void recall(const GuestRam& ram) {
        for (const auto* variables : {&known_, &remembered_}) {
            for (const auto& v : *variables) {
                const auto offset = ram.offset_of(v.region, v.address);
                if (!offset || *offset + 1 >= ram.size()) continue;
                const int now = ram.word(*offset);
                Candidate c{*offset, now, now, std::min(now, v.lowest), std::max(now, v.highest),
                            static_cast<unsigned>(v.units_per_count)};
                c.known = variables == &known_;
                c.scale = v.scale;
                c.origin = v.origin;
                candidates_.push_back(c);
            }
        }
    }

    // Track the words that have passed often enough, and only those.
    void confirm(const GuestRam& ram) {
        const auto passed = [&](const Candidate& c) {
            if (stage_ == Stage::Recalling) return c.ups + c.downs > 0;
            return c.ups > 0 && c.downs > 0 && c.ups + c.downs >= BATCHES_TO_CONFIRM;
        };
        if (std::none_of(candidates_.begin(), candidates_.end(), passed)) return;
        std::erase_if(candidates_, [&](const Candidate& c) { return !passed(c); });
        stage_ = Stage::Tracking;
        remember_candidates(ram);
    }

    void next_stage() {
        switch (stage_) {
            case Stage::Recalling: stage_ = Stage::Scanning; break;
            case Stage::Tracking: stage_ = Stage::Recalling; break;
            case Stage::Scanning:
                // Most likely nothing is reading the mouse.
                stage_ = Stage::Recalling;
                in_batch_ = false;
                pause_ = FRAMES_BETWEEN_SEARCHES;
                break;
        }
    }

    void remember_candidates(const GuestRam& ram) {
        if (stage_ != Stage::Tracking) return;
        std::stable_sort(candidates_.begin(), candidates_.end(), preferred);
        for (auto c = candidates_.rbegin(); c != candidates_.rend(); ++c) {
            if (c->known) continue;
            auto [region, address] = ram.address_of(c->offset);
            remember({std::move(region), address, c->units_per_count(), c->lowest, c->highest});
        }
    }

    template<typename Judge>
    void judge(Judge&& verdict_on) {
        const bool up = direction_ > 0;
        const int misses_to_drop = stage_ == Stage::Scanning ? 1 : MISSES_TO_DROP;
        std::erase_if(candidates_, [&](Candidate& c) {
            const Verdict verdict = verdict_on(c);
            if (verdict == Verdict::Still) return false;
            if (verdict == Verdict::Moved) {
                ++(up ? c.ups : c.downs);
                c.misses = c.ups_ignored = c.downs_ignored = 0;
                return false;
            }
            if (verdict != Verdict::Miss && stage_ == Stage::Tracking) {
                ++(up ? c.ups_ignored : c.downs_ignored);
                return c.ups_ignored >= IGNORED_TO_DROP && c.downs_ignored >= IGNORED_TO_DROP;
            }
            return verdict != Verdict::AtEdge && ++c.misses >= misses_to_drop;
        });
    }

    int limit_;
    Stage stage_ = Stage::Recalling;
    std::vector<PointerVariable> known_;
    std::vector<PointerVariable> remembered_;  // the latest first
    std::vector<Candidate> candidates_;
    std::vector<uint8_t> before_;  // all of RAM, while there are no candidates
    std::vector<uint8_t> after_;

    bool in_batch_ = false;
    int direction_ = 0;
    int pause_ = 0;
    int64_t last_emitted_ = 0;
    int64_t first_requested_ = 0;
    int64_t first_emitted_ = 0;
    int64_t first_other_emitted_ = 0;
};

}  // namespace beebium

#endif  // BEEBIUM_POINTING_POINTER_VARIABLE_SEARCH_HPP
