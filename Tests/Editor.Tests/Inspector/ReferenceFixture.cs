using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests;

/// <summary>
/// 参照の欄（FR-INS-07）のテスト用の部品。使い捨てのプロジェクト（モデルの中の Mesh、テクスチャ、Volume Profile）と、
/// フィールドを渡した 1 つのコンポーネント（FixtureComponent）を持つエンティティ（Owner）、それを持たないエンティティ（Bare）、
/// Undo の履歴、アセットの窓口（<see cref="AssetReferenceCatalog"/>）を持つ。
/// </summary>
internal sealed class ReferenceRig : IDisposable
{
    public const string ModelPath = "Assets/Models/Hall/Hall.gltf";
    public const string TexturePath = "Assets/Textures/Brick.dds";
    public const string ProfilePath = "Assets/Profiles/GlobalVolume.volumeprofile";

    private readonly AssetProject _project = new();

    /// <param name="fieldsJson">FixtureComponent のフィールドの並び（schema.json の fields の形）。</param>
    public ReferenceRig(string fieldsJson, JsonNode? initialValue = null, string? initialField = null)
    {
        foreach (var path in new[] { ModelPath, TexturePath, ProfilePath, "Assets/Notes/readme.txt" })
        {
            _project.Write(path);
        }
        _project.Database.Refresh();   // .meta を作る
        var meta = MetaFile.Read(_project.Read(ModelPath + ".meta")).WithSubAssets(
            [new MetaSubAsset("Mesh", "Hall_Pillar", 1), new MetaSubAsset("Mesh", "Hall_Arch", 2), new MetaSubAsset("Material", "Hall_Stone", 3)]);
        _project.Write(ModelPath + ".meta", meta.Write());

        Catalog = new AssetReferenceCatalog(_project.Database, new PhysicalAssetFileSystem(_project.Root));
        Schema = SchemaDocument.Parse($$"""
            {
              "schemaHash": "fixture",
              "components": [
                { "category": "Test", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "EntityInfo",
                  "fields": [ { "name": "name", "ftype": "string", "default": "", "meta": {} } ] },
                { "category": "Test", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "{{SchemaFixtures.ComponentTypeName}}",
                  "fields": {{fieldsJson}} },
                { "category": "Test", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "OtherComponent", "fields": [] }
              ],
              "enums": []
            }
            """);
        Scene = new SceneDocument();
        Undo = new UndoStack();
        Owner = Scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, [Info("Owner"), ComponentData.CreateDefault(Schema, SchemaFixtures.ComponentTypeName)]);
        Other = Scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, [Info("Other"), ComponentData.CreateDefault(Schema, SchemaFixtures.ComponentTypeName)]);
        Bare = Scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, [Info("Bare"), ComponentData.CreateDefault(Schema, "OtherComponent")]);
        if (initialField is not null)
        {
            Data.Set(initialField, initialValue?.DeepClone());
        }
        Component = InspectorViewModelBuilder.Build(Schema, Data, new ComponentEditContext(Scene, Owner.Id, Undo, null, Schema, null, Catalog));
    }

    public SchemaDocument Schema { get; }

    public SceneDocument Scene { get; }

    public UndoStack Undo { get; }

    public AssetReferenceCatalog Catalog { get; }

    public AssetDatabase Database => _project.Database;

    public string Root => _project.Root;

    public EntityData Owner { get; }

    /// <summary>FixtureComponent を持つ、Owner とは別のエンティティ。</summary>
    public EntityData Other { get; }

    /// <summary>FixtureComponent を持たないエンティティ。</summary>
    public EntityData Bare { get; }

    public ComponentInspectorViewModel Component { get; }

    /// <summary>シーンの中の FixtureComponent そのもの。</summary>
    public ComponentData Data => Scene.Find(Owner.Id)!.FindComponent(SchemaFixtures.ComponentTypeName)!;

    /// <summary>Project の一覧の 1 行から作る、ドラッグの中身（サブアセットは <paramref name="subAsset"/>）。</summary>
    public AssetDragData Drag(string path, string? subAsset = null)
    {
        var item = new AssetItemViewModel(path, isFolder: false, _ => { });
        if (subAsset is not null)
        {
            var sub = Database.GetSubAssets(path).Single(entry => entry.Name == subAsset);
            item = new AssetItemViewModel(new SubAssetReference(path, sub.FileId), sub.Name, sub.Type, _ => { });
        }
        return AssetDragData.FromItem(item, Database) ?? throw new InvalidOperationException($"ドラッグの中身を作れない: {path}");
    }

    /// <summary>GUID の表に無い Material のドラッグの中身（ファイルの無い Material。.mat の拡張子は FR-PRJ-04 が足す）。</summary>
    public static AssetDragData Material(long fileId = 0)
    {
        return new AssetDragData(AssetGuid.NewId(), fileId, "Material");
    }

    public void Dispose()
    {
        Component.Dispose();
        _project.Dispose();
    }

    private ComponentData Info(string name)
    {
        var info = ComponentData.CreateDefault(Schema, EntityInfoView.TypeName);
        new EntityInfoView(info).Name = name;
        return info;
    }
}
