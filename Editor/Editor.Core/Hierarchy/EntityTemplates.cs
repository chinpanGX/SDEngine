using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>作成メニューの 1 項目が作るエンティティの型: 項目の識別子、作るエンティティの名前、コンポーネントの組を作る関数。</summary>
/// <param name="IsUi">UI の項目。注視点に置くと Z がずれて Canvas の板から離れるので、位置を入れない。</param>
/// <param name="NeedsCanvas">Canvas の子孫でないと描かれない項目。親の決め方は <see cref="EntityCreator"/>。</param>
public sealed record EntityTemplate(
    string Key, string Name, Func<SchemaDocument, IReadOnlyList<ComponentData>> Build, bool IsUi = false, bool NeedsCanvas = false);

/// <summary>
/// 項目ごとの名前とコンポーネントの組。名前は Unity と同じ。値は型情報の既定値で、項目の種類を決めるフィールドだけを変える。
/// 3D Object は Transform、Mesh Filter（<c>mesh</c> に内蔵のメッシュ）、Mesh Renderer（<c>materials</c> に既定のマテリアル）の組で、
/// 内蔵アセット（<see cref="BuiltinAssets"/>）の固定の参照を指す。Cube と Sphere は、形の合う Collider も持つ。
/// 項目を足すときは、<see cref="All"/> に 1 行足す（メニューの並びは <see cref="CreateMenuViewModel"/>）。
/// </summary>
public static class EntityTemplates
{
    private static readonly IReadOnlyList<EntityTemplate> Templates =
    [
        new("CreateEmpty", "GameObject", schema => Basic(schema, "GameObject")),
        new("Cube", "Cube", schema => Primitive(schema, "Cube", BuiltinAssets.Cube, "BoxCollider")),
        new("Sphere", "Sphere", schema => Primitive(schema, "Sphere", BuiltinAssets.Sphere, "SphereCollider")),
        new("Plane", "Plane", schema => Primitive(schema, "Plane", BuiltinAssets.Plane)),
        new("DirectionalLight", "Directional Light", schema => Light(schema, "Directional Light", "Directional")),
        new("PointLight", "Point Light", schema => Light(schema, "Point Light", "Point")),
        new("SpotLight", "Spot Light", schema => Light(schema, "Spot Light", "Spot")),
        new("Camera", "Camera", schema => [.. Basic(schema, "Camera"), ComponentData.CreateDefault(schema, "Camera")]),
        new("GlobalVolume", "Global Volume", schema => Volume(schema, "Global Volume", "Global", "Box")),
        new("BoxVolume", "Box Volume", schema => Volume(schema, "Box Volume", "Local", "Box")),
        new("SphereVolume", "Sphere Volume", schema => Volume(schema, "Sphere Volume", "Local", "Sphere")),
        new("Canvas", "Canvas", schema => [
            .. Ui(schema, "Canvas"), ComponentData.CreateDefault(schema, "Canvas"), ComponentData.CreateDefault(schema, "CanvasScaler"),
        ], IsUi: true),
        new("Image", "Image", schema => [.. Ui(schema, "Image"), ComponentData.CreateDefault(schema, "Image")], IsUi: true, NeedsCanvas: true),
        new("Text", "Text", Text, IsUi: true, NeedsCanvas: true),
    ];

    public static IReadOnlyList<EntityTemplate> All => Templates;

    /// <exception cref="KeyNotFoundException">無い識別子。</exception>
    public static EntityTemplate Get(string key)
    {
        return Templates.FirstOrDefault(template => template.Key == key)
            ?? throw new KeyNotFoundException($"作成メニューに無い項目: {key}");
    }

    // 全部の項目に共通の EntityInfo（名前）と Transform（既定値）。
    private static List<ComponentData> Basic(SchemaDocument schema, string name)
    {
        var info = ComponentData.CreateDefault(schema, EntityInfoView.TypeName);
        new EntityInfoView(info).Name = name;
        return [info, ComponentData.CreateDefault(schema, TransformView.TypeName)];
    }

    private static List<ComponentData> Primitive(SchemaDocument schema, string name, AssetRef mesh, string? collider = null)
    {
        var components = Basic(schema, name);
        var filter = ComponentData.CreateDefault(schema, "MeshFilter");
        filter.Set("mesh", mesh.ToJson());
        var renderer = ComponentData.CreateDefault(schema, "MeshRenderer");
        renderer.Set("materials", new JsonArray(BuiltinAssets.DefaultMaterial.ToJson()));
        components.Add(filter);
        components.Add(renderer);
        if (collider is not null)
        {
            // 既定値が、内蔵のメッシュの大きさと同じ。
            components.Add(ComponentData.CreateDefault(schema, collider));
        }
        return components;
    }

    private static List<ComponentData> Light(SchemaDocument schema, string name, string type)
    {
        var components = Basic(schema, name);
        var light = ComponentData.CreateDefault(schema, "Light");
        light.Set("type", JsonValue.Create(type));
        components.Add(light);
        return components;
    }

    private static List<ComponentData> Volume(SchemaDocument schema, string name, string mode, string shape)
    {
        var components = Basic(schema, name);
        var volume = ComponentData.CreateDefault(schema, "Volume");
        volume.Set("mode", JsonValue.Create(mode));
        volume.Set("shape", JsonValue.Create(shape));
        components.Add(volume);
        return components;
    }

    private static List<ComponentData> Ui(SchemaDocument schema, string name)
    {
        return [.. Basic(schema, name), ComponentData.CreateDefault(schema, RectTransformView.TypeName)];
    }

    // 大きさと文字列は Unity と同じ。既定の空の文字列のままだと、作っても画面に何も出ない。
    private static List<ComponentData> Text(SchemaDocument schema)
    {
        var components = Ui(schema, "Text");
        components[^1].Set(RectTransformView.SizeDeltaField, new JsonArray(160f, 30f));
        var text = ComponentData.CreateDefault(schema, "Text");
        text.Set("text", JsonValue.Create("New Text"));
        components.Add(text);
        return components;
    }
}
