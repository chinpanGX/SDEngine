using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Shell;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// <see cref="RuntimeEventRouter"/> の <c>Stats</c> の受け手。ステータスバー（FR-EDT-05）の CPU / GPU の時間と
/// Debug Layer の表示を更新する（FR-EDT-03）。
/// </summary>
public sealed class StatsHandler
{
    private readonly StatusBarViewModel _statusBar;

    public StatsHandler(StatusBarViewModel statusBar)
    {
        _statusBar = statusBar;
    }

    /// <summary><c>Stats</c> の受け手として、<paramref name="router"/> に登録する。</summary>
    public void Attach(RuntimeEventRouter router)
    {
        router.Register<Stats>(Handle);
    }

    /// <summary>GPU の時間は、ランタイムが測っていないとき負の値で届く（ステータスバーは "-" を出す）。</summary>
    public void Handle(Stats stats)
    {
        _statusBar.SetStats(stats.CpuMs, stats.GpuMs, stats.DebugLayerEnabled, stats.DebugLayerErrorCount);
    }
}
