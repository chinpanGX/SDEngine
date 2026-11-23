using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Scene;

/// <summary>
/// 保存の操作（FR-EDT-09）。シーンと、未保存のアセット（Profile、Material）をすべて書く（<see cref="DirtyAssetTracker"/>）。
/// 名前の無いシーン（New Scene の直後）の Save は、保存先を聞く。失敗は <see cref="Failed"/> で知らせ、戻り値を偽にする
/// （1 つが失敗しても、残りは書く）。
/// </summary>
public sealed class SaveService
{
    public const string SceneExtension = ".scene";

    private readonly SceneDocument _scene;
    private readonly SceneSerializer _serializer;
    private readonly DirtyAssetTracker _assets;
    private readonly ISceneFileDialogs _dialogs;
    private readonly AssetDatabase? _database;

    /// <param name="database">GUID の表。あれば、シーンの保存のあとに表を作り直し、新しいシーンのファイルに <c>.meta</c>（<c>DefaultImporter</c>）を作る（FR-PRJ-05）。</param>
    public SaveService(
        SceneDocument scene, SceneSerializer serializer, DirtyAssetTracker assets, ISceneFileDialogs dialogs, AssetDatabase? database = null)
    {
        _scene = scene;
        _serializer = serializer;
        _assets = assets;
        _dialogs = dialogs;
        _database = database;
    }

    /// <summary>保存できなかったとき、人が読む理由。画面とログが受ける。</summary>
    public event Action<string>? Failed;

    /// <summary>シーンのファイルを書いたとき（絶対パス）。ファイル監視が、自分の書き込みを無視する控えに使う（FR-PRJ-03）。</summary>
    public event Action<string>? FileWritten;

    /// <summary>
    /// シーンと未保存のアセットをすべて書く。名前の無いシーンは、保存先を聞く（取り消したら、何も書かず false）。
    /// 全部書けたときだけ true。
    /// </summary>
    public bool Save()
    {
        var path = _scene.FilePath;
        if (string.IsNullOrEmpty(path))
        {
            path = Normalize(_dialogs.AskSavePath(null));
            if (path is null)
            {
                return false;
            }
        }
        return WriteAll(path);
    }

    /// <summary>保存先を聞いて、そこにシーンと未保存のアセットをすべて書く（Save As）。取り消したら、何も書かず false。</summary>
    public bool SaveAs()
    {
        var path = Normalize(_dialogs.AskSavePath(_scene.FilePath));
        return path is not null && WriteAll(path);
    }

    private static string? Normalize(string? path)
    {
        if (string.IsNullOrWhiteSpace(path))
        {
            return null;
        }
        var full = Path.GetFullPath(path);
        // 拡張子を付け忘れたものは、.scene を付ける。
        return Path.GetExtension(full).Length == 0 ? full + SceneExtension : full;
    }

    private bool WriteAll(string path)
    {
        var succeeded = true;
        try
        {
            _serializer.Save(_scene, path);
            _scene.SetFilePath(path);
            _scene.MarkSaved();
            FileWritten?.Invoke(path);
            _database?.Refresh();
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or SceneYamlException)
        {
            Failed?.Invoke($"シーンを保存できない: {path}（{exception.Message}）");
            succeeded = false;
        }

        try
        {
            _assets.SaveAll();
        }
        catch (AggregateException exception)
        {
            foreach (var inner in exception.InnerExceptions)
            {
                Failed?.Invoke(inner.Message);
            }
            succeeded = false;
        }
        return succeeded;
    }
}
