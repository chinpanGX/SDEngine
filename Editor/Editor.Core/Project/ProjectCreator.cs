using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Project;

/// <summary>プロジェクトの作成の結果。失敗のときは何も作っていない（消せずに残った物は <paramref name="Message"/> に書く）。</summary>
/// <param name="Succeeded">成功したか。</param>
/// <param name="Root">作ったプロジェクトの根の絶対パス。失敗のとき null。</param>
/// <param name="ScenePath">作ったシーンの絶対パス。失敗のとき null。</param>
/// <param name="Message">失敗の理由。成功のとき null。</param>
public readonly record struct ProjectCreateResult(bool Succeeded, string? Root, string? ScenePath, string? Message)
{
    public static ProjectCreateResult Success(string root, string scenePath) => new(true, root, scenePath, null);

    public static ProjectCreateResult Failure(string message) => new(false, null, null, message);
}

/// <summary>
/// 名前と置き場所から、プロジェクトのフォルダを作る。中身は基本のシーン、既定の描画の設定、空の <c>Assets/Scripts</c>。
/// 雛形のファイルは持たず、エディタの Create と同じ書き手で作る（中身が食い違わず、GUID も毎回新しくなる）。
/// </summary>
public sealed class ProjectCreator(SchemaDocument schema)
{
    private const string ScenesFolder = "Assets/Scenes";
    private const string ScriptsFolder = "Assets/Scripts";
    private const string SceneName = "SampleScene";

    // Windows が装置の名前として扱うので、フォルダの名前にすると開けなくなる。
    private static readonly HashSet<string> s_reservedNames = new(StringComparer.OrdinalIgnoreCase)
    {
        "CON", "PRN", "AUX", "NUL",
        "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
        "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9",
    };

    /// <param name="location">置き場所。すでにあるフォルダの絶対パスだけを受け付ける。</param>
    /// <param name="name">プロジェクトの名前。フォルダの名前になる。前後の空白は取り除かない。</param>
    public ProjectCreateResult Create(string location, string name)
    {
        if (!IsUsableName(name))
        {
            return ProjectCreateResult.Failure($"「{name}」はプロジェクトの名前に使えません");
        }
        if (!Path.IsPathFullyQualified(location) || !Directory.Exists(location))
        {
            return ProjectCreateResult.Failure($"置き場所「{location}」は、すでにあるフォルダの絶対パスではありません");
        }

        var root = Path.GetFullPath(Path.Combine(location, name));
        bool rootExisted;
        try
        {
            rootExisted = Directory.Exists(root);
            if (File.Exists(root) || (rootExisted && Directory.EnumerateFileSystemEntries(root).Any()))
            {
                return ProjectCreateResult.Failure($"{root} はすでにあり、空のフォルダではありません");
            }
        }
        catch (Exception exception) when (IsWriteFailure(exception))
        {
            // 空かどうかが分からないので、前からある物を消さないように、片付けはしない。
            return ProjectCreateResult.Failure(CannotWrite(root, exception));
        }

        try
        {
            return ProjectCreateResult.Success(root, WriteContents(root));
        }
        catch (Exception exception)
        {
            var leftover = RemoveCreated(rootExisted ? Path.Combine(root, "Assets") : root);
            if (!IsWriteFailure(exception))
            {
                throw;
            }
            return ProjectCreateResult.Failure(CannotWrite(root, exception) + leftover);
        }
    }

    private static bool IsUsableName(string name)
    {
        return name.Length > 0
            && name.IndexOfAny(Path.GetInvalidFileNameChars()) < 0
            && !char.IsWhiteSpace(name[^1])
            && name[^1] != '.'
            && !s_reservedNames.Contains(name.Split('.')[0]);
    }

    /// <returns>シーンの絶対パス。</returns>
    private string WriteContents(string root)
    {
        foreach (var folder in new[] { ScenesFolder, RenderPipelineAssetLocator.SettingsFolder, ScriptsFolder })
        {
            Directory.CreateDirectory(Path.Combine(root, folder));
        }
        RenderPipelineAssetLocator.LoadOrCreate(root);
        var scene = new AssetFactory(new AssetDatabase(root), schema).Create(AssetKind.Scene, ScenesFolder, SceneName);
        return Path.GetFullPath(Path.Combine(root, scene.Path));
    }

    /// <returns>消せなかったときに、理由の後ろに足す文。消せたときは空。</returns>
    private static string RemoveCreated(string folder)
    {
        try
        {
            if (Directory.Exists(folder))
            {
                Directory.Delete(folder, recursive: true);
            }
            return "";
        }
        catch (Exception exception) when (IsWriteFailure(exception))
        {
            return $" 作りかけのフォルダを消せませんでした: {folder}";
        }
    }

    private static string CannotWrite(string root, Exception exception) => $"{root} に書けません: {exception.Message}";

    private static bool IsWriteFailure(Exception exception) => exception is IOException or UnauthorizedAccessException;
}
