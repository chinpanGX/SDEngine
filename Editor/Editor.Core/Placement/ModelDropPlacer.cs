using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Placement;

/// <summary>
/// Project から Scene View へドロップしたモデルを、カーソルの下の面に置く（FR-PLC-02。エディタ主導。21 の 6.2）。
/// ランタイムが知らせた <c>DropOnView</c> を受け、<c>PickAt</c>（depth）で面の位置、<c>QueryNodeTree</c> でノード構成を問い合わせ、
/// 揃ったら GUID を発番して、階層まるごとを 1 回の Undo で作る。ルートの原点を交点に置く（AABB で持ち上げない）。
/// 何も無い所は、ランタイムが返す、注視点までの距離の光線上の点に置く。ランタイムが止まっている間は何もせず、ガードが
/// 「ランタイムを起動してください」を出す（U-12）。ルートが複数あるモデルは、モデル名の空のエンティティの下に並べる。
/// サブアセットの fileID は、モデルの <c>.meta</c> の表から、種類と名前で引く（無ければ、同じ種類の中の同じ番号）。
/// UI スレッドで使う。
/// </summary>
public sealed class ModelDropPlacer
{
    public static readonly TimeSpan PickTimeout = TimeSpan.FromSeconds(1);
    public static readonly TimeSpan NodeTreeTimeout = TimeSpan.FromSeconds(30);

    private static readonly string[] s_modelExtensions = [".gltf", ".glb", ".fbx"];

    private readonly SceneDocument _document;
    private readonly SelectionService _selection;
    private readonly UndoStack _undo;
    private readonly SchemaDocument _schema;
    private readonly RuntimeQueryService _queries;
    private readonly Func<string, string?> _pathOfGuid;
    private readonly Func<string, IReadOnlyList<MetaSubAsset>> _subAssets;
    private readonly Func<bool> _tryRequireRuntime;
    private readonly Action<string> _warn;

    /// <param name="pathOfGuid">アセットの GUID からパス（無ければ null）。</param>
    /// <param name="subAssets">パスの <c>.meta</c> のサブアセットの表。</param>
    /// <param name="tryRequireRuntime">ランタイムの協力が要る操作に進めるか（<c>RuntimeRequiredGuard.TryRequire</c>）。</param>
    /// <param name="warn">置けなかった理由など（Console に出す）。</param>
    public ModelDropPlacer(
        SceneDocument document,
        SelectionService selection,
        UndoStack undo,
        SchemaDocument schema,
        RuntimeQueryService queries,
        Func<string, string?> pathOfGuid,
        Func<string, IReadOnlyList<MetaSubAsset>> subAssets,
        Func<bool> tryRequireRuntime,
        Action<string> warn)
    {
        _document = document;
        _selection = selection;
        _undo = undo;
        _schema = schema;
        _queries = queries;
        _pathOfGuid = pathOfGuid;
        _subAssets = subAssets;
        _tryRequireRuntime = tryRequireRuntime;
        _warn = warn;
    }

    /// <summary><see cref="DropOnView"/> の受け手として、<paramref name="router"/> に登録する。</summary>
    public void Attach(RuntimeEventRouter router)
    {
        router.Register<DropOnView>(message => _ = PlaceSafeAsync(message));
    }

    // 受け手から呼ぶ。想定外の例外も、握りつぶさずに警告にする（呼び捨てのタスクの例外は、誰にも見えない）。
    private async Task PlaceSafeAsync(DropOnView drop)
    {
        try
        {
            await PlaceAsync(drop);
        }
        catch (Exception exception)
        {
            _warn($"モデルを置けなかった: {exception.Message}");
        }
    }

    /// <summary>ドロップを処理する。置いたらルートのエンティティの ID。置かなかったら null（理由は <c>warn</c> か、ガードの表示）。</summary>
    public async Task<EntityId?> PlaceAsync(DropOnView drop)
    {
        var path = _pathOfGuid(drop.Guid);
        if (path is null || !s_modelExtensions.Contains(Path.GetExtension(path), StringComparer.OrdinalIgnoreCase))
        {
            // モデルでないもの（テクスチャなど）は、Scene View では受けない。
            return null;
        }
        if (!_tryRequireRuntime())
        {
            return null;
        }
        try
        {
            var pickTask = _queries.AskAsync<PickAt, PickAtResult>(
                PickAt.MessageType, new PickAt { ViewId = drop.ViewId, X = drop.X, Y = drop.Y, Mode = PickMode.Depth }, PickTimeout);
            var treeTask = _queries.AskAsync<QueryNodeTree, QueryNodeTreeResult>(
                QueryNodeTree.MessageType, new QueryNodeTree { Guid = drop.Guid }, NodeTreeTimeout);
            var pick = await pickTask;
            var tree = await treeTask;
            if (!tree.Found)
            {
                _warn($"モデルを置けない（{path}）: {tree.Error}");
                return null;
            }
            var position = ViewCameraState.ReadVector3(pick.Position) ?? Vector3.Zero;
            return Create(drop.Guid, path, tree, position);
        }
        catch (Exception exception) when (exception is TimeoutException or InvalidOperationException)
        {
            // 応答が来る前に切断された、期限が過ぎた: 配置は取りやめる（21 の 6.3）。
            _warn($"モデルを置けなかった（{path}）: {exception.Message}");
            return null;
        }
    }

