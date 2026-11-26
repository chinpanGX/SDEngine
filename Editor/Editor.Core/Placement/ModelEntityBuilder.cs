using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Placement;

/// <summary>
/// モデルのノード構成（<c>QueryNodeTree</c> の答え）から、エンティティの階層まるごとを 1 回の Undo で作る（FR-PLC-02、FR-PRJ-02）。
/// Scene View へのドロップ（<see cref="ModelDropPlacer"/>）と Hierarchy へのドロップ（<c>HierarchyDropHandler</c>）が使う。
/// ルートが複数あるモデルは、モデル名の空のエンティティの下に並べる。作ったら、ルートを選ぶ。
/// サブアセットの fileID は、モデルの <c>.meta</c> の表から、種類と名前で引く（無ければ、同じ種類の中の同じ番号）。UI スレッドで使う。
/// </summary>
public sealed class ModelEntityBuilder
{
    private static readonly string[] s_modelExtensions = [".gltf", ".glb", ".fbx", ".vrm"];

    private readonly SceneDocument _document;
    private readonly SelectionService _selection;
    private readonly UndoStack _undo;
    private readonly SchemaDocument _schema;
    private readonly Func<string, IReadOnlyList<MetaSubAsset>> _subAssets;
    private readonly Action<string> _warn;

    /// <param name="subAssets">パスの <c>.meta</c> のサブアセットの表。</param>
    /// <param name="warn">置けなかった理由など（Console に出す）。</param>
    public ModelEntityBuilder(
        SceneDocument document,
        SelectionService selection,
        UndoStack undo,
        SchemaDocument schema,
        Func<string, IReadOnlyList<MetaSubAsset>> subAssets,
        Action<string> warn)
    {
        _document = document;
        _selection = selection;
        _undo = undo;
        _schema = schema;
        _subAssets = subAssets;
        _warn = warn;
    }

    /// <summary>パスがモデル（glTF、FBX、VRM）か。</summary>
    public static bool IsModelPath(string? path)
    {
        return path is not null && s_modelExtensions.Contains(Path.GetExtension(path), StringComparer.OrdinalIgnoreCase);
    }

    /// <summary>階層を作って、ルートを選ぶ。ルートのエンティティの ID。作らなかったら null。</summary>
    /// <param name="parent">階層のいちばん上の親。null なら最上位。</param>
    /// <param name="position">
    /// ルート（ルートが複数のときは、まとめの空のエンティティ）の位置。null なら、モデルのルートの値のまま（まとめの空のエンティティは原点）。
    /// </param>
    public EntityId? Create(string guid, string path, QueryNodeTreeResult tree, EntityId? parent, Vector3? position)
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
        var skins = (tree.Skins as JsonArray ?? []).OfType<JsonObject>().ToList();

        var ids = nodes.Select(_ => EntityId.NewId()).ToList();
        var children = nodes.Select(_ => new List<int>()).ToList();
        var roots = new List<int>();
        for (var i = 0; i < nodes.Count; i++)
        {
            var nodeParent = (int?)nodes[i]["parent"] ?? -1;
            if (nodeParent >= 0 && nodeParent < nodes.Count && nodeParent != i)
            {
                children[nodeParent].Add(i);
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
            new TransformView(components[1]).LocalPosition = position ?? Vector3.Zero;
            commands.Add(new CreateEntityCommand(_document, rootId, parent, name, components));
        }

        // 階層のいちばん上のノード（ルートが 1 つのときのそのルート）だけ、位置を指定の値にする。
        void Visit(int index, EntityId? nodeParent, bool isTop)
        {
            var node = nodes[index];
            var nodeName = (string?)node["name"] is { Length: > 0 } text ? text : name;
            var components = Basic(nodeName);
            var transform = new TransformView(components[1]);
            transform.LocalPosition = isTop && container is null && position is { } given
                ? given
                : ViewCameraState.ReadVector3(node["translation"]) ?? Vector3.Zero;
            transform.LocalRotation = ViewCameraState.ReadQuaternion(node["rotation"]) ?? Quaternion.Identity;
            transform.LocalScale = ViewCameraState.ReadVector3(node["scale"]) ?? Vector3.One;
            AddMesh(components, guid, node, meshes, materials, subs, skins, ids);
            if (skins.Count > 0)
            {
                // skin を持つモデルは、全ノードに元のノードの番号を残す（読み込み直しで、ボーンを結び直す手がかり。FR-TOON-05）。
                var reference = ComponentData.CreateDefault(_schema, "VrmNodeReference");
                reference.Set("vrm", new AssetRef(guid, 0).ToJson());
                reference.Set("nodeIndex", index);
                components.Add(reference);
            }
            commands.Add(new CreateEntityCommand(_document, ids[index], nodeParent, nodeName, components));
            foreach (var child in children[index])
            {
                Visit(child, ids[index], false);
            }
        }

        foreach (var root in roots)
        {
            Visit(root, container ?? parent, true);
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
        List<ComponentData> components, string guid, JsonObject node, List<JsonObject> meshes, List<JsonObject> materials, IReadOnlyList<MetaSubAsset> subs,
        List<JsonObject> skins, List<EntityId> ids)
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
        var skinIndex = (int?)node["skin"] ?? -1;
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
        if (skinIndex >= 0 && skinIndex < skins.Count)
        {
            // skin を持つノードは、MeshFilter と MeshRenderer の代わりに SkinnedMeshRenderer（ボーンは、joints の並びのエンティティ）。
            var bones = new JsonArray();
            foreach (var joint in skins[skinIndex]["joints"] as JsonArray ?? [])
            {
                var jointIndex = (int?)joint ?? -1;
                bones.Add(jointIndex >= 0 && jointIndex < ids.Count
                    ? new JsonObject { ["entity"] = ids[jointIndex].ToString() }
                    : null);
            }
            var skinned = ComponentData.CreateDefault(_schema, "SkinnedMeshRenderer");
            skinned.Set("mesh", new AssetRef(guid, meshSub.FileId).ToJson());
            skinned.Set("materials", refs);
            skinned.Set("bones", bones);
            components.Add(skinned);
            return;
        }
        var filter = ComponentData.CreateDefault(_schema, "MeshFilter");
        filter.Set("mesh", new AssetRef(guid, meshSub.FileId).ToJson());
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
