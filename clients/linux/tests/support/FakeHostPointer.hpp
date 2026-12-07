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

// A host cursor that only records what it was asked.

#ifndef BEEBIUM_LINUX_TESTS_FAKE_HOST_POINTER_HPP
#define BEEBIUM_LINUX_TESTS_FAKE_HOST_POINTER_HPP

#include "app/HostPointer.hpp"

#include <memory>
#include <vector>

namespace beebium::linux_client::testing {

// What every fake made from it was asked, outliving them.
struct HostPointerLog {
    std::vector<bool> hidden;
    std::vector<bool> text;  // the I-beam of Select Screen Text, on or off

    bool shown() const { return hidden.empty() || !hidden.back(); }

    std::unique_ptr<HostPointer> host_pointer() {
        struct Fake final : HostPointer {
            explicit Fake(HostPointerLog& log) : log(log) {}
            void set_hidden(bool hide) override { log.hidden.push_back(hide); }
            void set_text_cursor(bool on) override { log.text.push_back(on); }
            HostPointerLog& log;
        };
        return std::make_unique<Fake>(*this);
    }
};

}  // namespace beebium::linux_client::testing

#endif  // BEEBIUM_LINUX_TESTS_FAKE_HOST_POINTER_HPP
