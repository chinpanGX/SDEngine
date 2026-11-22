using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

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
        root["enums"]!.AsArray().Add(JsonNode.Parse("""
            { "name": "TestMode", "values": [ { "name": "Off", "value": 0 }, { "name": "On", "value": 1 } ] }
            """));
        return SchemaDocument.Parse(root.ToJsonString());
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
