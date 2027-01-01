using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>作成メニューの項目が一緒に作る子。</summary>
/// <param name="Key">項目の中だけで使う名前。<see cref="EntityReference"/> が指す。項目の中で重ならないこと。</param>
public sealed record EntityPart(
    string Key, string Name, Func<SchemaDocument, IReadOnlyList<ComponentData>> Build, IReadOnlyList<EntityPart> Children);

/// <summary><paramref name="From"/> の部品の <paramref name="Component"/> の <paramref name="Field"/> に、<paramref name="To"/> のエンティティへの参照を入れる。項目自身の Key は <c>""</c>。</summary>
public sealed record EntityReference(string From, string Component, string Field, string To);

/// <summary>作成メニューの 1 項目が作るエンティティの型: 項目の識別子、作るエンティティの名前、コンポーネントの組を作る関数。</summary>
/// <param name="IsUi">UI の項目。注視点に置くと Z がずれて Canvas の板から離れるので、位置を入れない。</param>
/// <param name="NeedsCanvas">Canvas の子孫でないと描かれない項目。親の決め方は <see cref="EntityCreator"/>。</param>
/// <param name="Children">項目と一緒に作る子。null なら、項目のエンティティだけを作る。</param>
/// <param name="References">作ったエンティティどうしの参照。発番した ID は <see cref="EntityCreator"/> が入れる。</param>
public sealed record EntityTemplate(
    string Key, string Name, Func<SchemaDocument, IReadOnlyList<ComponentData>> Build, bool IsUi = false, bool NeedsCanvas = false,
    IReadOnlyList<EntityPart>? Children = null, IReadOnlyList<EntityReference>? References = null);

/// <summary>
/// 項目ごとの名前とコンポーネントの組。名前は Unity と同じ。値は型情報の既定値で、項目の種類を決めるフィールドだけを変える。
/// 3D Object は Transform、Mesh Filter（<c>mesh</c> に内蔵のメッシュ）、Mesh Renderer（<c>materials</c> に既定のマテリアル）の組で、
/// 内蔵アセット（<see cref="BuiltinAssets"/>）の固定の参照を指す。Cube と Sphere は、形の合う Collider も持つ。
/// 項目を足すときは、<see cref="All"/> に 1 行足す（メニューの並びは <see cref="CreateMenuViewModel"/>）。
/// </summary>
public static class EntityTemplates
{
    // 操作の部品の文字と印の色（リニア。sRGB の 50）。
    private const float Dark = 0.031896f;
    private static readonly Vector2 Zero = Vector2.Zero;
    private static readonly Vector2 One = Vector2.One;
    private static readonly Vector2 Half = new(0.5f, 0.5f);
    private const string HorizontalBar = "Scrollbar Horizontal";
    private const string VerticalBar = "Scrollbar Vertical";

