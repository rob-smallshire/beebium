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

#ifndef BEEBIUM_POINTING_POINTER_TRACE_HPP
#define BEEBIUM_POINTING_POINTER_TRACE_HPP

// A trace of what the host's pointer did and what the follower did about it,
// a line a record, for replaying a person's hand against a law (#211).
//
//   E t=<us> cycle=<c> id=<pointer> seq=<n> <input> buttons=<id>:<0|1>,...
//   F t=<us> cycle=<c> id=<pointer> target=<x>,<y> observed=<0|1> pos=<x>,<y>
//     carry=<x>,<y> error=<x>,<y> state=<s> asked=<x>,<y> owed=<x>,<y>
//     converged=<0|1> constrained=<0|1> stage=<x>,<y>
//
// <input> is `at=<x>,<y> pixels=<x>,<y>` for a position, in graphics units
// and frame pixels; `by=<dx>,<dy> points=<dx>,<dy>/<w>x<h>` for a motion;
// `left` when the host's pointer leaves the display; `none` for buttons
// alone. A missing point is `-`. t counts microseconds of the host's steady
// clock from the start of the trace; an event's cycle is that of the frame
// before it. Lines are in the order things happened. Comment lines after the
// first describe the machine the trace was made on.

#include "PointerFollower.hpp"
#include "PointerSpace.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <istream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace beebium {

struct PointerTraceEvent {
    enum class Input { None, Position, Motion, Left };
    int64_t host_us = 0;
    uint64_t cycle = 0;
    std::string pointer_id;
    uint64_t sequence = 0;
    Input input = Input::None;
    GraphicsPoint graphics{0, 0};  // where, for a position; by how much, for a motion
    std::vector<std::pair<std::string, bool>> buttons;
};

struct PointerTraceFrame {
    int64_t host_us = 0;
    uint64_t cycle = 0;
    std::string pointer_id;
    std::optional<GraphicsPoint> target;
    bool observed = false;
    std::optional<GraphicsPoint> position;
    GraphicsPoint error{0, 0};
    std::string state;
    PointerCounts asked{0, 0};
    PointerCounts owed{0, 0};
    bool converged = false;
    bool constrained = false;
};

struct PointerTraceRecord {
    bool is_frame = false;
    PointerTraceEvent event;  // unless a frame
    PointerTraceFrame frame;  // if one
};

// Appends records to a file. Not thread safe.
class PointerTraceWriter {
public:
    // `about` is written as comment lines after the first.
    explicit PointerTraceWriter(const std::string& filepath,
                                const std::vector<std::string>& about = {})
        : file_(std::fopen(filepath.c_str(), "a")), start_(std::chrono::steady_clock::now()) {
        if (!file_) return;
        std::fprintf(file_, "# beebium pointer trace 1\n");
        for (const auto& line : about) std::fprintf(file_, "# %s\n", line.c_str());
        std::fflush(file_);
    }
    ~PointerTraceWriter() {
        if (file_) std::fclose(file_);
    }
    PointerTraceWriter(const PointerTraceWriter&) = delete;
    PointerTraceWriter& operator=(const PointerTraceWriter&) = delete;

    bool is_open() const { return file_ != nullptr; }

    // `input` as the format above has it.
    void event(uint64_t cycle, const std::string& pointer_id, uint64_t sequence,
               const std::string& input,
               const std::vector<std::pair<std::string, bool>>& buttons) {
        if (!file_) return;
        std::string pressed;
        for (const auto& [id, down] : buttons) {
            pressed += (pressed.empty() ? "" : ",") + id + ":" + (down ? "1" : "0");
        }
        std::fprintf(file_, "E t=%lld cycle=%llu id=%s seq=%llu %s buttons=%s\n",
                     static_cast<long long>(now_us()), static_cast<unsigned long long>(cycle),
                     pointer_id.c_str(), static_cast<unsigned long long>(sequence),
                     input.c_str(), pressed.c_str());
    }

