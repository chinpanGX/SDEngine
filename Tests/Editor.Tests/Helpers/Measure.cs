using System.Diagnostics;

namespace SDEngine.Editor.Tests;

/// <summary>時間を測るテストの補助（D-PH-15）。</summary>
internal static class Measure
{
    private const int Repeats = 5;

    /// <summary>
    /// 1 回目（JIT の温め）を捨て、続く 5 回の最大値をミリ秒で返す。
    /// 繰り返して同じ結果になる操作だけを渡す（毎回、同じ状態から始めること）。
    /// </summary>
    public static double Milliseconds(Action action)
    {
        ArgumentNullException.ThrowIfNull(action);
        action();
        var worst = 0.0;
        for (var i = 0; i < Repeats; i++)
        {
            var started = Stopwatch.GetTimestamp();
            action();
            worst = Math.Max(worst, Stopwatch.GetElapsedTime(started).TotalMilliseconds);
        }
        return worst;
    }
}