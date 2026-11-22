namespace SDEngine.Editor.Tests.Fakes;

/// <summary>
/// 進めた分だけ時刻が進み、期限が来たタイマーを、進めた呼び出しの中で鳴らす時計。<see cref="TimeProvider"/> を継承するだけで、
/// NuGet は足さない。
/// </summary>
public sealed class TestTimeProvider : TimeProvider
{
    private readonly List<TestTimer> _timers = [];
    private DateTimeOffset _now = new(2026, 11, 23, 0, 0, 0, TimeSpan.Zero);

    public override DateTimeOffset GetUtcNow() => _now;

    public override long GetTimestamp() => _now.UtcTicks;

    public override long TimestampFrequency => TimeSpan.TicksPerSecond;

    public int ActiveTimerCount => _timers.Count(timer => timer.IsActive);

    public override ITimer CreateTimer(TimerCallback callback, object? state, TimeSpan dueTime, TimeSpan period)
    {
        var timer = new TestTimer(this, callback, state);
        _timers.Add(timer);
        timer.Change(dueTime, period);
        return timer;
    }

    /// <summary>時刻を進め、期限が来たタイマーを、期限の順に鳴らす。</summary>
    public void Advance(TimeSpan span)
    {
        var target = _now + span;
        while (true)
        {
            var next = _timers.Where(timer => timer.IsActive && timer.Due <= target).OrderBy(timer => timer.Due).FirstOrDefault();
            if (next is null)
            {
                break;
            }
            _now = next.Due;
            next.Fire();
        }
        _now = target;
    }

    private sealed class TestTimer(TestTimeProvider owner, TimerCallback callback, object? state) : ITimer
    {
        private TimeSpan _period = Timeout.InfiniteTimeSpan;

        public bool IsActive { get; private set; }

        public DateTimeOffset Due { get; private set; }

        public bool Change(TimeSpan dueTime, TimeSpan period)
        {
            _period = period;
            IsActive = dueTime != Timeout.InfiniteTimeSpan;
            Due = owner._now + (IsActive ? dueTime : TimeSpan.Zero);
            return true;
        }

        public void Fire()
        {
            if (_period == Timeout.InfiniteTimeSpan || _period == TimeSpan.Zero)
            {
                IsActive = false;
            }
            else
            {
                Due += _period;
            }
            callback(state);
        }

        public void Dispose()
        {
            IsActive = false;
            owner._timers.Remove(this);
        }

        public ValueTask DisposeAsync()
        {
            Dispose();
            return ValueTask.CompletedTask;
        }
    }
}
