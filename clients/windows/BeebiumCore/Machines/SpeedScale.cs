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

namespace Beebium.Client.Machines;

/// <summary>
/// The speed control's scale, in doublings: symmetrical, with real time in
/// the middle, and seven or nine marks a whole number of doublings apart.
/// </summary>
public readonly record struct SpeedScale(int MarksEachSide, int DoublingsPerMark)
{
    /// <summary>The fastest speed on the scale, as doublings. The slowest is its reciprocal.</summary>
    public int Reach => MarksEachSide * DoublingsPerMark;

    public IReadOnlyList<int> Marks
    {
        get
        {
            var (each, step) = (MarksEachSide, DoublingsPerMark);
            return Enumerable.Range(-each, (2 * each) + 1).Select(i => i * step).ToList();
        }
    }

    /// <summary>The narrower of the two scales that takes in this speed.</summary>
    public static SpeedScale For(double attainable)
    {
        var doublings = Math.Log2(Math.Max(attainable, 1));
        var (seven, nine) = (new SpeedScale(3, StepFor(3)), new SpeedScale(4, StepFor(4)));
        return nine.Reach <= seven.Reach ? nine : seven;

        int StepFor(int marks) => Math.Max(1, (int)Math.Ceiling(doublings / marks));
    }
}

/// <summary>
/// The fastest the computer has lately been able to run the machine. The
/// server's estimate leaps when a machine is briefly idle, as in a reset, so
/// the highest tenth is left out; what is old is forgotten.
/// </summary>
public sealed class AttainableSpeed
{
    private const int Samples = 60;     // half a minute of them
    private const double Fastest = 512; // more than any computer's
    private readonly Queue<double> _recent = new();

    public double Value
    {
        get
        {
            var sorted = _recent.Order().ToList();
            return sorted.Count == 0 ? 1 : sorted[sorted.Count - 1 - (sorted.Count / 10)];
        }
    }

    public void Add(double multiplier)
    {
        if (!double.IsFinite(multiplier))
        {
            return;
        }
        _recent.Enqueue(Math.Clamp(multiplier, 1, Fastest));
        if (_recent.Count > Samples)
        {
            _recent.Dequeue();
        }
    }
}
