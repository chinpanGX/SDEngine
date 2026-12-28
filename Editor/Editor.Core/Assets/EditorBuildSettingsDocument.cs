namespace SDEngine.Editor.Core.Assets;

/// <summary>書き出すシーンの一覧の 1 行（Unity の Build Settings の Scenes In Build の 1 行）。</summary>
/// <param name="Enabled">オンの行だけが番号を持ち、Runtime から引ける。</param>
/// <param name="Path">プロジェクトの根からの「/」区切りのパス。ファイルに無いときは空。</param>
/// <param name="Guid">シーンの GUID。移動と名前の変更を、これで追う。</param>
public sealed record EditorBuildSettingsScene(bool Enabled, string Path, AssetGuid Guid);

/// <summary>
/// メモリ上の、書き出すシーンの一覧（<c>Assets/Settings/EditorBuildSettings.asset</c>）。
/// 編集は <see cref="EditorBuildSettingsCommands"/> の Undo のコマンドで行う。
/// </summary>
/// <param name="path">ファイルの絶対パス。</param>
/// <param name="scenes">行。null なら 0 行。</param>
/// <param name="database">GUID の表。null なら、行が持つパスをそのまま返す。</param>
public sealed class EditorBuildSettingsDocument(
    string? path = null, IReadOnlyList<EditorBuildSettingsScene>? scenes = null, AssetDatabase? database = null)
    : SettingsAssetDocument<IReadOnlyList<EditorBuildSettingsScene>>(path, scenes ?? [])
{
    /// <summary>
    /// 行の並び。GUID の表にあるシーンの <c>Path</c> は、今のパス。編集の履歴に残った古いパスが、Undo で戻らないように、読むたびに引く。
    /// </summary>
    public IReadOnlyList<EditorBuildSettingsScene> Scenes => database is null
        ? Value
        : [.. Value.Select(scene => database.TryGetPath(scene.Guid, out var current) ? scene with { Path = current } : scene)];

    /// <summary>Runtime が使う番号（オンの行だけに、上から 0、1、2）。オフの行は null。パスの無い行も数える。</summary>
    public int? BuildIndexOf(int row)
    {
        return Value[row].Enabled ? Value.Take(row).Count(scene => scene.Enabled) : null;
    }

    private protected override string Label => "書き出すシーンの一覧";

    private protected override string Write()
    {
        return EditorBuildSettingsSerializer.Write(this);
    }
}
