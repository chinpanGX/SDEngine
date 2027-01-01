using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Assets;

/// <summary>Create が作ったアセット。</summary>
/// <param name="Path">プロジェクトの根からの「/」区切りのパス。</param>
/// <param name="Guid">GUID（<c>.meta</c> の）。</param>
public readonly record struct CreatedAsset(string Path, AssetGuid Guid);

/// <summary>
/// Project の Create。種類ごとの初期の中身と <c>.meta</c> を、エディタが直接ディスクに書く（ランタイムが止まっていても作れる）。
/// 中身は既存の書き手（SceneSerializer、VolumeProfileDocument、MaterialDocument）で書く。Undo の対象にしない。
/// 書いたファイルは <see cref="FileWritten"/> で知らせるので、ファイル監視が二重に取り込まない。UI スレッドだけで使う。
/// </summary>
public sealed class AssetFactory(AssetDatabase database, SchemaDocument schema)
{
    private readonly SceneSerializer _scenes = new(schema);

    /// <summary>ファイルを書いたとき（絶対パス。内容のファイルと <c>.meta</c> の両方）。</summary>
    public event Action<string>? FileWritten;

    /// <param name="kind">種類。</param>
    /// <param name="folder">作るフォルダ（プロジェクトの根からの相対パス）。無ければ作る。</param>
    /// <param name="name">拡張子を除いた名前。null なら種類ごとの初期の名前（同名があれば番号を足す）。</param>
    /// <exception cref="IOException">書けない。</exception>
    public CreatedAsset Create(AssetKind kind, string folder, string? name = null)
    {
        var (defaultName, extension) = NewAssetTemplates.NameOf(kind);
        var folderPath = AssetDatabase.Normalize(folder).TrimEnd('/');
        var directory = database.FullPath(folderPath);
        if (kind is AssetKind.ScriptComponent or AssetKind.ScriptSystem)
        {
            return CreateScript(kind, folderPath, directory, AssetNaming.ToCppIdentifier(name ?? defaultName, defaultName));
        }
        if (kind == AssetKind.InputManager)
        {
            return CreateSettings(InputManagerAssetSerializer.FileName, full => new InputManagerAssetDocument(full).Save());
        }
        if (kind == AssetKind.PhysicsManager)
        {
            return CreateSettings(PhysicsManagerAssetSerializer.FileName, full => new PhysicsManagerAssetDocument(full).Save());
        }
        if (kind == AssetKind.EditorBuildSettings)
        {
            return CreateSettings(EditorBuildSettingsSerializer.FileName, full => new EditorBuildSettingsDocument(full).Save());
        }
        if (kind == AssetKind.ProjectSettings)
        {
            var settings = ProjectSettings.Default with { ProductName = ProjectSettings.DefaultProductName(database.FullPath("")) };
            return CreateSettings(ProjectSettingsSerializer.FileName, full => new ProjectSettingsDocument(full, settings).Save());
        }
        var unique = AssetNaming.MakeUnique(directory, name ?? defaultName, extension);
        var path = folderPath + "/" + unique + extension;
        var full = database.FullPath(path);
        Directory.CreateDirectory(directory);
        switch (kind)
        {
            case AssetKind.Scene:
                _scenes.Save(NewAssetTemplates.Scene(schema), full);
                break;
            case AssetKind.VolumeProfile:
                NewAssetTemplates.VolumeProfile(schema, full).Save();
                break;
            case AssetKind.Material:
                NewAssetTemplates.Material(unique, full).Save();
                break;
            case AssetKind.PhysicsMaterial:
                NewAssetTemplates.PhysicsMaterial(full).Save();
                break;
            case AssetKind.AnimatorController:
                NewAssetTemplates.AnimatorController(full).Save();
                break;
            case AssetKind.AudioMixer:
                NewAssetTemplates.AudioMixer(full).Save();
                break;
            case AssetKind.AvatarMask:
                new AvatarMaskDocument(full).Save();
                break;
            default:
                throw new ArgumentOutOfRangeException(nameof(kind), kind, null);
        }
        return Track(path, full);
    }

    // ファイルの名前が型の名前になるので、番号は空白なしで足す。.h と .cpp のどちらかがあれば使用中とみなし、
    // コンポーネントの組がそろって同じ名前になり、システムの型もコンポーネントの型とぶつからないようにする。
    // 戻りは、コンポーネントなら .h（シーンが型を指す GUID）、システムなら .cpp。
    private CreatedAsset CreateScript(AssetKind kind, string folderPath, string directory, string typeName)
    {
        var taken = AssetNaming.TakenNames(directory);
        var unique = AssetNaming.MakeUnique(typeName, "",
            candidate => taken.Contains(candidate + NewAssetTemplates.ScriptHeaderExtension)
                || taken.Contains(candidate + NewAssetTemplates.ScriptSourceExtension),
            separator: "");
        Directory.CreateDirectory(directory);
        var stem = folderPath + "/" + unique;
        var source = stem + NewAssetTemplates.ScriptSourceExtension;
        if (kind == AssetKind.ScriptSystem)
        {
            File.WriteAllText(database.FullPath(source), NewAssetTemplates.ScriptSystemSource(unique));
            return Track(source, database.FullPath(source));
        }
        var header = stem + NewAssetTemplates.ScriptHeaderExtension;
        File.WriteAllText(database.FullPath(header), NewAssetTemplates.ScriptComponentHeader(unique));
        File.WriteAllText(database.FullPath(source), NewAssetTemplates.ScriptComponentSource(unique));
        Track(source, database.FullPath(source));
        return Track(header, database.FullPath(header));
    }

    // Runtime は決まった場所の 1 つだけを読むので、置き場所と名前は固定し、あれば上書きせずにそれを返す。
    private CreatedAsset CreateSettings(string fileName, Action<string> save)
    {
        var path = RenderPipelineAssetLocator.SettingsFolder + "/" + fileName;
        var full = database.FullPath(path);
        if (!File.Exists(full))
        {
            save(full);
        }
        return Track(path, full);
    }

    private CreatedAsset Track(string path, string full)
    {
        FileWritten?.Invoke(full);
        database.Track(path);   // .meta を書く（AssetDatabase.FileWritten が控えに足す）
        if (!database.TryGetGuid(path, out var guid))
        {
            throw new IOException($"{path} を GUID の表に載せられなかった");
        }
        return new CreatedAsset(path, guid);
    }
}
