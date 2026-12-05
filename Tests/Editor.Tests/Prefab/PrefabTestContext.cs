using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.SceneFiles;

namespace SDEngine.Editor.Tests.PrefabFiles;

/// <summary>
/// Prefab の操作のテストの土台。使い捨てのプロジェクト（<see cref="Files"/>）、シーン、Undo、<see cref="PrefabCreator"/> を持つ。
/// エンティティは名前で足して、名前で引く（名前は重ならないこと）。
/// </summary>
internal sealed class PrefabTestContext : IDisposable
{
    public static readonly SchemaDocument Schema = SampleScenes.LoadSchema();

    private int _seed;

    public PrefabTestContext()
    {
        Creator = new PrefabCreator(Scene, Undo, Files.Database, Schema, Choice, Warnings.Add);
    }

    public AssetProject Files { get; } = new();

    public SceneDocument Scene { get; } = new();

    public UndoStack Undo { get; } = new();

    public StubChoice Choice { get; } = new();

    public List<string> Warnings { get; } = [];

    public PrefabCreator Creator { get; }

    public static PrefabTestContext WithEntity(string name)
    {
        var context = new PrefabTestContext();
        context.Add(name);
        return context;
    }

    /// <summary>名前と Transform を持つエンティティを、親の末尾の子に足す（parent が null なら根の末尾）。</summary>
    public EntityId Add(string name, string? parent = null, params ComponentData[] extra)
    {
        var id = EntityId.NewId();
        Scene.CreateEntity(
            id, parent is null ? null : Entity(parent).Id, int.MaxValue,
            [SceneFileFixtures.Info(Schema, name), SceneFileFixtures.Transform(Schema, ++_seed), .. extra]);
        return id;
    }

    public EntityData Entity(string name)
    {
        return Scene.Entities().Single(entity => NameOf(entity) == name);
    }

    public static string NameOf(EntityData entity)
    {
        return new EntityInfoView(entity.FindComponent(EntityInfoView.TypeName)!).Name;
    }

    public PrefabAsset ReadPrefab(string path)
    {
        return PrefabSerializer.Read(Files.Read(path), Schema);
    }

    /// <summary>シーンを書いて読み戻したエンティティ（インスタンスは、プロジェクトの Prefab から展開する）。</summary>
    public IReadOnlyList<EntityData> Reload()
    {
        return SceneYaml.Read(
            SceneYaml.Write(Scene, Schema), Schema,
            guid => Files.Database.TryGetPath(AssetGuid.Parse(guid), out var path) ? ReadPrefab(path) : null);
    }

    public void Dispose()
    {
        Files.Dispose();
    }

    /// <summary>決まった答えを返し、聞かれた回数を数える。</summary>
    public sealed class StubChoice : IPrefabCreateChoice
    {
        public PrefabCreateKind Answer { get; set; } = PrefabCreateKind.Original;

        public int Asked { get; private set; }

        public PrefabCreateKind Ask(string entityName)
        {
            ++Asked;
            return Answer;
        }
    }
}
