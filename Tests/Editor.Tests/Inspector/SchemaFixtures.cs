using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Tests;

/// <summary>
/// Inspector のテスト用の小さな型情報（schema.json と同じ形）。リポジトリの schema.json（EntityInfo、Transform）に、
/// 有効チェック（enabled）を持つ Light と Camera、マニュアルのページが無い型（DummyOverrideA）を足したもの。
/// </summary>
internal static class SchemaFixtures
{
    /// <summary>Light（enabled、type、color、intensity、shadowType）と、Camera（enabled、fieldOfView）を持つ型情報。</summary>
    public static SchemaDocument LightLike { get; } = Create();

    /// <summary><see cref="Component"/> が作る型情報の、コンポーネントの名前。</summary>
    public const string ComponentTypeName = "FixtureComponent";

    /// <summary>フィールドの並び（schema.json の fields の形の JSON 配列）を持つ、1 つのコンポーネントだけの型情報。enum は FixtureLightType と FixtureShadowType を持つ。</summary>
    public static SchemaDocument Component(string fieldsJson)
    {
        return SchemaDocument.Parse($$"""
            {
              "schemaHash": "fixture",
              "components": [ { "category": "Test", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "{{ComponentTypeName}}", "fields": {{fieldsJson}} } ],
              "enums": [
                { "name": "FixtureLightType", "values": [ { "name": "Directional", "value": 0 }, { "name": "Point", "value": 1 }, { "name": "Spot", "value": 2 } ] },
                { "name": "FixtureShadowType", "values": [ { "name": "None", "value": 0 }, { "name": "Soft", "value": 1 } ] }
              ]
            }
            """);
    }

    /// <summary>コンポーネントの並び（schema.json の components の形の JSON 配列）だけを持つ型情報。enum は持たない。</summary>
    public static SchemaDocument Components(string componentsJson)
    {
        return SchemaDocument.Parse($$"""
            { "schemaHash": "fixture", "components": {{componentsJson}}, "enums": [] }
            """);
    }

    /// <summary>値を 1 つも持たない <see cref="ComponentTypeName"/> のデータ（行は、型情報の既定値を見せる）。呼ぶたびに新しく作る。</summary>
    public static Core.Data.ComponentData EmptyData => new(ComponentTypeName);

    private static SchemaDocument Create()
    {
        var root = JsonNode.Parse(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"))!.AsObject();
        var components = root["components"]!.AsArray();
        // schema.json に本物の Light と Camera（FR-INS-05）が入ったので、このテスト用の小さな型に置き換える。
        foreach (var real in components.Where(component => component!["type"]!.GetValue<string>() is "Light" or "Camera").ToList())
        {
            components.Remove(real);
        }
        components.Add(JsonNode.Parse("""
            {
              "category": "Rendering", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "Light",
              "fields": [
                { "default": true, "ftype": "bool", "meta": {}, "name": "enabled" },
                { "default": "Directional", "enum": "FixtureLightType", "ftype": "enum", "meta": {}, "name": "type" },
                { "default": [1.0, 0.96, 0.9, 1.0], "ftype": "color", "meta": {}, "name": "color" },
                { "default": 1.0, "ftype": "float", "meta": {}, "name": "intensity" },
                { "default": "Soft", "enum": "FixtureShadowType", "ftype": "enum", "meta": {}, "name": "shadowType" }
              ]
            }
            """));
        components.Add(JsonNode.Parse("""
            {
              "category": "Rendering", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "Camera",
              "fields": [
                { "default": true, "ftype": "bool", "meta": {}, "name": "enabled" },
                { "default": 60.0, "ftype": "float", "meta": {}, "name": "fieldOfView" }
              ]
            }
            """));
        components.Add(JsonNode.Parse("""
            {
              "category": "Test", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "DummyOverrideA",
              "fields": [
                { "default": 1.0, "ftype": "float", "meta": {}, "name": "strength" }
              ]
            }
            """));
        var enums = root["enums"]!.AsArray();
        enums.Add(JsonNode.Parse("""
            { "name": "FixtureLightType", "values": [ { "name": "Directional", "value": 0 }, { "name": "Point", "value": 1 }, { "name": "Spot", "value": 2 } ] }
            """));
        enums.Add(JsonNode.Parse("""
            { "name": "FixtureShadowType", "values": [ { "name": "None", "value": 0 }, { "name": "Soft", "value": 1 } ] }
            """));
        return SchemaDocument.Parse(root.ToJsonString());
    }
}
