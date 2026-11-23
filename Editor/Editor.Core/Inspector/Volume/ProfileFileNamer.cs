using System.Text;

namespace SDEngine.Editor.Core.Inspector.Volume;

/// <summary>
/// Profile の [New] と [Clone] が作るファイルのパス（25_Inspector 3.6 節、決めたこと 1）。パスはプロジェクトの根からの相対で、
/// <c>/</c> 区切り。Volume は Profile をパスで指す（D-VOL-11）。
/// </summary>
public static class ProfileFileNamer
{
    public const string Extension = ".volumeprofile";

    private const string AssetsFolder = "Assets";
    private const string DefaultScenesFolder = "Assets/Scenes";
    private const string NewSuffix = " Profile";

    /// <summary>
    /// New のパス。シーンのファイルの隣のシーン名のフォルダ（<c>Assets/Scenes/&lt;シーン名&gt;/</c>。D-ENG-52）に
    /// 「&lt;エンティティ名&gt; Profile.volumeprofile」。シーンがまだ保存されていない（<paramref name="scenePath"/> が空）ときは
    /// <c>Assets/</c> の直下。同じ名前のファイルがあるとき（<paramref name="exists"/>）は、名前のあとに「 1」「 2」…を付ける。
    /// </summary>
    /// <param name="scenePath">シーンのファイルのパス（絶対でも相対でもよい。<c>Assets</c> の名前のフォルダの下のとき、そこからの相対にする）。</param>
    public static string NewPath(string? scenePath, string entityName, Func<string, bool>? exists = null)
    {
        var folder = string.IsNullOrWhiteSpace(scenePath) ? AssetsFolder : SceneFolder(scenePath);
        var name = SafeFileName(entityName) + NewSuffix;
        return Unique(folder, name, exists, numberFirst: false);
    }

    /// <summary>
    /// Clone のパス。元の Profile と同じフォルダに「&lt;元の名前&gt; 1.volumeprofile」。あれば「 2」、「 3」…にする。
    /// </summary>
    public static string ClonePath(string sourcePath, Func<string, bool>? exists = null)
    {
        var normalized = sourcePath.Trim().Replace('\\', '/');
        var slash = normalized.LastIndexOf('/');
        var folder = slash < 0 ? string.Empty : normalized[..slash];
        var file = slash < 0 ? normalized : normalized[(slash + 1)..];
        var dot = file.LastIndexOf('.');
        var name = dot < 0 ? file : file[..dot];
        return Unique(folder, name, exists, numberFirst: true);
    }

    // シーンのファイルの隣の、シーン名のフォルダ。Assets の名前のフォルダが無いパス（置き場が決まっていないシーン）は、既定の Assets/Scenes/。
    private static string SceneFolder(string scenePath)
    {
        var segments = scenePath.Trim().Replace('\\', '/').Split('/', StringSplitOptions.RemoveEmptyEntries);
        var sceneName = Path.GetFileNameWithoutExtension(segments[^1]);
        var assets = Array.FindLastIndex(segments, segment => segment.Equals(AssetsFolder, StringComparison.OrdinalIgnoreCase));
        if (assets < 0 || assets >= segments.Length - 1)
        {
            return $"{DefaultScenesFolder}/{sceneName}";
        }
        var folders = new List<string> { AssetsFolder };
        folders.AddRange(segments[(assets + 1)..^1]);
        folders.Add(sceneName);
        return string.Join('/', folders);
    }

    private static string Unique(string folder, string name, Func<string, bool>? exists, bool numberFirst)
    {
        var number = numberFirst ? 1 : 0;
        while (true)
        {
            var file = (number == 0 ? name : $"{name} {number}") + Extension;
            var candidate = folder.Length == 0 ? file : $"{folder}/{file}";
            if (exists is null || !exists(candidate))
            {
                return candidate;
            }
            ++number;
        }
    }

    // ファイル名に使えない文字は _ にする。空になるときは Volume。
    private static string SafeFileName(string name)
    {
        var invalid = Path.GetInvalidFileNameChars();
        var builder = new StringBuilder(name.Length);
        foreach (var character in name.Trim())
        {
            builder.Append(Array.IndexOf(invalid, character) >= 0 ? '_' : character);
        }
        return builder.Length == 0 ? "Volume" : builder.ToString();
    }
}
