using System.Runtime.InteropServices;
using Xunit;

namespace SDEngine.Editor.UiTests;

/// <summary>
/// 対話のデスクトップが要るテスト。デスクトップが無いとき（サービスやリモートの無人実行）は、理由付きの SKIP にする
/// （40_検証 3.2「UI 自動化と統合テスト」）。
/// </summary>
[AttributeUsage(AttributeTargets.Method)]
public sealed class DesktopFactAttribute : FactAttribute
{
    public DesktopFactAttribute()
    {
        var reason = DesktopCheck.UnavailableReason;
        if (reason is not null)
        {
            Skip = reason;
        }
    }
}

internal static class DesktopCheck
{
    private const int SmCxScreen = 0;
    private const int SmCyScreen = 1;

    /// <summary>デスクトップが使えないときは理由、使えるときは null。</summary>
    public static string? UnavailableReason { get; } = Check();

    private static string? Check()
    {
        if (!OperatingSystem.IsWindows())
        {
            return "Windows ではない";
        }
        if (!Environment.UserInteractive)
        {
            return "対話のデスクトップが無い（サービスなどの無人実行）";
        }
        if (GetSystemMetrics(SmCxScreen) <= 0 || GetSystemMetrics(SmCyScreen) <= 0)
        {
            return "画面が無い";
        }
        return null;
    }

    [DllImport("user32.dll")]
    private static extern int GetSystemMetrics(int index);
}
