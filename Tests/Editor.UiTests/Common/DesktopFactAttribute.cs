using System.Runtime.InteropServices;
using Xunit;

namespace SDEngine.Editor.UiTests;

/// <summary>
/// 対話のデスクトップが要るテスト。デスクトップが無いとき（サービスやリモートの無人実行）は、理由付きの SKIP にする。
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

/// <summary>
/// 対話のデスクトップと、GPU で描ける本物の Runtime.exe が要るテスト。どちらかが無いときは、理由付きの SKIP にする。
/// GPU の有無は、Runtime.exe を <c>--frames 1 --debug-layer</c> で起動して、終了コード 0（描けて、Debug Layer のエラーが 0）かで見る。
/// </summary>
[AttributeUsage(AttributeTargets.Method)]
public sealed class GpuDesktopFactAttribute : FactAttribute
{
    public GpuDesktopFactAttribute()
    {
        var reason = DesktopCheck.UnavailableReason ?? GpuCheck.UnavailableReason;
        if (reason is not null)
        {
            Skip = reason;
        }
    }
}

/// <summary><see cref="GpuDesktopFactAttribute"/> の Theory 版（データごとに Runtime.exe を起動するテスト）。</summary>
[AttributeUsage(AttributeTargets.Method)]
public sealed class GpuDesktopTheoryAttribute : TheoryAttribute
{
    public GpuDesktopTheoryAttribute()
    {
        var reason = DesktopCheck.UnavailableReason ?? GpuCheck.UnavailableReason;
        if (reason is not null)
        {
            Skip = reason;
        }
    }
}
internal static class GpuCheck
{
    private static readonly TimeSpan Timeout = TimeSpan.FromSeconds(60);

    /// <summary>GPU で描けないときは理由、描けるときは null。</summary>
    public static string? UnavailableReason { get; } = Check();

    private static string? Check()
    {
        try
        {
            var startInfo = new System.Diagnostics.ProcessStartInfo(RuntimeExe.Path)
            {
                UseShellExecute = false,
                CreateNoWindow = true,
                WorkingDirectory = System.IO.Path.GetDirectoryName(RuntimeExe.Path)!,
            };
            startInfo.ArgumentList.Add("--frames");
            startInfo.ArgumentList.Add("1");
            startInfo.ArgumentList.Add("--debug-layer");
            foreach (var argument in RuntimeExe.DataArguments)
            {
                startInfo.ArgumentList.Add(argument);
            }
            using var process = System.Diagnostics.Process.Start(startInfo);
            if (process is null)
            {
                return "Runtime.exe を起動できない";
            }
            if (!process.WaitForExit(Timeout))
            {
                process.Kill(entireProcessTree: true);
                return "GPU のランタイムが時間内に終わらない";
            }
            return process.ExitCode == 0 ? null : $"GPU でランタイムを描けない（終了コード {process.ExitCode}）";
        }
        catch (Exception exception) when (exception is IOException or System.ComponentModel.Win32Exception or InvalidOperationException)
        {
            return $"GPU のランタイムを確かめられない: {exception.Message}";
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
