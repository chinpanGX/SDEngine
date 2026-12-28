using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Scripts;

namespace SDEngine.Editor.Tests;

/// <summary>
/// シーンのファイルのテスト用の型情報と見本のシーン。
/// C++ の SceneLoaderTests が同じ GUID と値を前提にするので、変えるときは両方を直す。
/// </summary>
internal static class SampleScenes
{
    public static readonly EntityId RootId = EntityId.Parse("0123456789abcdef0123456789abcdef");
    public static readonly EntityId ChildId = EntityId.Parse("11111111111111112222222222222222");
    public static readonly EntityId GrandchildId = EntityId.Parse("aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb");

    /// <summary>
    /// Time Of Day の型情報。Time Of Day は、プロジェクトのスクリプト（Assets/Scripts/TimeOfDay.cpp）の型。エディタは、
    /// スクリプトをビルドして書いた型情報から読む。単体テストはビルドしないので、同じ内容をここに持つ。
    /// </summary>
    public const string TimeOfDayComponentJson = """
            {
              "category": "Rendering", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "TimeOfDay",
              "fields": [
                { "default": 0.5, "ftype": "float", "meta": { "range": [0.0, 1.0] }, "name": "time" },
                { "default": 120.0, "ftype": "float", "meta": { "min": 1.0, "unit": "sec" }, "name": "dayLength" },
                { "default": null, "ftype": "ref", "meta": {}, "name": "sunSource",
                  "ref": { "kind": "entity", "requires": ["Light"] } },
                { "default": 35.0, "ftype": "float", "meta": { "range": [0.0, 89.0], "unit": "deg" }, "name": "orbitTilt" }
              ]
            }
            """;

    private const string TimeOfDayHeaderPath = "Assets/Scripts/TimeOfDay.h";

    // TimeOfDayHeaderPath はプロジェクトの根からのパス。リポジトリから読むときは、デモのプロジェクトの根を足す。
    private static readonly string s_demoRoot = Path.Combine(RepoFile.Root, "Samples", "Demo");

    /// <summary>
    /// Time Of Day の型の名前と、リポジトリの TimeOfDay.h の GUID の表。テストのシーンは、Time Of Day をこの GUID
    /// （m_Script）で指す。GUID は .meta から読むので、.meta とシーンが食い違うと、シーンを読むテストが失敗する。
    /// </summary>
    public static ScriptTypeMap TimeOfDayScripts()
    {
        var meta = File.ReadAllText(Path.Combine(s_demoRoot, TimeOfDayHeaderPath + ".meta"));
        var guid = System.Text.RegularExpressions.Regex.Match(meta, @"^guid: (\w+)", System.Text.RegularExpressions.RegexOptions.Multiline).Groups[1].Value;
        return new ScriptTypeMap([new(TimeOfDayHeaderPath, SDEngine.Editor.Core.Assets.AssetGuid.Parse(guid))]);
    }

    /// <summary>
    /// Clip Key Input の型情報。Time Of Day と同じく、プロジェクトのスクリプト（Assets/Scripts/ClipKeyInput.cpp）の型。
    /// </summary>
    public const string ClipKeyInputComponentJson = """
            {
              "category": "Animation", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "ClipKeyInput",
              "fields": []
            }
            """;

    /// <summary>
    /// Orbit Camera の型情報。Time Of Day と同じく、プロジェクトのスクリプト（Assets/Scripts/OrbitCamera.cpp）の型。
    /// </summary>
    public const string OrbitCameraComponentJson = """
            {
              "category": "Camera", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "OrbitCamera",
              "fields": [
                { "default": null, "ftype": "ref", "meta": {}, "name": "target",
                  "ref": { "kind": "entity", "requires": ["Transform"] } }
              ]
            }
            """;

