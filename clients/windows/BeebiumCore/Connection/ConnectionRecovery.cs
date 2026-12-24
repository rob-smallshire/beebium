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

namespace Beebium.Client.Connection;

/// <summary>
/// Drives the reconnect policy for one session: the timer, the reconnect,
/// and the window's one verdict (client specification 4.3, 4.4). On the UI
/// thread, like the session.
/// </summary>
public sealed class ConnectionRecovery
{
    private readonly MachineSession _session;
    private readonly ReconnectPolicy _policy = new();
    private readonly TimeProvider _time;
    private CancellationTokenSource? _wait;
    private (ConnectionVerdict, int) _published;

    public ConnectionRecovery(MachineSession session, TimeProvider time)
    {
        _session = session;
        _time = time;
        session.LivenessChanged += OnLivenessChanged;
        session.Connected += () =>
        {
            _policy.OnConnected();
            Publish();
        };
        session.ConnectionFailed += _ => Apply(_policy.OnAttemptFailed());
    }

    public event Action? VerdictChanged;

    public ConnectionVerdict Verdict => OverlayContent.Verdict(_session.Liveness, _policy.Phase);
    public int Attempt => _policy.Attempt;

    /// <summary>Whether a failed connection is recovery's to count, not the window's to report.</summary>
    public bool IsRecovering => _policy.Phase != RecoveryPhase.Idle;

    public void Retry() => Apply(_policy.OnRetry());

    /// <summary>The computer is going to sleep: nothing is tried until it wakes.</summary>
    public void OnWillSleep()
    {
        _wait?.Cancel();
        _policy.OnWillSleep();
    }

    /// <summary>The computer woke, which most connections do not survive.</summary>
    public void OnWake()
    {
        if (_policy.OnWake(_session.IsConnected && _session.Liveness is Liveness.Active or Liveness.Unreachable) is { } delay)
        {
            Apply(delay);
        }
    }

    public void OnWindowClosing()
    {
        _wait?.Cancel();
        _policy.OnWindowClosing();
    }

    private void OnLivenessChanged()
    {
        switch (_session.Liveness)
        {
            case Liveness.Died:
                Apply(_policy.OnConnectionLost());
                break;
            case Liveness.Stopped:
                _wait?.Cancel();
                _policy.OnGracefulStop();
                Publish();
                break;
            default:
                Publish();
                break;
        }
    }

    private void Apply(TimeSpan? delay)
    {
        _wait?.Cancel();
        Publish();
        if (delay is { } wait)
        {
            _ = wait == TimeSpan.Zero ? _session.Reconnect() : AttemptAfter(wait, (_wait = new CancellationTokenSource()).Token);
        }
    }

    private async Task AttemptAfter(TimeSpan delay, CancellationToken cancel)
    {
        await Task.Delay(delay, _time, cancel).ConfigureAwait(ConfigureAwaitOptions.ContinueOnCapturedContext | ConfigureAwaitOptions.SuppressThrowing);
        if (!cancel.IsCancellationRequested)
        {
            _ = _policy.OnTimer() is null ? Task.CompletedTask : _session.Reconnect();
            Publish();
        }
    }

    private void Publish()
    {
        var now = (Verdict, Attempt);
        if (now != _published)
        {
            _published = now;
            VerdictChanged?.Invoke();
        }
    }
}
