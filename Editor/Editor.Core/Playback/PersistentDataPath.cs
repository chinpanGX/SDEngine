using System.Runtime.InteropServices;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Playback;

/// <summary>
/// ランタイムが PlayerPrefs とセーブを置く、保存のフォルダ。ランタイム（C++ の <c>MakePersistentDataPath</c>）と同じ決まりで求める。
/// 決まりを変えるときは、両方を変える。
/// </summary>
public static class PersistentDataPath
{
    private const string ChosenFolderArgument = "--persistent-data-dir";
    private const string ProjectArgument = "--project-dir";

    // この引数のどれかがあると、ランタイムは一時のフォルダを使う。
    private static readonly string[] s_temporaryArguments =
        ["--null-render", "--test-mode", "--capture-lockstep", "--scene", "--run-tests", "--visual-item"];

    private static readonly string[] s_devices = ["CON", "PRN", "AUX", "NUL"];

    /// <summary>LocalLow のフォルダ。得られなければ null。</summary>
    public static string? FindLocalLow()
    {
        var localAppDataLow = new Guid("A520A1A4-1780-4FF6-BD18-167343C5AF16");
        if (SHGetKnownFolderPath(in localAppDataLow, 0, IntPtr.Zero, out var text) != 0)
        {
            return null;
        }
        try
        {
            return Marshal.PtrToStringUni(text);
        }
        finally
        {
            Marshal.FreeCoTaskMem(text);
        }
    }

    /// <summary>
    /// ランタイムが使う、本物の保存のフォルダ。一時のフォルダを使う起動と、フォルダにできない名前では null。
    /// フォルダは作らない。会社名と製品名は、保存したファイルから読む。ランタイムもファイルを読むため。
    /// </summary>
    public static string? Resolve(string? projectRoot, IReadOnlyList<string> runtimeArguments, string? localLowRoot)
    {
        if (LastValue(runtimeArguments, ChosenFolderArgument) is { } chosen)
        {
            return FromRuntimeFolder(chosen);
        }
        if (runtimeArguments.Any(s_temporaryArguments.Contains))
        {
            return null;
        }
        var root = LastValue(runtimeArguments, ProjectArgument) is { } argument ? FromRuntimeFolder(argument) : projectRoot;
        if (root is null || localLowRoot is null)
        {
            return null;
        }
        var settings = ReadSettings(root);
        return Combine(localLowRoot, settings.CompanyName, settings.ResolveProductName(root));
    }

    /// <summary><paramref name="root"/> の下の <c>会社名/製品名</c>。フォルダにできない名前なら null。2 つとも省く名前なら <paramref name="root"/>。</summary>
    public static string? Combine(string root, string companyName, string productName)
    {
        var path = root;
        foreach (var name in new[] { companyName, productName })
        {
            if (name is "" or "." or "/" or " ")
            {
                continue;
            }
            if (MakeFolderName(name) is not { } folder)
            {
                return null;
            }
            path = Path.Combine(path, folder);
        }
        return path;
    }

    private static string? MakeFolderName(string name)
    {
        if (name.Any(character => character < 0x20) || name.EndsWith(' '))
        {
            return null;
        }
        var folder = new string(name.Select(character => ".<>:\"/\\|?*".Contains(character) ? '_' : character).ToArray());
        return IsReservedName(folder) ? null : folder;
    }

    private static bool IsReservedName(string name)
    {
        // 大文字にするのは ASCII だけ。ランタイムと同じ結果にするため。
        var upper = new string(name.Select(character => character is >= 'a' and <= 'z' ? (char)(character - 'a' + 'A') : character).ToArray());
        if (s_devices.Contains(upper))
        {
            return true;
        }
        return upper.Length == 4 && (upper.StartsWith("COM", StringComparison.Ordinal) || upper.StartsWith("LPT", StringComparison.Ordinal))
            && upper[3] is >= '1' and <= '9';
    }

    private static string? LastValue(IReadOnlyList<string> arguments, string name)
    {
        string? value = null;
        for (var index = 0; index + 1 < arguments.Count; index++)
        {
            if (arguments[index] == name)
            {
                value = arguments[index + 1];
            }
        }
        return value;
    }

    // 相対パスは、Runtime.exe の作業フォルダ（エディタの実行ファイルのフォルダ）から求める。
    private static string FromRuntimeFolder(string path)
    {
        return Path.GetFullPath(path, AppContext.BaseDirectory);
    }

    private static ProjectSettings ReadSettings(string root)
    {
        try
        {
            var document = ProjectSettingsSerializer.TryReadFile(Path.Combine(root, "Assets", "Settings", "ProjectSettings.asset"));
            return document?.Settings ?? ProjectSettings.Default;
        }
        catch (Exception exception) when (exception is ProjectSettingsException or IOException or UnauthorizedAccessException)
        {
            return ProjectSettings.Default;
        }
    }

    [DllImport("shell32.dll")]
    private static extern int SHGetKnownFolderPath(in Guid id, uint flags, IntPtr token, out IntPtr path);
}