    private static readonly IReadOnlyList<EntityTemplate> Templates =
    [
        new("CreateEmpty", "GameObject", schema => Basic(schema, "GameObject")),
        new("Cube", "Cube", schema => Primitive(schema, "Cube", BuiltinAssets.Cube, "BoxCollider")),
        new("Sphere", "Sphere", schema => Primitive(schema, "Sphere", BuiltinAssets.Sphere, "SphereCollider")),
        new("Plane", "Plane", schema => Primitive(schema, "Plane", BuiltinAssets.Plane, "MeshCollider")),
        new("DirectionalLight", "Directional Light", schema => Light(schema, "Directional Light", "Directional")),
        new("PointLight", "Point Light", schema => Light(schema, "Point Light", "Point")),
        new("SpotLight", "Spot Light", schema => Light(schema, "Spot Light", "Spot")),
        new("Camera", "Camera", schema => [.. Basic(schema, "Camera"), ComponentData.CreateDefault(schema, "Camera"), ComponentData.CreateDefault(schema, "AudioListener")]),
        new("AudioSource", "Audio Source", schema => [.. Basic(schema, "Audio Source"), ComponentData.CreateDefault(schema, "AudioSource")]),
        new("ParticleSystem", "Particle System", ParticleSystem),
        new("GlobalVolume", "Global Volume", schema => Volume(schema, "Global Volume", "Global", "Box")),
        new("BoxVolume", "Box Volume", schema => Volume(schema, "Box Volume", "Local", "Box")),
        new("SphereVolume", "Sphere Volume", schema => Volume(schema, "Sphere Volume", "Local", "Sphere")),
        new("Canvas", "Canvas", schema => [
            .. Ui(schema, "Canvas"), ComponentData.CreateDefault(schema, "Canvas"), ComponentData.CreateDefault(schema, "CanvasScaler"),
        ], IsUi: true),
        new("Image", "Image", schema => [.. Ui(schema, "Image"), ComponentData.CreateDefault(schema, "Image")], IsUi: true, NeedsCanvas: true),
        new("Text", "Text", Text, IsUi: true, NeedsCanvas: true),
        // 操作の部品の形と大きさは、Unity の既定の部品に合わせた。
        new("Button", "Button",
            schema => [.. Rect(schema, "Button", Half, Half, Zero, new(160, 30)), RoundedImage(schema, 1f), ComponentData.CreateDefault(schema, "Button")],
            IsUi: true, NeedsCanvas: true,
            Children: [Part("Text", schema => [.. Rect(schema, "Text", Zero, One, Zero, Zero), Label(schema, "Button", centered: true)])],
            References: [new("", "Button", "targetGraphic", "")]),
        new("Toggle", "Toggle",
            schema => [.. Rect(schema, "Toggle", Half, Half, Zero, new(160, 20)), Toggle(schema)],
            IsUi: true, NeedsCanvas: true,
            Children:
            [
                Part("Background", schema => [.. Rect(schema, "Background", new(0, 1), new(0, 1), new(10, -10), new(20, 20)), RoundedImage(schema, 1f)],
                    Part("Checkmark", schema => [.. Rect(schema, "Checkmark", Half, Half, Zero, new(12, 12)), RoundedImage(schema, Dark)])),
                Part("Label", schema => [.. Rect(schema, "Label", Zero, One, new(9, -0.5f), new(-28, -3)), Label(schema, "Toggle", centered: false)]),
            ],
            References: [new("", "Toggle", "targetGraphic", "Background"), new("", "Toggle", "graphic", "Checkmark")]),
        new("Slider", "Slider",
            schema => [.. Rect(schema, "Slider", Half, Half, Zero, new(160, 20)), ComponentData.CreateDefault(schema, "Slider")],
            IsUi: true, NeedsCanvas: true,
            Children:
            [
                Part("Background", schema => [.. Rect(schema, "Background", new(0, 0.25f), new(1, 0.75f), Zero, Zero), RoundedImage(schema, 0.2f)]),
                Part("Fill Area", schema => Rect(schema, "Fill Area", new(0, 0.25f), new(1, 0.75f), new(-5, 0), new(-20, 0)),
                    Part("Fill", schema => [.. Rect(schema, "Fill", Zero, One, Zero, new(10, 0)), RoundedImage(schema, 1f)])),
                Part("Handle Slide Area", schema => Rect(schema, "Handle Slide Area", Zero, One, Zero, new(-20, 0)),
                    Part("Handle", schema => [.. Rect(schema, "Handle", Zero, One, Zero, new(20, 0)), RoundedImage(schema, 1f)])),
            ],
            References: [new("", "Slider", "targetGraphic", "Handle"), new("", "Slider", "fillRect", "Fill"), new("", "Slider", "handleRect", "Handle")]),
        new("Scrollbar", "Scrollbar",
            schema => [.. Rect(schema, "Scrollbar", Half, Half, Zero, new(160, 20)), RoundedImage(schema, 1f), Scrollbar(schema, "LeftToRight")],
            IsUi: true, NeedsCanvas: true,
            Children: BarParts(""),
            References: BarReferences("")),
        // 棒はいつも出すので、Viewport を初めから棒の太さだけ狭くする。
        new("ScrollView", "Scroll View",
            schema => [.. Rect(schema, "Scroll View", Half, Half, Zero, new(200, 200)), RoundedImage(schema, 1f, 0.392f), ComponentData.CreateDefault(schema, "ScrollRect")],
            IsUi: true, NeedsCanvas: true,
            Children:
            [
                Part("Viewport", schema => [.. Rect(schema, "Viewport", Zero, One, Zero, new(-20, -20), new(0, 1)), ComponentData.CreateDefault(schema, "RectMask2D")],
                    Part("Content", schema => Rect(schema, "Content", new(0, 1), One, Zero, new(0, 300), new(0, 1)))),
                new(HorizontalBar, HorizontalBar,
                    schema => [.. Rect(schema, HorizontalBar, Zero, new(1, 0), Zero, new(-20, 20), Zero), RoundedImage(schema, 1f), Scrollbar(schema, "LeftToRight")],
                    BarParts(HorizontalBar)),
                new(VerticalBar, VerticalBar,
                    schema => [.. Rect(schema, VerticalBar, new(1, 0), One, Zero, new(20, -20), One), RoundedImage(schema, 1f), Scrollbar(schema, "BottomToTop")],
                    BarParts(VerticalBar)),
            ],
            References:
            [
                new("", "ScrollRect", "content", "Content"), new("", "ScrollRect", "viewport", "Viewport"),
                new("", "ScrollRect", "horizontalScrollbar", HorizontalBar), new("", "ScrollRect", "verticalScrollbar", VerticalBar),
                .. BarReferences(HorizontalBar), .. BarReferences(VerticalBar),
            ]),
        // 文字の枠の上下の余白は 3 ずつ。これより広げると、既定の大きさの文字の行が枠に入らず切れる。
        new("InputField", "Input Field",
            schema => [.. Rect(schema, "Input Field", Half, Half, Zero, new(160, 30)), RoundedImage(schema, 1f), ComponentData.CreateDefault(schema, "InputField")],
            IsUi: true, NeedsCanvas: true,
            Children:
            [
                Part("Placeholder", schema => [.. Rect(schema, "Placeholder", Zero, One, Zero, new(-20, -6)), InputLabel(schema, "Enter text...", 0.5f)]),
                Part("Text", schema => [.. Rect(schema, "Text", Zero, One, Zero, new(-20, -6)), InputLabel(schema, "", 1f)]),
            ],
            References:
            [
                new("", "InputField", "targetGraphic", ""), new("", "InputField", "textComponent", "Text"),
                new("", "InputField", "placeholder", "Placeholder"),
            ]),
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
            // Box と Sphere は、既定値が、内蔵のメッシュの大きさと同じ。
            var shape = ComponentData.CreateDefault(schema, collider);
            if (collider == "MeshCollider")
            {
                // Mesh Collider は、MeshFilter のメッシュを見ない。同じメッシュを入れる。
                shape.Set("mesh", mesh.ToJson());
            }
            components.Add(shape);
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

    // 粒は形のローカルの +Z へ出るので、X を -90 度回して上へ向ける。
    private static List<ComponentData> ParticleSystem(SchemaDocument schema)
    {
        var components = Basic(schema, "Particle System");
        new TransformView(components[^1]).LocalRotation = new Quaternion(-MathF.Sqrt(0.5f), 0, 0, MathF.Sqrt(0.5f));
        var renderer = ComponentData.CreateDefault(schema, "ParticleSystemRenderer");
        renderer.Set("material", BuiltinAssets.DefaultParticleMaterial.ToJson());
        components.Add(ComponentData.CreateDefault(schema, "ParticleSystem"));
        components.Add(renderer);
        return components;
    }

    private static List<ComponentData> Ui(SchemaDocument schema, string name)
    {
        return [.. Basic(schema, name), ComponentData.CreateDefault(schema, RectTransformView.TypeName)];
    }

    // 部品の Key は、エンティティの名前と同じにする（項目の中で名前は重ならない）。
    private static EntityPart Part(string name, Func<SchemaDocument, IReadOnlyList<ComponentData>> build, params EntityPart[] children)
    {
        return new EntityPart(name, name, build, children);
    }

    // 棒の子。1 つの項目に棒が 2 本あるので、Key に棒の Key（項目自身の棒は ""）を付けて分ける。
    private static EntityPart[] BarParts(string bar)
    {
        return
        [
            new(bar + "/Sliding Area", "Sliding Area", schema => Rect(schema, "Sliding Area", Zero, One, Zero, new(-20, -20)),
            [
                new(bar + "/Handle", "Handle", schema => [.. Rect(schema, "Handle", Zero, One, Zero, new(20, 20)), RoundedImage(schema, 1f)], []),
            ]),
        ];
    }

    private static EntityReference[] BarReferences(string bar)
    {
        return [new(bar, "Scrollbar", "targetGraphic", bar + "/Handle"), new(bar, "Scrollbar", "handleRect", bar + "/Handle")];
    }

    private static ComponentData Scrollbar(SchemaDocument schema, string direction)
    {
        var scrollbar = ComponentData.CreateDefault(schema, "Scrollbar");
        scrollbar.Set("direction", JsonValue.Create(direction));
        return scrollbar;
    }

    private static List<ComponentData> Rect(
        SchemaDocument schema, string name, Vector2 anchorMin, Vector2 anchorMax, Vector2 position, Vector2 size, Vector2? pivot = null)
    {
        var components = Ui(schema, name);
        var rect = components[^1];
        rect.Set(RectTransformView.AnchorMinField, new JsonArray(anchorMin.X, anchorMin.Y));
        rect.Set(RectTransformView.AnchorMaxField, new JsonArray(anchorMax.X, anchorMax.Y));
        rect.Set(RectTransformView.AnchoredPositionField, new JsonArray(position.X, position.Y));
        rect.Set(RectTransformView.SizeDeltaField, new JsonArray(size.X, size.Y));
        if (pivot is { } value)
        {
            rect.Set(RectTransformView.PivotField, new JsonArray(value.X, value.Y));
        }
        return components;
    }

    // 既定の画像（角の丸い四角）を Sliced で描く Image。境界を角の半径に合わせるので、小さな四角では円に見える。
    private static ComponentData RoundedImage(SchemaDocument schema, float gray, float alpha = 1f)
    {
        var image = ComponentData.CreateDefault(schema, "Image");
        image.Set("sprite", BuiltinAssets.RoundedRect.ToJson());
        image.Set("color", new JsonArray(gray, gray, gray, alpha));
        image.Set("type", JsonValue.Create("Sliced"));
        foreach (var border in new[] { "borderLeft", "borderBottom", "borderRight", "borderTop" })
        {
            image.Set(border, JsonValue.Create(10f));
        }
        return image;
    }

    private static ComponentData Label(SchemaDocument schema, string content, bool centered)
    {
        var text = ComponentData.CreateDefault(schema, "Text");
        text.Set("text", JsonValue.Create(content));
        text.Set("color", new JsonArray(Dark, Dark, Dark, 1f));
        if (centered)
        {
            text.Set("horizontalAlignment", JsonValue.Create("Center"));
            text.Set("verticalAlignment", JsonValue.Create("Middle"));
        }
        return text;
    }

    private static ComponentData InputLabel(SchemaDocument schema, string content, float alpha)
    {
        var text = Label(schema, content, centered: false);
        text.Set("color", new JsonArray(Dark, Dark, Dark, alpha));
        text.Set("verticalAlignment", JsonValue.Create("Middle"));
        return text;
    }

    private static ComponentData Toggle(SchemaDocument schema)
    {
        var toggle = ComponentData.CreateDefault(schema, "Toggle");
        toggle.Set("isOn", JsonValue.Create(true));
        return toggle;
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