    private EntityId? Create(string guid, string path, QueryNodeTreeResult tree, Vector3 position)
    {
        var nodes = (tree.Nodes as JsonArray ?? []).OfType<JsonObject>().ToList();
        if (nodes.Count == 0)
        {
            _warn($"モデルを置けない（{path}）: ノードが無い");
            return null;
        }
        var subs = _subAssets(path);
        var meshes = (tree.Meshes as JsonArray ?? []).OfType<JsonObject>().ToList();
        var materials = (tree.Materials as JsonArray ?? []).OfType<JsonObject>().ToList();

        var ids = nodes.Select(_ => EntityId.NewId()).ToList();
        var children = nodes.Select(_ => new List<int>()).ToList();
        var roots = new List<int>();
        for (var i = 0; i < nodes.Count; i++)
        {
            var parent = (int?)nodes[i]["parent"] ?? -1;
            if (parent >= 0 && parent < nodes.Count && parent != i)
            {
                children[parent].Add(i);
            }
            else
            {
                roots.Add(i);
            }
        }

        var commands = new List<IUndoableCommand>();
        var name = Path.GetFileNameWithoutExtension(path);
        EntityId? container = null;
        EntityId rootId;
        if (roots.Count == 1)
        {
            rootId = ids[roots[0]];
        }
        else
        {
            container = EntityId.NewId();
            rootId = container.Value;
            var components = Basic(name);
            new TransformView(components[1]).LocalPosition = position;
            commands.Add(new CreateEntityCommand(_document, rootId, null, name, components));
        }

        void Visit(int index, EntityId? parent)
        {
            var node = nodes[index];
            var nodeName = (string?)node["name"] is { Length: > 0 } text ? text : name;
            var components = Basic(nodeName);
            var transform = new TransformView(components[1]);
            transform.LocalPosition = parent is null && container is null
                ? position
                : ViewCameraState.ReadVector3(node["translation"]) ?? Vector3.Zero;
            transform.LocalRotation = ViewCameraState.ReadQuaternion(node["rotation"]) ?? Quaternion.Identity;
            transform.LocalScale = ViewCameraState.ReadVector3(node["scale"]) ?? Vector3.One;
            AddMesh(components, guid, node, meshes, materials, subs);
            commands.Add(new CreateEntityCommand(_document, ids[index], parent ?? container, nodeName, components));
            foreach (var child in children[index])
            {
                Visit(child, ids[index]);
            }
        }

        foreach (var root in roots)
        {
            Visit(root, null);
        }
        _undo.Execute(new CompositeCommand("Place " + name, commands));
        _selection.Set([rootId], rootId);
        return rootId;
    }

    private List<ComponentData> Basic(string name)
    {
        var info = ComponentData.CreateDefault(_schema, EntityInfoView.TypeName);
        new EntityInfoView(info).Name = name;
        return [info, ComponentData.CreateDefault(_schema, TransformView.TypeName)];
    }

    private void AddMesh(
        List<ComponentData> components, string guid, JsonObject node, List<JsonObject> meshes, List<JsonObject> materials, IReadOnlyList<MetaSubAsset> subs)
    {
        var meshIndex = (int?)node["mesh"] ?? -1;
        if (meshIndex < 0 || meshIndex >= meshes.Count)
        {
            return;
        }
        var mesh = meshes[meshIndex];
        var meshSub = Find(subs, "Mesh", (string?)mesh["name"], meshIndex);
        if (meshSub is null)
        {
            _warn($"メッシュ {(string?)mesh["name"]} が .meta のサブアセットに無い（そのノードは描かない）");
            return;
        }
        var filter = ComponentData.CreateDefault(_schema, "MeshFilter");
        filter.Set("mesh", new AssetRef(guid, meshSub.FileId).ToJson());
        var refs = new JsonArray();
        foreach (var materialNode in mesh["materials"] as JsonArray ?? [])
        {
            var materialIndex = (int?)materialNode ?? -1;
            if (materialIndex >= 0 && materialIndex < materials.Count
                && Find(subs, "Material", (string?)materials[materialIndex]["name"], materialIndex) is { } materialSub)
            {
                refs.Add(new AssetRef(guid, materialSub.FileId).ToJson());
            }
            else
            {
                refs.Add(BuiltinAssets.DefaultMaterial.ToJson());
            }
        }
        var renderer = ComponentData.CreateDefault(_schema, "MeshRenderer");
        renderer.Set("materials", refs);
        components.Add(filter);
        components.Add(renderer);
    }

    // 種類と名前で引く。名前が合わなければ、同じ種類の中の index 番目（.meta の並びは、ファイルの中の順番）。
    private static MetaSubAsset? Find(IReadOnlyList<MetaSubAsset> subs, string type, string? name, int index)
    {
        var sameType = subs.Where(sub => sub.Type == type).ToList();
        return sameType.FirstOrDefault(sub => sub.Name == name) ?? (index < sameType.Count ? sameType[index] : null);
    }
}
