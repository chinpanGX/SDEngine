using System.Text.Json;
using System.Text.Json.Serialization;

namespace SDEngine.Editor.Core.Connection;

/// <summary>ランタイムを <c>--pix</c> 付きで起動するか。</summary>
public enum PixLaunchMode
{
    /// <summary>PIX のインストール先に <c>WinPixGpuCapturer.dll</c> が見つかるときだけ付ける。</summary>
    Auto,

    /// <summary>いつも付ける。</summary>
    On,

    /// <summary>付けない。</summary>
    Off,
}

/// <summary>
/// ランタイムの起動の設定（FR-DBG-08。D-PH-31 の決めたこと 4）。設定のフォルダ（<see cref="Settings.EditorSettingsPaths"/>）の
/// <c>RuntimeLaunch.json</c> に持つ。設定の画面は作らない（D-SCOPE-11）ので、ファイルを直接書く。
/// </summary>
public sealed record RuntimeLaunchSettings
{
    public const string PixArgument = "--pix";

    private static readonly JsonSerializerOptions s_json = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        Converters = { new JsonStringEnumConverter(JsonNamingPolicy.CamelCase) },
    };

    /// <summary>既定は <see cref="PixLaunchMode.Auto"/>。</summary>
    public PixLaunchMode UsePix { get; init; } = PixLaunchMode.Auto;

    /// <summary>ファイルから読む。無いとき、読めないとき、値が正しくないときは、既定の設定にする（起動は止めない）。</summary>
    public static RuntimeLaunchSettings Load(string path)
    {
        try
        {
            if (!File.Exists(path))
            {
                return new RuntimeLaunchSettings();
            }
            return JsonSerializer.Deserialize<RuntimeLaunchSettings>(File.ReadAllText(path), s_json) ?? new RuntimeLaunchSettings();
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or JsonException)
        {
            return new RuntimeLaunchSettings();
        }
    }

    /// <summary><see cref="PixArgument"/> を付けて起動するか。<paramref name="isPixInstalled"/> は <see cref="PixLaunchMode.Auto"/> のときだけ呼ぶ。</summary>
    public bool ShouldPassPix(Func<bool> isPixInstalled)
    {
        return UsePix switch
        {
            PixLaunchMode.On => true,
            PixLaunchMode.Off => false,
            _ => isPixInstalled(),
        };
    }

    /// <summary>
    /// ランタイムの起動の引数を決める。<see cref="ShouldPassPix"/> が真で、まだ無ければ <see cref="PixArgument"/> を足す。
    /// GPU を使わない <c>--null-render</c> のときは、足さない。
    /// </summary>
    public IReadOnlyList<string> ResolveRuntimeArguments(IReadOnlyList<string> arguments, Func<bool> isPixInstalled)
    {
        if (arguments.Contains("--null-render") || arguments.Contains(PixArgument) || !ShouldPassPix(isPixInstalled))
        {
            return arguments;
        }
        return [.. arguments, PixArgument];
    }
}

/// <summary>PIX のインストール先の探し方。ランタイムの <c>PixCapture::FindCapturerPath</c> と同じ場所を見る。</summary>
public static class PixInstallation
{
    private const string CapturerFileName = "WinPixGpuCapturer.dll";

    /// <summary>探す場所を替える環境変数。ランタイムも同じ変数を読む（PIX が無い環境の確かめ用）。</summary>
    public const string RootEnvironmentVariable = "SDENGINE_PIX_ROOT";

    /// <summary>PIX のインストール先に、キャプチャ用の DLL を持つ版のフォルダがあるか。<paramref name="pixRoot"/> が null なら既定の場所。</summary>
    public static bool IsInstalled(string? pixRoot = null)
    {
        pixRoot ??= DefaultRoot();
        if (pixRoot is null || !Directory.Exists(pixRoot))
        {
            return false;
        }
        try
        {
            return Directory.EnumerateDirectories(pixRoot).Any(folder => File.Exists(Path.Combine(folder, CapturerFileName)));
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            return false;
        }
    }

    private static string? DefaultRoot()
    {
        var overridden = Environment.GetEnvironmentVariable(RootEnvironmentVariable);
        if (!string.IsNullOrEmpty(overridden))
        {
            return overridden;
        }
        var programFiles = Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles);
        return string.IsNullOrEmpty(programFiles) ? null : Path.Combine(programFiles, "Microsoft PIX");
    }
}
