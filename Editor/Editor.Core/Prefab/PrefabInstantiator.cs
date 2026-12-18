using System.Numerics;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Prefab;

/// <summary>
/// プロジェクトの Prefab から、シーンにインスタンスを 1 つ足す（Hierarchy と Scene View へのドロップから呼ぶ）。
/// 根と子孫をまとめて 1 回の Undo で作り、根を選ぶ。名前と中身は Prefab のまま。
/// 位置を指定したときは、根の位置の上書きとしてインスタンスに持つ（シーンを書いて読み戻しても同じ位置になる）。
/// UI スレッドだけで使う。
/// </summary>
public sealed class PrefabInstantiator(
    SceneDocument document, SelectionService selection, UndoStack undo, AssetDatabase database, SchemaDocument schema,
    Action<string>? warn = null)
{
    private const string Extension = ".prefab";

    // ドラッグの間に何度も検査するので、中の Prefab の一覧をファイルの更新時刻が変わるまで使い回す。
    private readonly PrefabNestingCache _nesting = new(guid => FullPathOf(database, guid), ReadText);

    /// <summary>パスが Prefab のファイルか（拡張子で決める）。</summary>
    public static bool IsPrefabPath(string path)
    {
        return path.EndsWith(Extension, StringComparison.OrdinalIgnoreCase);
    }

    /// <param name="guid">Prefab の GUID（32 桁）。</param>
    /// <param name="parent">親にするエンティティ（末尾の子になる）。null なら最上位。</param>
    /// <param name="position">根の位置。null なら Prefab の値のまま。</param>
    /// <returns>作ったインスタンスの根。Prefab を読めなかったとき、入れ子が輪になるときは null（理由は <c>warn</c>）。</returns>
    public EntityId? Place(string guid, EntityId? parent, Vector3? position)
    {
        if (!CanPlace(guid))
        {
            warn?.Invoke($"Prefab を置けない: 入れ子が循環する（{guid}）");
            return null;
        }
        if (Load(guid) is not { } prefab)
        {
            return null;
        }
        var instance = new PrefabInstanceData(EntityId.NewId().LowBits(), guid);
        if (position is { } given)
        {
            var transform = SceneYaml.ComponentFileId(prefab.Root.Id, TransformView.TypeName);
            instance.Modifications.Add(new PropertyModification(transform, "m_LocalPosition.x", FloatText.Shortest(given.X)));
            instance.Modifications.Add(new PropertyModification(transform, "m_LocalPosition.y", FloatText.Shortest(given.Y)));
            instance.Modifications.Add(new PropertyModification(transform, "m_LocalPosition.z", FloatText.Shortest(given.Z)));
        }
        var built = PrefabInstanceBuilder.Build(prefab, instance, schema);
        var root = built[0];
        var name = new EntityInfoView(root.FindComponent(EntityInfoView.TypeName)!).Name;
        undo.Execute(new PlaceCommand(document, "Place " + name, parent, built));
        selection.Set([root.Id], root.Id);
        return root.Id;
    }

    /// <summary>
    /// 置けるか。Prefab Mode で、開いている Prefab 自身か、それを中に含む Prefab は置けない（入れ子が輪になる）。
    /// シーンを開いている間は、いつも置ける。
    /// </summary>
    public bool CanPlace(string guid)
    {
        return OpenPrefab() is not { } open || !PrefabDependencyGraph.WouldCreateCycle(open, guid, _nesting.NestedOf);
    }

    // Prefab Mode は、開いた Prefab のパスをドキュメントに入れる。シーンを開いている間は null。
    private string? OpenPrefab()
    {
        return document.FilePath is { } file && IsPrefabPath(file)
            && database.TryGetGuid(Path.GetRelativePath(database.Root, file), out var id)
            ? id.ToString()
            : null;
    }

    // 輪の検査のための GUID からフルパスの引き方。引けない Prefab は、中に何も持たないものとして扱う。
    private static string? FullPathOf(AssetDatabase database, string guid)
    {
        return AssetGuid.TryParse(guid, out var id) && database.TryGetPath(id, out var path) ? database.FullPath(path) : null;
    }

    // 輪の検査のための読み方。読めない Prefab は、中に何も持たないものとして扱う（置くときの読み込みが、改めて断る）。
    private static string? ReadText(string fullPath)
    {
        try
        {
            return File.ReadAllText(fullPath);
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            return null;
        }
    }

    // GUID の表から Prefab のファイルを引いて読む。引けない、読めないときは、警告して null。
    private PrefabAsset? Load(string guid)
    {
        if (!AssetGuid.TryParse(guid, out var id) || !database.TryGetPath(id, out var path))
        {
            warn?.Invoke($"Prefab を置けない: プロジェクトに無い（{guid}）");
            return null;
        }
        try
        {
            return PrefabSerializer.Read(File.ReadAllText(database.FullPath(path)), schema, PrefabSerializer.Loader(database, schema), database);
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or SceneYamlException)
        {
            warn?.Invoke($"Prefab を置けない（{path}）: {exception.Message}");
            return null;
        }
    }

    /// <summary>展開したインスタンスを、親の末尾に作る。Undo は、根ごと消す。</summary>
    [EditorCommand("Prefab.Place")]
    private sealed class PlaceCommand(SceneDocument document, string name, EntityId? parent, IReadOnlyList<EntityData> built)
        : IUndoableCommand
    {
        public string Name => name;

        public void Do()
        {
            using var group = document.BeginChangeGroup();
            foreach (var entity in built)
            {
                // 親が先に来るので、末尾に足していけば Prefab の並びになる。写しは Do のたびに取り直す（Redo で同じ中身になる）。
                document.CreateEntity(
                    entity.Id, entity.Parent ?? parent, int.MaxValue, entity.Components.Select(component => component.Clone()))
                    .PrefabLink = entity.PrefabLink;
            }
        }

        public void Undo()
        {
            document.DestroyEntity(built[0].Id);
        }
    }
}
