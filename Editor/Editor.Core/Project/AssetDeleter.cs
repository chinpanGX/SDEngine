using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Platform;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Selection;

namespace SDEngine.Editor.Core.Project;

/// <summary>アセットを消す前の確認。</summary>
public interface IAssetDeletePrompt
{
    /// <param name="paths">実際に送る対象（プロジェクトの根からの相対パス）。</param>
    /// <returns>偽なら何も消さない。</returns>
    bool Confirm(IReadOnlyList<string> paths);
}

/// <summary>
/// アセットとフォルダを、<c>.meta</c> と一緒にごみ箱へ送る。Undo の対象にしない（戻すのは、ごみ箱から）。
/// 開いているシーンと Prefab、それを含むフォルダ、根のフォルダは残し、Console に警告を出す。
/// パスは、プロジェクトの根からの「/」区切りの相対パス。UI スレッドだけで使う。
/// </summary>
/// <param name="prefabStage">Prefab Mode。無いときは、<paramref name="scene"/> のファイルを開いているシーンにする。</param>
public sealed class AssetDeleter(
    AssetDatabase database, IRecycleBin recycleBin, IAssetDeletePrompt prompt, SceneDocument scene, PrefabStage? prefabStage,
    MaterialStore materials, VolumeProfileStore profiles, AssetSelectionService selection, LogStore logs)
{
    /// <summary>消したあとに出す。引数は、ディスクから無くなった対象（フォルダは、フォルダのパスだけ。中のファイルは並べない）。</summary>
    public event Action<IReadOnlyList<string>>? Deleted;

    /// <summary>確認してから、ごみ箱へ送る。1 つでもディスクから無くなれば真。</summary>
    public bool Delete(IReadOnlyList<string> paths)
    {
        var targets = WithoutNested(paths).Where(CanDelete).ToList();
        if (targets.Count == 0 || !prompt.Confirm(targets))
        {
            return false;
        }

        // .meta を先に送ると、途中で表が作り直されたときに、残ったファイルに新しい GUID の .meta ができる。
        var sent = targets
            .SelectMany(path => new[] { path, path + MetaFile.MetaExtension }.Where(Exists))
            .ToList();
        try
        {
            recycleBin.Send([.. sent.Select(database.FullPath)]);
        }
        catch (IOException exception)
        {
            Warn($"ごみ箱に送れませんでした: {exception.Message}（残ったもの: {string.Join("、", sent.Where(Exists))}）");
        }

        // 一部だけ送れた失敗でも、消えたファイルの文書が残ると、次の保存でファイルが戻る。
        var gone = targets.Where(path => !Exists(path)).ToList();
        if (gone.Count == 0)
        {
            return false;
        }
        foreach (var path in gone)
        {
            materials.Close(path);
            profiles.Close(path);
        }
        database.Refresh();
        if (selection.Path is { } selected && gone.Any(path => IsSameOrUnder(selected, path)))
        {
            selection.Clear();
        }
        Deleted?.Invoke(gone);
        return true;
    }

    // ほかの対象のフォルダの中にあるものと、同じパスの重なりを外す（二重に送らない）。
    private IEnumerable<string> WithoutNested(IReadOnlyList<string> paths)
    {
        var distinct = paths.Select(AssetDatabase.Normalize).DistinctBy(database.FullPath, StringComparer.OrdinalIgnoreCase).ToList();
        return distinct.Where(path => !distinct.Any(other => other != path && IsSameOrUnder(path, other)));
    }

    private bool CanDelete(string path)
    {
        if (RefusalReason(path) is not { } reason)
        {
            return true;
        }
        Warn($"{path} を削除できません（{reason}）");
        return false;
    }

    private string? RefusalReason(string path)
    {
        if (IsSameOrUnder(database.AssetsFolder, path) || !IsSameOrUnder(path, database.AssetsFolder))
        {
            return $"{database.AssetsFolder} そのもの、または {database.AssetsFolder} の外です";
        }
        var scenePath = prefabStage is null ? scene.FilePath : prefabStage.ScenePath;
        if (scenePath is not null && IsSameOrUnder(scenePath, path))
        {
            return "開いているシーンか、それを含むフォルダです";
        }
        if (prefabStage?.OpenPaths.Any(open => IsSameOrUnder(open, path)) == true)
        {
            return "開いている Prefab か、それを含むフォルダです";
        }
        return Exists(path) ? null : "ディスクにありません";
    }

    private bool IsSameOrUnder(string path, string root)
    {
        return AssetDatabase.IsSameOrUnder(database.FullPath(path), database.FullPath(root));
    }

    private bool Exists(string path)
    {
        return Path.Exists(database.FullPath(path));
    }

    private void Warn(string message)
    {
        logs.AddEditorEntry(LogLevel.Warning, message);
    }
}
