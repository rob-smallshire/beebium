// Copyright © 2026 Robert Smallshire <robert@smallshire.org.uk>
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

#ifndef BEEBIUM_FILTER_SNAP_HPP
#define BEEBIUM_FILTER_SNAP_HPP

namespace beebium {

// A recursive filter fed exact zeros, as a sound source falls silent, decays
// towards zero but does not reach it: its state sinks into the subnormal range
// (below about 2.2e-308) and, by rounding, settles in a limit cycle there for
// as long as the silence lasts. x86 processors take a microcode assist on
// every subnormal operand, ten to a hundred times an ordinary operation, so a
// silent machine's filters cost several times a sounding one's (#342).
//
// Each filter state is therefore snapped to exact zero once it is smaller in
// magnitude than FILTER_SNAP_THRESHOLD, 2^-40 (about 9.1e-13). The filters
// here work at a full scale of 1.0 (the cassette front end) up to some tens
// of thousands (the sound outputs, in 16-bit sample units), so the threshold
// is at least seven orders of magnitude below one least significant bit of a
// 16-bit output and cannot change a rounded sample; and it is some 295 orders
// above the subnormal range, so a decaying state reaches it, and exact zero,
// within a few hundred samples. A threshold of zero turns the snap off.
inline constexpr double FILTER_SNAP_THRESHOLD = 0x1p-40;

// `value`, or exact zero when its magnitude is below `threshold`.
constexpr double snap_to_zero(double value, double threshold = FILTER_SNAP_THRESHOLD) {
    return (value < threshold && value > -threshold) ? 0.0 : value;
}

}  // namespace beebium

#endif  // BEEBIUM_FILTER_SNAP_HPP