    /// <summary>
    /// プロジェクトのスクリプトの型情報（Library/ScriptAssemblies/schema.json）を、Time Of Day だけを入れて書く。
    /// 型を宣言する .h と .meta も、リポジトリから写す（シーンが .h の GUID で型を指すため）。
    /// スクリプトをビルドしたあとのプロジェクトと同じ状態にする。
    /// </summary>
    public static void WriteTimeOfDayScriptSchema(string projectDir)
    {
        foreach (var file in new[] { TimeOfDayHeaderPath, TimeOfDayHeaderPath + ".meta" })
        {
            var target = Path.Combine(projectDir, file);
            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            File.Copy(Path.Combine(s_demoRoot, file), target, overwrite: true);
        }
        var path = SchemaDocument.ProjectSchemaPath(projectDir);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        var root = new JsonObject
        {
            ["schemaHash"] = "0000000000000000",
            ["components"] = new JsonArray(JsonNode.Parse(TimeOfDayComponentJson)),
            ["enums"] = new JsonArray(),
            ["structs"] = new JsonArray(),
            ["volumeOverrides"] = new JsonArray(),
        };
        File.WriteAllText(path, root.ToJsonString());
    }

    /// <summary>
    /// リポジトリの schema.json に、C++ のテストの exe だけが登録するコンポーネント（TestLamp）を足した型情報。
    /// 見本のシーンに、Transform と EntityInfo 以外の 114 のコンポーネントを入れるため。
    /// </summary>
    public static SchemaDocument LoadSchema()
    {
        var root = JsonNode.Parse(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"))!.AsObject();
        root["components"]!.AsArray().Add(JsonNode.Parse("""
            {
              "category": "Test", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "TestLamp",
              "fields": [
                { "default": "On", "enum": "TestMode", "ftype": "enum", "meta": {}, "name": "mode" },
                { "default": 1.5, "ftype": "float", "meta": {}, "name": "intensity" },
                { "default": 3, "ftype": "int", "meta": {}, "name": "count" },
                { "default": 30.0, "ftype": "float", "meta": {}, "name": "spotAngle" }
              ]
            }
            """));
        root["components"]!.AsArray().Add(JsonNode.Parse("""
            {
              "category": "Test", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "TestFragile",
              "fields": [
                { "default": 0, "ftype": "int", "meta": {}, "name": "value" }
              ]
            }
            """));
        root["components"]!.AsArray().Add(JsonNode.Parse(ParticleValuesComponentJson));
        // 同じ名前の構造体が schema.json にあれば、足さない（2 つあると読めない）。形と順は、C++ の SchemaWriter が書くものと同じ。
        var structs = root["structs"]!.AsArray();
        foreach (var info in JsonNode.Parse(ParticleValuesStructsJson)!.AsArray())
        {
            if (structs.All(existing => existing!["name"]!.GetValue<string>() != info!["name"]!.GetValue<string>()))
            {
                structs.Add(info!.DeepClone());
            }
        }
        root["enums"]!.AsArray().Add(JsonNode.Parse("""
            { "name": "TestMode", "values": [ { "name": "Off", "value": 0 }, { "name": "On", "value": 1 } ] }
            """));
        // Time Of Day と Clip Key Input と Orbit Camera は、プロジェクトのスクリプトの型として足す（組み込みの型として足すと、m_Script で書かれない）。
        var scripts = new JsonObject
        {
            ["schemaHash"] = "0000000000000000",
            ["components"] = new JsonArray(JsonNode.Parse(TimeOfDayComponentJson), JsonNode.Parse(ClipKeyInputComponentJson),
                JsonNode.Parse(OrbitCameraComponentJson)),
            ["enums"] = new JsonArray(),
        };
        return SchemaDocument.Parse(root.ToJsonString()).MergedWith(SchemaDocument.Parse(scripts.ToJsonString()));
    }

    private const string EmptyCurveJson = """{ "keys": [], "preInfinity": 2, "postInfinity": 2 }""";
    private const string EmptyGradientJson = """{ "mode": "Blend", "colorKeys": [], "alphaKeys": [] }""";

    private const string MinMaxCurveDefaultJson =
        $$"""{ "minMaxState": "Constant", "scalar": 0.0, "minScalar": 0.0, "maxCurve": {{EmptyCurveJson}}, "minCurve": {{EmptyCurveJson}} }""";

    private const string MinMaxGradientDefaultJson =
        $$"""{ "minMaxState": "Color", "maxColor": [1.0, 1.0, 1.0, 1.0], "minColor": [1.0, 1.0, 1.0, 1.0], "maxGradient": {{EmptyGradientJson}}, "minGradient": {{EmptyGradientJson}} }""";

    /// <summary>C++ のテストの exe だけが登録する TestParticleValues の型情報（Tests/Runtime.Tests/Scene/TestComponents.cpp と同じ）。</summary>
    private const string ParticleValuesComponentJson = $$"""
            {
              "category": "Test", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "TestParticleValues",
              "fields": [
                { "default": {{EmptyCurveJson}}, "ftype": "curve", "meta": {}, "name": "fade" },
                { "default": {{EmptyGradientJson}}, "ftype": "gradient", "meta": {}, "name": "ramp" },
                { "default": { "minMaxState": "Constant", "scalar": 5.0, "minScalar": 0.0, "maxCurve": {{EmptyCurveJson}}, "minCurve": {{EmptyCurveJson}} },
                  "ftype": "struct", "meta": {}, "name": "amount", "struct": "MinMaxCurve" },
                { "default": {{MinMaxGradientDefaultJson}}, "ftype": "struct", "meta": {}, "name": "tint", "struct": "MinMaxGradient" },
                { "default": [], "ftype": "list", "meta": {}, "name": "amounts",
                  "element": { "default": {{MinMaxCurveDefaultJson}}, "ftype": "struct", "meta": {}, "name": "", "struct": "MinMaxCurve" } }
              ]
            }
            """;

    private const string ParticleValuesStructsJson = $$"""
            [
              { "name": "MinMaxCurve", "fields": [
                { "default": "Constant", "enum": "MinMaxCurveMode", "ftype": "enum", "meta": {}, "name": "minMaxState" },
                { "default": 0.0, "ftype": "float", "meta": {}, "name": "scalar" },
                { "default": 0.0, "ftype": "float", "meta": {}, "name": "minScalar" },
                { "default": {{EmptyCurveJson}}, "ftype": "curve", "meta": {}, "name": "maxCurve" },
                { "default": {{EmptyCurveJson}}, "ftype": "curve", "meta": {}, "name": "minCurve" } ] },
              { "name": "MinMaxGradient", "fields": [
                { "default": "Color", "enum": "MinMaxGradientMode", "ftype": "enum", "meta": {}, "name": "minMaxState" },
                { "default": [1.0, 1.0, 1.0, 1.0], "ftype": "color", "meta": {}, "name": "maxColor" },
                { "default": [1.0, 1.0, 1.0, 1.0], "ftype": "color", "meta": {}, "name": "minColor" },
                { "default": {{EmptyGradientJson}}, "ftype": "gradient", "meta": {}, "name": "maxGradient" },
                { "default": {{EmptyGradientJson}}, "ftype": "gradient", "meta": {}, "name": "minGradient" } ] }
            ]
            """;

    public const string ParticleValuesType = "TestParticleValues";
    public static readonly EntityId ParticleValuesId = EntityId.Parse("c3c3c3c3c3c3c3c3c3c3c3c3c3c3c301");
    public static readonly EntityId ParticleDefaultsId = EntityId.Parse("c3c3c3c3c3c3c3c3c3c3c3c3c3c3c302");

    /// <summary>C++ と共有する、曲線と色の変化の見本のファイル（Tests/Data/Particles）。</summary>
    public static string ParticleDataPath(string name)
    {
        return Path.Combine(RepoFile.Root, "Tests", "Data", "Particles", name);
    }

    public static JsonObject CurveJson(int preInfinity, int postInfinity, params (double Time, double Value, double In, double Out)[] keys)
    {
        return new JsonObject
        {
            ["keys"] = new JsonArray([.. keys.Select(key => (JsonNode)new JsonObject
            {
                ["time"] = key.Time, ["value"] = key.Value, ["inSlope"] = key.In, ["outSlope"] = key.Out,
            })]),
            ["preInfinity"] = preInfinity,
            ["postInfinity"] = postInfinity,
        };
    }

    /// <summary>点の時間は、ファイルの刻みに丸めて持つ（保存と読み込みの往復で変わらないようにするため）。</summary>
    public static JsonNode GradientJson(
        GradientMode mode, (double Time, double R, double G, double B)[] colors, (double Time, double Alpha)[] alphas)
    {
        return new GradientData(
            [.. colors.Select(key => new GradientColorKey(GradientData.SnapTime(key.Time), key.R, key.G, key.B))],
            [.. alphas.Select(key => new GradientAlphaKey(GradientData.SnapTime(key.Time), key.Alpha))],
            mode).ToJson();
    }

    public static JsonObject MinMaxCurveJson(string state, double scalar, double minScalar = 0, JsonNode? maxCurve = null, JsonNode? minCurve = null)
    {
        return new JsonObject
        {
            ["minMaxState"] = state,
            ["scalar"] = scalar,
            ["minScalar"] = minScalar,
            ["maxCurve"] = maxCurve ?? CurveJson(2, 2),
            ["minCurve"] = minCurve ?? CurveJson(2, 2),
        };
    }

    /// <summary>
    /// 曲線、色の変化、値の決め方、色の決め方を持つ 2 つのエンティティ。Tests/Data/Particles/minmax_component.scene と同じ内容。
    /// C++ の ComponentYamlValuesTests が同じ値を前提にするので、変えるときは両方を直す。
    /// </summary>
    public static SceneDocument ParticleValues(SchemaDocument schema, Action<ComponentData>? edit = null)
    {
        var values = ComponentData.CreateDefault(schema, ParticleValuesType);
        values.Set("fade", CurveJson(4, 8, (0, 0.25, 0, 1), (0.5, 1, 1, -1), (1, 0, 0, 0)));
        values.Set("ramp", GradientJson(GradientMode.Fixed, [(0, 1, 0, 0), (0.25, 0, 0.5, 0), (1, 0, 0, 2)], [(0, 0.5)]));
        values.Set("amount", MinMaxCurveJson("TwoCurves", 4, 1, CurveJson(2, 2, (0, 0, 1, 1), (1, 1, 1, 1)), CurveJson(2, 2, (0, 1, 0, 0))));
        values.Set("tint", new JsonObject
        {
            ["minMaxState"] = "TwoGradients",
            ["maxColor"] = new JsonArray(0.25, 0.5, 0.75, 0.5),
            ["minColor"] = new JsonArray(1.0, 0.0, 0.0, 1.0),
            ["maxGradient"] = GradientJson(GradientMode.Blend, [(0, 1, 1, 1), (1, 1, 0, 0)], [(0, 1), (1, 0)]),
            ["minGradient"] = GradientJson(
                GradientMode.Fixed,
                [.. Enumerable.Range(0, 8).Select(index => (index / 7.0, index / 8.0, 0.0, 0.0))],
                [(0, 1), (0.5, 0.25), (1, 0)]),
        });
        values.Set("amounts", new JsonArray(MinMaxCurveJson("Constant", 30), MinMaxCurveJson("TwoConstants", 3, 1)));
        edit?.Invoke(values);

        var scene = new SceneDocument();
        scene.CreateEntity(ParticleValuesId, null, 0, [
            Info(schema, "Values"),
            Transform(schema, [0, 0, 0], [0, 0, 0, 1], [1, 1, 1]),
            values,
        ]);
        scene.CreateEntity(ParticleDefaultsId, null, 1, [
            Info(schema, "Defaults"),
            Transform(schema, [0, 0, 0], [0, 0, 0, 1], [1, 1, 1]),
            ComponentData.CreateDefault(schema, ParticleValuesType),
        ]);
        return scene;
    }

    /// <summary>根 → 子 → 孫の 3 段。Tests/Scenes/ecs06_three_levels.scene と同じ内容。</summary>
    public static SceneDocument ThreeLevelHierarchy(SchemaDocument schema)
    {
        var scene = new SceneDocument();
        scene.CreateEntity(RootId, null, 0, [
            Info(schema, "Root", isStatic: true),
            Transform(schema, [1, 2, 3], [0, 0, 0, 1], [1, 1, 1]),
        ]);

        var lamp = ComponentData.CreateDefault(schema, "TestLamp");
        lamp.Set("intensity", JsonValue.Create(2.5));
        lamp.Set("spotAngle", JsonValue.Create(45.0));
        scene.CreateEntity(ChildId, RootId, 0, [
            Info(schema, "Child"),
            Transform(schema, [0.5f, 0, -1.25f], [0, 0, 0, 1], [2, 2, 2]),
            lamp,
        ]);

        var grandchildInfo = Info(schema, "Grandchild");
        var view = new EntityInfoView(grandchildInfo) { IsActive = false, Layer = 5, Tag = "Player" };
        _ = view;
        scene.CreateEntity(GrandchildId, ChildId, 0, [
            grandchildInfo,
            Transform(schema, [0, 0.1f, 0], [0, 0.70710677f, 0, 0.70710677f], [1, 1, 1]),
        ]);
        return scene;
    }

    public static readonly EntityId LightId = EntityId.Parse("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a101");
    public static readonly EntityId CameraId = EntityId.Parse("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a102");
    public static readonly EntityId CubeId = EntityId.Parse("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a103");

    /// <summary>
    /// UI テストの見本のシーン。Tests/Scenes/inspector_basic.scene と同じ内容: Directional Light（Transform、Light）、
    /// Camera（Transform、Camera）、Cube（Transform、Mesh Filter、Mesh Renderer）の 3 つ。Mesh Filter の mesh と
    /// Mesh Renderer の materials は無参照（空）。
    /// </summary>
    public static SceneDocument InspectorBasic(SchemaDocument schema)
    {
        var scene = new SceneDocument();

        var light = ComponentData.CreateDefault(schema, "Light");
        light.Set("color", new JsonArray(new[] { 1.0f, 0.957f, 0.898f, 1.0f }.Select(value => (JsonNode?)JsonValue.Create((double)value)).ToArray()));
        light.Set("intensity", JsonValue.Create(100000.0));
        light.Set("shadowType", JsonValue.Create("SoftShadows"));
        scene.CreateEntity(LightId, null, 0, [
            Info(schema, "Directional Light"),
            Transform(schema, [0, 3, 0], Euler(50, -30, 0), [1, 1, 1]),
            light,
        ]);

        scene.CreateEntity(CameraId, null, 1, [
            Info(schema, "Camera"),
            Transform(schema, [0, 1, -10], [0, 0, 0, 1], [1, 1, 1]),
            ComponentData.CreateDefault(schema, "Camera"),
        ]);

        scene.CreateEntity(CubeId, null, 2, [
            Info(schema, "Cube"),
            Transform(schema, [0, 0, 0], [0, 0, 0, 1], [1, 1, 1]),
            ComponentData.CreateDefault(schema, "MeshFilter"),
            ComponentData.CreateDefault(schema, "MeshRenderer"),
        ]);
        return scene;
    }

    /// <summary>
    /// <see cref="InspectorBasic"/> の、Cube の Materials に内蔵の既定の Material を 1 つ足したもの。Tests/Scenes/inspector_basic.scene と同じ内容
    /// （Inspector の Materials の行の UI テストの見本）。ダイジェストのテストは、Materials が空の <see cref="InspectorBasic"/> を使う。
    /// </summary>
    public static SceneDocument InspectorBasicWithMaterial(SchemaDocument schema)
    {
        var scene = InspectorBasic(schema);
        scene.SetFields(CubeId, "MeshRenderer", [("materials", new JsonArray(BuiltinAssets.DefaultMaterial.ToJson()))]);
        return scene;
    }

    public static readonly EntityId SunId = EntityId.Parse("b2b2b2b2b2b2b2b2b2b2b2b2b2b2b201");
    public static readonly EntityId ClockId = EntityId.Parse("b2b2b2b2b2b2b2b2b2b2b2b2b2b2b202");

    /// <summary>
    /// Time Of Day の見本のシーン。Tests/Scenes/time_of_day_basic.scene と同じ内容: Directional Light（Transform、Light）と、
    /// すべての欄を変えた Time Of Day を付けたエンティティ（Sun Source は Light）。
    /// </summary>
    public static SceneDocument TimeOfDayBasic(SchemaDocument schema)
    {
        var timeOfDay = ComponentData.CreateDefault(schema, "TimeOfDay");
        timeOfDay.Set("time", JsonValue.Create(0.8125));
        timeOfDay.Set("dayLength", JsonValue.Create(37.5));
        timeOfDay.Set("sunSource", new JsonObject { ["entity"] = SunId.ToString() });
        timeOfDay.Set("orbitTilt", JsonValue.Create(12.25));
        return TimeOfDayWith(schema, timeOfDay);
    }

    /// <summary><see cref="TimeOfDayBasic"/> の、Time Of Day を指定したものに替えたシーン。</summary>
    public static SceneDocument TimeOfDayWith(SchemaDocument schema, ComponentData timeOfDay)
    {
        var scene = new SceneDocument();
        scene.CreateEntity(SunId, null, 0, [
            Info(schema, "Directional Light"),
            Transform(schema, [0, 3, 0], Euler(50, -30, 0), [1, 1, 1]),
            ComponentData.CreateDefault(schema, "Light"),
        ]);
        scene.CreateEntity(ClockId, null, 1, [
            Info(schema, "Time Of Day"),
            Transform(schema, [0, 0, 0], [0, 0, 0, 1], [1, 1, 1]),
            timeOfDay,
        ]);
        return scene;
    }

    public static readonly EntityId PointLightId = EntityId.Parse("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a111");
    public static readonly EntityId SpotLightId = EntityId.Parse("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a112");

    /// <summary>
    /// UI テスト（Point / Spot の行）の見本のシーン。Tests/Scenes/inspector_lights.scene と同じ内容:
    /// Point Light と Spot Light の 2 つ（Transform、Light）。Type 以外の Light の値は既定。
    /// </summary>
    public static SceneDocument InspectorLights(SchemaDocument schema)
    {
        var scene = new SceneDocument();

        var point = ComponentData.CreateDefault(schema, "Light");
        point.Set("type", JsonValue.Create("Point"));
        scene.CreateEntity(PointLightId, null, 0, [
            Info(schema, "Point Light"),
            Transform(schema, [0, 2, 0], [0, 0, 0, 1], [1, 1, 1]),
            point,
        ]);

        var spot = ComponentData.CreateDefault(schema, "Light");
        spot.Set("type", JsonValue.Create("Spot"));
        scene.CreateEntity(SpotLightId, null, 1, [
            Info(schema, "Spot Light"),
            Transform(schema, [2, 2, 0], [0, 0, 0, 1], [1, 1, 1]),
            spot,
        ]);
        return scene;
    }

    private static float[] Euler(float x, float y, float z)
    {
        var q = Core.Mathematics.EulerAngles.ToQuaternion(new System.Numerics.Vector3(x, y, z));
        return [q.X, q.Y, q.Z, q.W];
    }

    /// <summary>
    /// Transform 以外を、型名の逆順（TestLamp、TestFragile）で持つ 1 つのエンティティ。
    /// Tests/Scenes/ecs06_component_order.scene と同じ内容。
    /// </summary>
    public static SceneDocument ReversedComponentOrder(SchemaDocument schema)
    {
        var scene = new SceneDocument();
        var fragile = ComponentData.CreateDefault(schema, "TestFragile");
        fragile.Set("value", JsonValue.Create(7));
        scene.CreateEntity(RootId, null, 0, [
            Info(schema, "Root"),
            Transform(schema, [0, 0, 0], [0, 0, 0, 1], [1, 1, 1]),
            ComponentData.CreateDefault(schema, "TestLamp"),
            fragile,
        ]);
        return scene;
    }

    public static ComponentData Info(SchemaDocument schema, string name, bool isStatic = false)
    {
        var info = ComponentData.CreateDefault(schema, "EntityInfo");
        var view = new EntityInfoView(info) { Name = name, IsStatic = isStatic };
        _ = view;
        return info;
    }

    public static ComponentData Transform(SchemaDocument schema, float[] position, float[] rotation, float[] scale)
    {
        var transform = ComponentData.CreateDefault(schema, "Transform");
        transform.Set("localPosition", new JsonArray(position.Select(value => (JsonNode?)JsonValue.Create((double)value)).ToArray()));
        transform.Set("localRotation", new JsonArray(rotation.Select(value => (JsonNode?)JsonValue.Create((double)value)).ToArray()));
        transform.Set("localScale", new JsonArray(scale.Select(value => (JsonNode?)JsonValue.Create((double)value)).ToArray()));
        return transform;
    }
}
