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
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace beebium {

// Where a guest keeps one coordinate of its pointer. A value is at
// `origin + scale * value` in graphics units once that is known (`mapped`); a
// search finds words in any units, either way round, and learns the mapping
// from where the word stops at the screen's edges.
struct PointerVariable {
    std::string region;
    uint32_t address;
    int units_per_count;
    int lowest;  // of the values seen
    int highest;
    double scale = 1.0;
    double origin = 0.0;
    int width = 2;  // in bytes: a word, or a byte the library says it is
    // Whether origin and scale are known; if not, scale's sign is the word's
    // direction and nothing more.
    bool mapped = true;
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
// Until one is found, every batch tries the words known or found before, as
// the guest's software may start using one at any moment. All of RAM is read
// only when a batch of those has found nothing, and only so often while
// nothing turns up. Once found, a word is all that is read, and each batch
// goes on testing it. A word known is never given up for moving wrongly, as
// software that stops its pointer at an edge can seem to; one that stops
// moving at all is, and is tried again with the rest once nothing is found.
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
    // axis's. `settled` says no count is half done and the guest has had time
    // to serve the last edge, so a word reads a whole number of counts moved.
    // `grids` are the extremes a coordinate in the displayed mode's own units
    // may run to, besides the graphics units' own. `pressing` is the way the
    // host's pointer is pressed against an edge of the screen, the way counts
    // go, or 0: only there is a word that stays put taken to be at its edge,
    // as a word stays put elsewhere while the software is busy.
    void frame(const GuestRam& ram, int64_t requested, int64_t emitted, int64_t other_emitted,
               bool settled = true, std::span<const int> grids = {}, int pressing = 0) {
        settled_ = settled;
        pressing_ = pressing;
        grids_.assign(grids.begin(), grids.end());
        for (auto& candidate : candidates_) {
            candidate.sample(candidate.read(ram), settled, emitted);
            if (const auto it = stops_.find(candidate.offset); it != stops_.end()) {
                it->second = {candidate.stopped_low, candidate.stopped_high};
            }
        }
        if (scan_pause_ > 0) --scan_pause_;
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
        // Whether a search is under way: RAM read this batch, or words it
        // found on trial.
        bool searching = has_found_candidates();
        if (std::llabs(counts) >= BATCH_COUNTS) {
            judge([&](const Candidate& c) { return c.follows(counts, limit_); });
            if (scanning_) {
                find_candidates(ram, counts, emitted);
                searching = true;
            }
        } else if (still && std::llabs(other_emitted - first_other_emitted_) >= BATCH_COUNTS) {
            judge([](const Candidate& c) {
                return c.value == c.first_value ? Verdict::Still : Verdict::Miss;
            });
        } else {
            return;
        }
        // Where it stopped may have mapped it: remember that.
        if (stopped_ && tracking_) remember_candidates(ram);
        stopped_ = false;
        if (!tracking_) {
            confirm(ram);
            // Next time, search as well, unless a search has come to nothing:
            // most likely nothing is reading the mouse.
            if (recall_only_batches_ > 0) --recall_only_batches_;
            if (searching && !has_found_candidates()) scan_pause_ = FRAMES_BETWEEN_SEARCHES;
        } else if (candidates_.empty()) {
            tracking_ = false;
            recall_only_batches_ = MISSES_TO_DROP;
        }
        begin_batch(ram, requested, emitted, other_emitted);
    }

    // In graphics units.
    // What the search is doing, for a trace: "following" the coordinate it
    // found, "trying" ones it found or recalled, "scanning" RAM, "watching" a
    // batch of counts, or "idle" until the mouse is used.
    const char* stage() const {
        if (tracking_) return found()->mapped ? "following" : "unmapped";
        if (!in_batch_) return "idle";
        if (scanning_) return "scanning";
        return has_found_candidates() ? "trying" : "watching";
    }

    // Where the coordinate is, in graphics units, and what a count moves it.
    // Until the word's mapping is known, `mapped` is false, the position
    // means nothing, and the units are the likeliest mapping's.
    struct Found {
        double position;
        double units_per_count;
        bool mapped = true;
    };
    std::optional<Found> found() const {
        if (!tracking_) return std::nullopt;
        const Candidate& best = followed();
        const Mapping mapping = mapping_of(best);
        return Found{mapping.origin + mapping.scale * best.value,
                     std::abs(mapping.scale) * best.units_per_count(), mapping.mapped};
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
    // Steps between settled readings before they are believed over the units
    // remembered.
    static constexpr int STEPS_TO_LEARN_UNITS = 4;
    // A change of less than this is the mouse's, whatever the units.
    static constexpr int LEAST_LEAP = 128;
    static constexpr int MOST_COUNTS_A_FRAME = 12;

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
        unsigned units;  // as known or remembered; 0 for a word a search found
        // Of the changes between settled readings, how many are multiples of
        // 1, 2, 4, 8 and 16.
        std::array<int, 5> multiples{};
        int ups = 0;
        int downs = 0;
        int misses = 0;   // in a row
        int ups_ignored = 0;  // since it last moved
        int downs_ignored = 0;
        bool known = false;
        bool recalled = false;  // known, or remembered
        int width = 2;          // in bytes
        bool doubted = false;
        double scale = 1.0;  // as a PointerVariable's
        double origin = 0.0;
        bool mapped = true;  // as a PointerVariable's
        std::optional<int> settled_value{};  // at the last settled reading
        std::optional<int64_t> settled_emitted{};  // and the counts then
        // Whether two settled readings have been an odd number of counts
        // apart: until then every step may be two counts' worth.
        bool odd_apart = false;
        // Where it stayed put through a batch of counts pushing it lower, or
        // higher: an edge of the screen, as the guest's software keeps it.
        std::optional<int> stopped_low{};
        std::optional<int> stopped_high{};
        // Batches in a row it has stayed put the way counts pushed it, and
        // where: one may be the software busy, two are an edge.
        int stays = 0;
        int stayed_at = 0;

        int range() const { return highest - lowest; }
        int sign() const { return scale > 0 ? 1 : -1; }

        int read(const GuestRam& ram) const {
            return width == 1 ? ram.byte(offset) : ram.word(offset);
        }

        // The largest power of two that the steps are multiples of, all but
        // one in ten, or 0 while that may still be two counts' worth or more:
        // a hand that moves two counts a frame steps a word by twice its units
        // every time. A known word's are as the library says; a remembered
        // one's are as remembered until the steps say otherwise.
        int units_per_count() const {
            if (known) return static_cast<int>(units);
            const int votes = multiples[0];
            if (votes < STEPS_TO_LEARN_UNITS || !odd_apart) return static_cast<int>(units);
            const int outliers = std::max(1, votes / 10);
            int learned = 1;
            for (size_t k = 1; k < multiples.size(); ++k) {
                if (multiples[k] >= votes - outliers) learned = 1 << k;
            }
            return learned;
        }

        void vote(int step) {
            if (step == 0) return;
            for (size_t k = 0; k < multiples.size(); ++k) {
                if (step % (1 << k) == 0) ++multiples[k];
            }
        }

        // The guest writes a word a byte at a time, so one read between the
        // two is out by 256. No frame's counts move it so far, so a leap is
        // believed when the next frame bears it out.
        //
        // The steps are measured only between settled readings. Software that
        // counts on both edges of the pulse wave, as Quest Paint's driver does,
        // moves its word a unit an edge, two a count, and a word read with a
        // count half done is odd; learned from such a reading, the units of a
        // count would be one, and the word would then seem to move twice as
        // far as the counts allow. Even settled, such software now and then
        // misses an edge, so one odd step is outvoted.
        void sample(int now, bool settled, int64_t emitted) {
            doubted = !doubted && std::abs(now - value) >
                                      std::max(LEAST_LEAP, units_per_count() * MOST_COUNTS_A_FRAME);
            if (doubted) return;
            if (settled) {
                if (settled_value) {
                    vote(std::abs(now - *settled_value));
                    if ((emitted - *settled_emitted) & 1) odd_apart = true;
                }
                settled_value = now;
                settled_emitted = emitted;
            }
            value = now;
            lowest = std::min(lowest, now);
            highest = std::max(highest, now);
            // It was not an edge after all. Software may step past its edge
            // and back within the one interrupt, and be read between, so
            // only further than a count goes says so.
            const int over = std::max(units_per_count(), 1);
            if (stopped_high && now > *stopped_high + over) stopped_high.reset();
            if (stopped_low && now < *stopped_low - over) stopped_low.reset();
        }

        Verdict follows(int64_t counts, int limit) const {
            const bool rising = (counts > 0) == (scale > 0);
            const int moved = rising ? value - first_value : first_value - value;
            // Until the units of a count are learned, it may move as far as
            // any software's count does.
            const int most_units = units_per_count() > 0 ? units_per_count() : MAX_UNITS_PER_COUNT;
            // Back by a count's units at most is software stepping past its
            // edge and back, read between.
            const int over = std::max(units_per_count(), 1);
            if (value >= limit || moved < -over ||
                moved > most_units * (std::llabs(counts) + SLACK_COUNTS)) {
                return Verdict::Miss;
            }
            // A word that moves a unit a count must move by half of them, as
            // software loses some, MAX Desktop a third: half of another word,
            // which moves a unit now and then, would otherwise pass. So must a
            // known word, which is not given up.
            if ((known || units_per_count() == 1) && moved > 0 &&
                2 * moved < std::llabs(counts) - SLACK_COUNTS) {
                return Verdict::Miss;
            }
            if (moved > 0) return Verdict::Moved;
            const int short_of_edge = rising ? highest - value : value - lowest;
            return short_of_edge <= over ? Verdict::AtEdge : Verdict::Ignored;
        }
    };

    // The one to follow first: the one still following, then the one known,
    // then one placed on the screen, and of two the one that steps the
    // finer, as software keeps a copy rounded to a character cell to draw
    // the pointer at; then one that moves the way the counts go, as software
    // keeps a mirrored copy only beside an upright one, then the one that
    // has been furthest, as a program's copy may be kept from where the
    // ROM's goes.
    bool preferred(const Candidate& a, const Candidate& b) const {
        const int a_astray = a.ups_ignored + a.downs_ignored + a.misses;
        const int b_astray = b.ups_ignored + b.downs_ignored + b.misses;
        if (a_astray != b_astray) return a_astray < b_astray;
        if (a.known != b.known) return a.known;
        const Mapping a_mapping = mapping_of(a);
        const Mapping b_mapping = mapping_of(b);
        if (a_mapping.mapped != b_mapping.mapped) return a_mapping.mapped;
        if (a_mapping.mapped) {
            const double a_step = std::abs(a_mapping.scale) * std::max(a.units_per_count(), 1);
            const double b_step = std::abs(b_mapping.scale) * std::max(b.units_per_count(), 1);
            if (a_step != b_step) return a_step < b_step;
        }
        if (a.sign() != b.sign()) return a.sign() > 0;
        return a.range() > b.range();
    }

    // The one followed, of the words tracked.
    const Candidate& followed() const {
        return *std::min_element(
            candidates_.begin(), candidates_.end(),
            [this](const Candidate& a, const Candidate& b) { return preferred(a, b); });
    }

    void begin_batch(const GuestRam& ram, int64_t requested, int64_t emitted,
                     int64_t other_emitted) {
        in_batch_ = true;
        direction_ = 0;
        first_requested_ = requested;
        first_emitted_ = emitted;
        first_other_emitted_ = other_emitted;
        scanning_ = false;
        if (!tracking_) {
            recall(ram);
            // A word recalled has as long alone as it would have to be
            // given up, then a search goes on alongside it.
            const bool recalling = recall_only_batches_ > 0 && has_recalled_candidates();
            scanning_ = !recalling && !has_found_candidates() && scan_pause_ == 0;
            if (scanning_) {
                ram.copy_to(before_);
                before_settled_ = settled_;
            }
        }
        for (auto& c : candidates_) c.first_value = c.value;
    }

    bool has_recalled_candidates() const {
        return std::any_of(candidates_.begin(), candidates_.end(),
                           [](const Candidate& c) { return c.recalled; });
    }
    // By a search.
    bool has_found_candidates() const {
        return std::any_of(candidates_.begin(), candidates_.end(),
                           [](const Candidate& c) { return !c.recalled; });
    }

    // Words that moved with the counts, either way round: software may count
    // its coordinate down the screen. Only a batch that began and ended
    // settled says how far a count moves one.
    void find_candidates(const GuestRam& ram, int64_t counts, int64_t emitted) {
        ram.copy_to(after_);
        const int most = MAX_UNITS_PER_COUNT * static_cast<int>(std::llabs(counts) + SLACK_COUNTS);
        const bool whole = before_settled_ && settled_;
        for (size_t i = 0; i + 1 < after_.size(); ++i) {
            if (is_candidate(i)) continue;
            const int from = before_[i] | (before_[i + 1] << 8);
            const int to = after_[i] | (after_[i + 1] << 8);
            const int moved = counts > 0 ? to - from : from - to;
            if (moved == 0 || std::abs(moved) > most || from >= limit_ || to >= limit_) continue;
            Candidate c{i, to, to, std::min(from, to), std::max(from, to), 0u};
            if (whole) c.vote(std::abs(moved));
            c.scale = moved > 0 ? 1.0 : -1.0;
            c.mapped = false;
            restore_stops(c);
            if (whole) {
                c.settled_value = to;
                c.settled_emitted = emitted;
                c.odd_apart = (counts & 1) != 0;
            }
            ++(counts > 0 ? c.ups : c.downs);
            candidates_.push_back(c);
        }
    }

    bool is_candidate(size_t offset) const {
        return std::any_of(candidates_.begin(), candidates_.end(),
                           [&](const Candidate& c) { return c.offset == offset; });
    }

    // Those not being tried already.
    void recall(const GuestRam& ram) {
        for (const auto* variables : {&known_, &remembered_}) {
            for (const auto& v : *variables) {
                const auto offset = ram.offset_of(v.region, v.address);
                if (!offset || *offset + v.width > ram.size() || is_candidate(*offset)) continue;
                const int now = v.width == 1 ? ram.byte(*offset) : ram.word(*offset);
                Candidate c{*offset, now, now, std::min(now, v.lowest), std::max(now, v.highest),
                            static_cast<unsigned>(v.units_per_count)};
                c.width = v.width;
                c.known = variables == &known_;
                c.recalled = true;
                c.scale = v.scale;
                c.origin = v.origin;
                c.mapped = v.mapped;
                restore_stops(c);
                candidates_.push_back(c);
            }
        }
    }

    // Track the words that have passed often enough, and only those: one
    // known or remembered after a batch, one a search found after several.
    void confirm(const GuestRam& ram) {
        const auto passed = [&](const Candidate& c) {
            if (c.recalled) return c.ups + c.downs > 0;
            return c.ups > 0 && c.downs > 0 && c.ups + c.downs >= BATCHES_TO_CONFIRM &&
                   c.units_per_count() > 0;
        };
        if (std::none_of(candidates_.begin(), candidates_.end(), passed)) return;
        std::erase_if(candidates_, [&](const Candidate& c) { return !passed(c); });
        tracking_ = true;
        remember_candidates(ram);
    }

    void remember_candidates(const GuestRam& ram) {
        if (!tracking_) return;
        std::stable_sort(
            candidates_.begin(), candidates_.end(),
            [this](const Candidate& a, const Candidate& b) { return preferred(a, b); });
        for (auto c = candidates_.rbegin(); c != candidates_.rend(); ++c) {
            if (c->known) continue;
            auto [region, address] = ram.address_of(c->offset);
            const Mapping mapping = mapping_of(*c);
            PointerVariable variable{std::move(region), address, c->units_per_count(), c->lowest,
                                     c->highest};
            variable.mapped = mapping.mapped;
            variable.scale = mapping.mapped ? mapping.scale : c->sign();
            variable.origin = mapping.mapped ? mapping.origin : 0.0;
            remember(std::move(variable));
        }
    }

    struct Mapping {
        double scale;
        double origin;
        bool mapped;
    };

    // Where a word found by a search is on the screen. Its values run from 0
    // at one edge to an extreme at the other: the displayed mode's pixels
    // across (or twice them), 255 down, or the graphics units' own 1279 by
    // 1023. Where it stayed put while counts pushed it on names the extreme,
    // within a count, for software stops a count short as it likes; it is
    // ruled out once the word has been beyond it, and one left is the
    // mapping. Two edges seen fix it whatever it is. Until then it is the
    // likeliest, the displayed mode's own, and not believed.
    Mapping mapping_of(const Candidate& c) const {
        if (c.mapped) return {c.scale, c.origin, true};
        const double last = limit_ - 1;
        const auto fit = [&](int low, int high, bool mapped) {
            const double scale = c.sign() * last / std::max(high - low, 1);
            const double at_low = c.sign() > 0 ? 0.0 : last;
            return Mapping{scale, at_low - scale * low, mapped};
        };
        const auto extremes = extremes_of(c);
        const int slack = std::max(c.units_per_count(), 1);
        if (c.stopped_high && *c.stopped_high > 0 && c.stopped_low.value_or(0) <= slack) {
            for (const int extreme : extremes) {
                if (extreme - *c.stopped_high <= slack) return fit(0, extreme, true);
            }
        }
        if (c.stopped_low && c.stopped_high && *c.stopped_high > *c.stopped_low) {
            return fit(*c.stopped_low, *c.stopped_high, true);
        }
        if (extremes.empty()) return fit(0, std::max(std::min(c.highest, limit_ - 1), 1), false);
        return fit(0, extremes.front(), extremes.size() == 1);
    }

    // The extremes the word's range may have, likeliest first, that it has
    // not been beyond. A value past the coordinate's range is the software's
    // own doing, and rules nothing out.
    std::vector<int> extremes_of(const Candidate& c) const {
        const int highest =
            std::min(c.highest - std::max(c.units_per_count(), 1), limit_ - 1);
        std::vector<int> extremes;
        const auto add = [&](int extreme) {
            if (extreme > 0 && extreme >= highest &&
                std::find(extremes.begin(), extremes.end(), extreme) == extremes.end()) {
                extremes.push_back(extreme);
            }
        };
        for (const int extreme : grids_) add(extreme);
        add(limit_ - 1);
        return extremes;
    }

    template<typename Judge>
    void judge(Judge&& verdict_on) {
        const bool up = direction_ > 0;
        std::erase_if(candidates_, [&](Candidate& c) {
            const Verdict verdict = verdict_on(c);
            if (verdict == Verdict::Still) return false;
            const int over = std::max(c.units_per_count(), 1);
            if (verdict == Verdict::AtEdge && pressing_ == (up ? 1 : -1)) {
                const bool again = c.stays > 0 && std::abs(c.value - c.stayed_at) <= over;
                c.stays = again ? c.stays + 1 : 1;
                if (!again) c.stayed_at = c.value;
            } else if (verdict != Verdict::Still) {
                c.stays = 0;
            }
            if (c.stays >= BATCHES_AT_EDGE) {
                (up == (c.scale > 0) ? c.stopped_high : c.stopped_low) = c.stayed_at;
                if (stops_.size() >= MOST_STOPS_KEPT && !stops_.contains(c.offset)) stops_.clear();
                stops_[c.offset] = {c.stopped_low, c.stopped_high};
                stopped_ = true;
            }
            if (verdict == Verdict::Moved) {
                ++(up ? c.ups : c.downs);
                c.misses = c.ups_ignored = c.downs_ignored = 0;
                return false;
            }
            if (verdict != Verdict::Miss && tracking_) {
                ++(up ? c.ups_ignored : c.downs_ignored);
                return c.ups_ignored >= IGNORED_TO_DROP && c.downs_ignored >= IGNORED_TO_DROP;
            }
            if (verdict == Verdict::AtEdge) return false;
            ++c.misses;
            // A word known is not given up for this; one a search has only
            // just found is, at once.
            if (c.known) return false;
            return c.misses >= (tracking_ || c.recalled ? MISSES_TO_DROP : 1);
        });
    }

    int limit_;
    bool tracking_ = false;
    int recall_only_batches_ = MISSES_TO_DROP;  // before RAM is searched as well
    bool scanning_ = false;       // this batch searches RAM, from before_
    bool settled_ = true;         // this frame's reading is of whole counts
    bool stopped_ = false;        // a word stayed put at an edge this batch
    // Where words stayed put at the edges, by offset, kept when a word is
    // dropped: one found again is placed by them at once.
    struct Stops {
        std::optional<int> low;
        std::optional<int> high;
    };
    std::map<size_t, Stops> stops_;
    static constexpr size_t MOST_STOPS_KEPT = 64;
    static constexpr int BATCHES_AT_EDGE = 2;

    void restore_stops(Candidate& c) const {
        if (const auto it = stops_.find(c.offset); it != stops_.end()) {
            c.stopped_low = it->second.low;
            c.stopped_high = it->second.high;
        }
    }
    int pressing_ = 0;            // the host's pointer against an edge, as a count goes
    bool before_settled_ = true;  // and before_'s was
    std::vector<int> grids_;      // the extremes of the displayed mode's own units
    std::vector<PointerVariable> known_;
    std::vector<PointerVariable> remembered_;  // the latest first
    std::vector<Candidate> candidates_;
    std::vector<uint8_t> before_;  // all of RAM, at the start of a batch that searches
    std::vector<uint8_t> after_;

    bool in_batch_ = false;
    int direction_ = 0;
    int scan_pause_ = 0;  // frames before RAM is searched again
    int64_t last_emitted_ = 0;
    int64_t first_requested_ = 0;
    int64_t first_emitted_ = 0;
    int64_t first_other_emitted_ = 0;
};

}  // namespace beebium

#endif  // BEEBIUM_POINTING_POINTER_VARIABLE_SEARCH_HPP