    void frame(uint64_t cycle, const std::string& pointer_id, const PointerFollowerFrame& f) {
        if (!file_) return;
        std::fprintf(file_,
                     "F t=%lld cycle=%llu id=%s target=%s observed=%d pos=%s carry=%.3f,%.3f "
                     "error=%.2f,%.2f state=%s asked=%d,%d owed=%d,%d converged=%d "
                     "constrained=%d stage=%s,%s\n",
                     static_cast<long long>(now_us()), static_cast<unsigned long long>(cycle),
                     pointer_id.c_str(), point(f.target).c_str(), f.observed ? 1 : 0,
                     point(f.position).c_str(), f.carried.x, f.carried.y, f.error.x, f.error.y,
                     f.state, f.asked.x, f.asked.y, f.owed.x, f.owed.y, f.converged ? 1 : 0,
                     f.constrained ? 1 : 0, f.x_stage, f.y_stage);
        std::fflush(file_);
    }

    static std::string point(const std::optional<GraphicsPoint>& p) {
        if (!p) return "-";
        char text[64];
        std::snprintf(text, sizeof text, "%.2f,%.2f", p->x, p->y);
        return text;
    }

private:
    int64_t now_us() const {
        return std::chrono::duration_cast<std::chrono::microseconds>(
                   std::chrono::steady_clock::now() - start_)
            .count();
    }

    std::FILE* file_;
    std::chrono::steady_clock::time_point start_;
};

namespace pointer_trace_detail {

inline std::optional<GraphicsPoint> parse_point(const std::string& text) {
    double x = 0, y = 0;
    if (text == "-" || std::sscanf(text.c_str(), "%lf,%lf", &x, &y) != 2) return std::nullopt;
    return GraphicsPoint{x, y};
}

inline PointerCounts parse_counts(const std::string& text) {
    int x = 0, y = 0;
    std::sscanf(text.c_str(), "%d,%d", &x, &y);
    return {x, y};
}

}  // namespace pointer_trace_detail

// Every record in a trace, in order; lines it does not know are skipped.
inline std::vector<PointerTraceRecord> read_pointer_trace(std::istream& in) {
    using namespace pointer_trace_detail;
    std::vector<PointerTraceRecord> records;
    std::string line;
    while (std::getline(in, line)) {
        if (line.size() < 2 || (line[0] != 'E' && line[0] != 'F') || line[1] != ' ') continue;
        PointerTraceRecord record;
        record.is_frame = line[0] == 'F';
        std::istringstream words(line.substr(2));
        std::string word;
        while (words >> word) {
            const auto equals = word.find('=');
            const std::string key = word.substr(0, equals);
            const std::string value = equals == std::string::npos ? "" : word.substr(equals + 1);
            auto& e = record.event;
            auto& f = record.frame;
            if (key == "t") {
                e.host_us = f.host_us = std::stoll(value);
            } else if (key == "cycle") {
                e.cycle = f.cycle = std::stoull(value);
            } else if (key == "id") {
                e.pointer_id = f.pointer_id = value;
            } else if (record.is_frame) {
                if (key == "target") f.target = parse_point(value);
                if (key == "observed") f.observed = value == "1";
                if (key == "pos") f.position = parse_point(value);
                if (key == "error") f.error = parse_point(value).value_or(GraphicsPoint{0, 0});
                if (key == "state") f.state = value;
                if (key == "asked") f.asked = parse_counts(value);
                if (key == "owed") f.owed = parse_counts(value);
                if (key == "converged") f.converged = value == "1";
                if (key == "constrained") f.constrained = value == "1";
            } else if (key == "seq") {
                e.sequence = std::stoull(value);
            } else if (key == "at" || key == "by") {
                e.input = key == "at" ? PointerTraceEvent::Input::Position
                                      : PointerTraceEvent::Input::Motion;
                e.graphics = parse_point(value).value_or(GraphicsPoint{0, 0});
            } else if (key == "left") {
                e.input = PointerTraceEvent::Input::Left;
            } else if (key == "buttons") {
                std::istringstream list(value);
                std::string item;
                while (std::getline(list, item, ',')) {
                    const auto colon = item.find(':');
                    if (colon != std::string::npos) {
                        e.buttons.emplace_back(item.substr(0, colon),
                                               item.substr(colon + 1) == "1");
                    }
                }
            }
        }
        records.push_back(std::move(record));
    }
    return records;
}

}  // namespace beebium

#endif  // BEEBIUM_POINTING_POINTER_TRACE_HPP
