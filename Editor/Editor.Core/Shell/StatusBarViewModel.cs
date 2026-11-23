using System.Globalization;
using CommunityToolkit.Mvvm.ComponentModel;

namespace SDEngine.Editor.Core.Shell;

/// <summary>
/// ステータスバー。左に最新のログ、中央に接続状態、右に CPU / GPU 時間と Debug Layer の状態（S-01）。
/// 値は、それぞれの要件の側から、下の関数でつなぐ（FR-EDT-12 のログ、FR-EDT-13 の接続状態、FR-EDT-03 の <c>Stats</c>）。
/// </summary>
public sealed partial class StatusBarViewModel : ObservableObject
{
    [ObservableProperty]
    private string _latestLogLevel = "";

    [ObservableProperty]
    private string _latestLog = "";

    [ObservableProperty]
    private string _connectionText = "Runtime: Stopped";

    [ObservableProperty]
    private string _cpuText = "CPU - ms";

    [ObservableProperty]
    private string _gpuText = "GPU - ms";

    [ObservableProperty]
    private string _debugLayerText = "Debug Layer OFF";

    public void SetLatestLog(string level, string message)
    {
        LatestLogLevel = level;
        LatestLog = message;
    }

    public void SetConnectionText(string text)
    {
        ConnectionText = text;
    }

    public void SetStats(double cpuMs, double gpuMs, bool debugLayerEnabled, int debugLayerErrorCount)
    {
        CpuText = string.Create(CultureInfo.InvariantCulture, $"CPU {cpuMs:F2} ms");
        // 負の値は、まだ測っていない（Stats の gpuMs。FR-EDT-03）。
        GpuText = gpuMs < 0 ? "GPU - ms" : string.Create(CultureInfo.InvariantCulture, $"GPU {gpuMs:F2} ms");
        if (!debugLayerEnabled)
        {
            DebugLayerText = "Debug Layer OFF";
        }
        else if (debugLayerErrorCount >= 1)
        {
            DebugLayerText = string.Create(CultureInfo.InvariantCulture, $"Debug Layer ON ({debugLayerErrorCount} errors)");
        }
        else
        {
            DebugLayerText = "Debug Layer ON";
        }
    }
}
