using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Mathematics;

namespace SDEngine.Editor.Tests;

/// <summary>Rect Transform のテスト用の部品（UI のエンティティと、値を入れたコンポーネント）。型情報はリポジトリの schema.json。</summary>
internal static class RectTransformFixture
{
    public static JsonNode Vec(float x, float y)
    {
        return new JsonArray(JsonValue.Create((double)x), JsonValue.Create((double)y));
    }

    /// <summary>型情報の既定値に、指定したフィールドを上書きしたコンポーネント。</summary>
    public static ComponentData Component(string typeName, params (string Field, JsonNode? Value)[] fields)
    {
        var data = ComponentData.CreateDefault(SampleScenes.LoadSchema(), typeName);
        foreach (var (field, value) in fields)
        {
            data.Set(field, value);
        }
        return data;
    }

    /// <summary>省いた値は既定値（アンカーと Pivot が (0.5, 0.5)、位置が (0, 0)、大きさが (100, 100)）。</summary>
    public static ComponentData Rect(
        Vector2? anchorMin = null, Vector2? anchorMax = null, Vector2? pivot = null, Vector2? anchoredPosition = null,
        Vector2? sizeDelta = null)
    {
        var half = new Vector2(0.5f, 0.5f);
        return Component(
            RectTransformView.TypeName, ("anchorMin", Vec(anchorMin ?? half)), ("anchorMax", Vec(anchorMax ?? half)),
            ("pivot", Vec(pivot ?? half)), ("anchoredPosition", Vec(anchoredPosition ?? Vector2.Zero)),
            ("sizeDelta", Vec(sizeDelta ?? new Vector2(100, 100))));
    }

    /// <summary>EntityInfo と Transform に、extra を足したエンティティを作る。</summary>
    public static EntityData AddUi(this SceneDocument scene, string name, EntityId? parent, params ComponentData[] extra)
    {
        var schema = SampleScenes.LoadSchema();
        return scene.CreateEntity(EntityId.NewId(), parent, int.MaxValue, [
            SampleScenes.Info(schema, name),
            ComponentData.CreateDefault(schema, "Transform"),
            .. extra,
        ]);
    }

    public static RectTransformValues RectValues(this SceneDocument scene, EntityId entity)
    {
        return new RectTransformView(scene.Find(entity)!.FindComponent(RectTransformView.TypeName)!).Values;
    }

    private static JsonNode Vec(Vector2 value)
    {
        return Vec(value.X, value.Y);
    }
}
