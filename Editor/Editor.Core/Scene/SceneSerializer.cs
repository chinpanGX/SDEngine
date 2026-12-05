using System.Text;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Scene;

/// <summary>シーンのファイルを読んだ結果。</summary>
/// <param name="Migrated">古い版を移行した、またはパスの参照を GUID に直した（保存するとファイルが変わる）。</param>
public readonly record struct SceneLoadResult(int EntityCount, bool Migrated);

/// <summary>
/// シーンのファイル（YAML。Unity と同じ形）の読み書き。形と読み書きの本体は <see cref="SceneYaml"/> で、
/// ここは、読むときに古い版を移行し（<see cref="SceneMigrator"/>）、書くときにファイルを壊さないよう一時ファイルを経由する。
/// すべてのフィールドを明示して書き、版は型ごとの <c>serializedVersion</c>。
/// 文字コードは UTF-8（BOM なし）、改行は LF。
/// </summary>
public sealed class SceneSerializer
{
    private static readonly UTF8Encoding s_utf8 = new(false);

    private readonly SchemaDocument _schema;
    private readonly SceneMigrator _migrator;

    public SceneSerializer(SchemaDocument schema, SceneMigrator? migrator = null)
    {
        _schema = schema;
        _migrator = migrator ?? SceneMigrator.Default;
    }

    public SchemaDocument Schema => _schema;

    /// <summary>シーンのファイルの中身（YAML）にする。</summary>
    /// <exception cref="SceneYamlException">型情報が足りない、書けない値がある。</exception>
    public string Serialize(SceneDocument scene)
    {
        return SceneYaml.Write(scene, _schema);
    }

    /// <summary>シーンのファイルの中身を、古い版を移行して読む。根から深さ優先の順（<see cref="SceneDocument.ReplaceAll"/> にそのまま渡せる）。</summary>
    /// <param name="migrated">古い版を移行した。</param>
    /// <param name="prefabs">GUID から元の Prefab を引く。シーンに Prefab のインスタンスがあるときに要る。</param>
    /// <exception cref="SceneYamlException">ファイルの形が違う。</exception>
    /// <exception cref="SceneMigrationException">移行できない。</exception>
    public IReadOnlyList<EntityData> Deserialize(string yaml, out bool migrated, Func<string, PrefabAsset?>? prefabs = null)
    {
        var current = _migrator.Migrate(yaml, _schema, out migrated);
        return SceneYaml.Read(current, _schema, prefabs);
    }

    /// <summary>
    /// ファイルに書く。同じフォルダの一時ファイルに書いてから置き換えるので、途中で失敗しても、元のファイルは壊れない。
    /// フォルダが無ければ作る。このクラスは <paramref name="scene"/> の保存先と未保存の印は変えない（<see cref="SaveService"/> が行う）。
    /// </summary>
    /// <exception cref="SceneYamlException">書けない値がある。</exception>
    /// <exception cref="IOException">ファイルに書けない。</exception>
    public void Save(SceneDocument scene, string path)
    {
        var text = Serialize(scene);
        var full = Path.GetFullPath(path);
        Directory.CreateDirectory(Path.GetDirectoryName(full)!);
        var temporary = full + ".tmp";
        try
        {
            File.WriteAllText(temporary, text, s_utf8);
            File.Move(temporary, full, overwrite: true);
        }
        finally
        {
            if (File.Exists(temporary))
            {
                File.Delete(temporary);
            }
        }
    }

    /// <summary>
    /// ファイルを読んで、<paramref name="scene"/> の中身を入れ替える。保存先をそのファイルにし、未保存の印を消す。
    /// ただし古い版を移行した、またはパスの参照を GUID に直したときは、保存するとファイルが変わるので、未保存のままにする。
    /// </summary>
    /// <param name="database">GUID の表。あれば、パスで保存した Volume の <c>profile</c> を GUID に直す。</param>
    /// <exception cref="FileNotFoundException">ファイルが無い。</exception>
    /// <exception cref="IOException">ファイルを読めない。</exception>
    /// <exception cref="SceneYamlException">ファイルの形が違う。</exception>
    /// <exception cref="SceneMigrationException">移行できない。</exception>
    public SceneLoadResult Load(string path, SceneDocument scene, AssetDatabase? database = null)
    {
        var full = Path.GetFullPath(path);
        if (!File.Exists(full))
        {
            throw new FileNotFoundException($"シーンのファイルが無い: {full}", full);
        }
        // 読めなければ、scene は変えない。
        var current = _migrator.Migrate(File.ReadAllText(full, s_utf8), _schema, out var migrated);
        var entities = SceneYaml.Read(current, _schema, guid => LoadPrefab(guid, database));
        scene.ReplaceAll(entities, SceneYaml.ReadEnvironment(current));
        var references = SceneMigrator.MigrateReferences(scene, database);
        scene.SetFilePath(full);
        migrated |= references > 0;
        if (!migrated)
        {
            scene.MarkSaved();
        }
        return new SceneLoadResult(entities.Count, migrated);
    }

    /// <summary>GUID の表から Prefab のファイルを引いて読む。引けなければ null（読む側が、元の Prefab が無いエラーにする）。</summary>
    private PrefabAsset? LoadPrefab(string guid, AssetDatabase? database)
    {
        return database is not null && AssetGuid.TryParse(guid, out var id) && database.TryGetPath(id, out var path)
            && File.Exists(database.FullPath(path))
            ? PrefabSerializer.Read(File.ReadAllText(database.FullPath(path), s_utf8), _schema)
            : null;
    }
}
