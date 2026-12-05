using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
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
    private readonly List<IDisposable> _owned = [];
    private HierarchyViewModel? _hierarchy;
    private PrefabStage? _stage;

    public PrefabTestContext()
    {
        Creator = new PrefabCreator(Scene, Undo, Files.Database, Schema, Choice, Warnings.Add);
        ApplyRevert = new PrefabApplyRevert(Scene, Undo, Files.Database, Schema, Warnings.Add);
    }

    public AssetProject Files { get; } = new();

    public SceneDocument Scene { get; } = new();

    public UndoStack Undo { get; } = new();

    public StubChoice Choice { get; } = new();

    public List<string> Warnings { get; } = [];

    public PrefabCreator Creator { get; }

    /// <summary>上書きを元の Prefab に書く、捨てる。</summary>
    public PrefabApplyRevert ApplyRevert { get; }

    /// <summary>インスタンスを普通のエンティティに戻す。</summary>
    public PrefabUnpacker Unpacker => new(Scene, Undo);

    public SelectionService Selection { get; } = new();

    /// <summary>Project の選択。</summary>
    public AssetSelectionService AssetSelection { get; } = new();

    /// <summary>シーンの Hierarchy（最初に使ったときに作る）。元の Prefab があるかは、プロジェクトの GUID の表で答える。</summary>
    public HierarchyViewModel Hierarchy =>
        _hierarchy ??= Own(new HierarchyViewModel(Scene, Selection) { PrefabExists = guid => PathOfGuid(guid) is not null, PrefabStage = Stage });

    /// <summary>保存していない変更の確認の偽物。</summary>
    public StubPrompt Prompt { get; } = new();

    /// <summary>Prefab Mode（最初に使ったときに作る）。</summary>
    public PrefabStage Stage => _stage ??= new PrefabStage(Scene, Undo, Selection, Files.Database, Schema, Prompt, Warnings.Add);

    /// <summary>
    /// <paramref name="name"/>（子に <paramref name="child"/>）の Prefab をプロジェクトに作り、そのインスタンスを 1 つシーンに置いた状態。
    /// 普通のエンティティ Ground もある。<paramref name="extra"/> は、根に足すコンポーネント。
    /// </summary>
    public static PrefabTestContext WithInstance(string name, string? child = null, params ComponentData[] extra)
    {
        var context = new PrefabTestContext();
        context.Add(name, null, extra);
        if (child is not null)
        {
            context.Add(child, name);
        }
        var asset = context.Creator.CreateFromEntity(context.Entity(name), "Assets")!.Value;
        // Prefab にした元のエンティティは消して、置いたインスタンスだけを残す。
        context.Scene.DestroyEntity(context.Entity(name).Id);
        context.Place(asset.Guid.ToString(), null);
        context.Add("Ground");
        return context;
    }

    /// <summary>
    /// <paramref name="outer"/>（子に <paramref name="child"/>）のインスタンスの根の下に、別の Prefab <paramref name="inner"/> のインスタンスを置いた状態。
    /// 外と中が別のインスタンスに属する、入れ子の最小の形。
    /// </summary>
    public static PrefabTestContext WithNestedInstance(string outer, string inner, string? child = null)
    {
        var context = WithInstance(outer, child);
        context.Add(inner);
        var asset = context.Creator.CreateFromEntity(context.Entity(inner), "Assets")!.Value;
        context.Scene.DestroyEntity(context.Entity(inner).Id);
        context.Place(asset.Guid.ToString(), context.Entity(outer).Id);
        return context;
    }

    /// <summary>
    /// <paramref name="outer"/> の Prefab の根の下に、別の Prefab <paramref name="inner"/> のインスタンスを持つ状態
    /// （<c>.prefab</c> の中の入れ子）。シーンには、外の Prefab のインスタンスが 1 つだけある。
    /// </summary>
    public static PrefabTestContext WithNestedPrefab(string outer, string inner)
    {
        var context = new PrefabTestContext();
        var innerAsset = context.CreatePrefab(inner);
        var outerAsset = context.CreatePrefab(outer);
        // 外の Prefab を開いて、根の下に中の Prefab を置く（自動保存で、外のファイルに書かれる）。
        context.Stage.Open(outerAsset.Path);
        context.Place(innerAsset.Guid, context.Entity(outer).Id);
        context.Stage.Close();
        context.Place(outerAsset.Guid, null);
        return context;
    }

    // 名前と Transform だけのエンティティから Prefab を作り、元のエンティティは消す。
    private (string Path, string Guid) CreatePrefab(string name)
    {
        Add(name);
        var asset = Creator.CreateFromEntity(Entity(name), "Assets")!.Value;
        Scene.DestroyEntity(Entity(name).Id);
        return (asset.Path, asset.Guid.ToString());
    }

    /// <summary>Prefab（GUID 32 桁）のインスタンスを、親の下（null なら最上位）に置く。</summary>
    public EntityId Place(string guid, EntityId? parent)
    {
        return new PrefabInstantiator(Scene, Selection, Undo, Files.Database, Schema, Warnings.Add).Place(guid, parent, null)!.Value;
    }

    public string? PathOfGuid(string guid)
    {
        return AssetGuid.TryParse(guid, out var id) && Files.Database.TryGetPath(id, out var path) ? path : null;
    }

    /// <summary>Hierarchy の行を、エンティティの名前で引く。</summary>
    public HierarchyRowViewModel Row(string name)
    {
        return Hierarchy.FindRow(Entity(name).Id)!;
    }

    /// <summary>エンティティを 1 つ選んだ状態の Inspector を作る。</summary>
    public InspectorViewModel InspectorFor(string name, PrefabApplyRevert? prefabs = null, PrefabStage? stage = null)
    {
        var id = Entity(name).Id;
        // Prefab の行は、選択が変わったときに作る。Prefab Mode を渡してから選ぶ。
        Selection.Set([], null);
        var inspector = Own(new InspectorViewModel(
            Scene, Selection, Undo, Schema, assetSelection: AssetSelection, prefabPathOfGuid: PathOfGuid, prefabs: prefabs)
        {
            PrefabStage = stage,
        });
        Selection.Set([id], id);
        return inspector;
    }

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

    /// <summary>エンティティが属するインスタンス（上書きの入れ物）。</summary>
    public PrefabInstanceData Instance(string name)
    {
        return Entity(name).PrefabLink!.Instance;
    }

    /// <summary>フィールドを 1 つ、履歴に積んで変える。<paramref name="path"/> はデータの道（<c>localPosition.0</c>）。</summary>
    public void Edit(string name, string typeName, string path, JsonNode? value)
    {
        Undo.Execute(SetFieldsCommand.Create(Scene, Entity(name).Id, typeName, (path, value)));
    }

    public static string NameOf(EntityData entity)
    {
        return new EntityInfoView(entity.FindComponent(EntityInfoView.TypeName)!).Name;
    }

    public PrefabAsset ReadPrefab(string path)
    {
        return PrefabSerializer.Read(Files.Read(path), Schema, PrefabSerializer.Loader(Files.Database, Schema));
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
        foreach (var item in _owned)
        {
            item.Dispose();
        }
        Files.Dispose();
    }

    private T Own<T>(T item)
        where T : IDisposable
    {
        _owned.Add(item);
        return item;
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

    /// <summary>決まった答えを返し、聞かれたかを覚える。</summary>
    public sealed class StubPrompt : IUnsavedChangesPrompt
    {
        public UnsavedChoice Answer { get; set; } = UnsavedChoice.Cancel;

        public bool WasAsked { get; private set; }

        public UnsavedChoice Ask(string? sceneName, IReadOnlyList<string> unsavedAssetNames)
        {
            WasAsked = true;
            return Answer;
        }
    }
}
