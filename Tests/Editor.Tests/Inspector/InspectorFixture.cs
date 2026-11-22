using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests;

/// <summary>Inspector のテスト用の部品（シーン、選択、Undo の履歴、型情報）。</summary>
internal static class InspectorFixture
{
    /// <summary>型情報はリポジトリの schema.json（EntityInfo と Transform を持つ）。</summary>
    public static (SceneDocument Scene, SelectionService Selection, UndoStack Undo, SchemaDocument Schema) Create()
    {
        var schema = SampleScenes.LoadSchema();
        return (new SceneDocument(), new SelectionService(), new UndoStack(), schema);
    }

    /// <summary>EntityInfo（名前を name にしたもの）と Transform を持つエンティティを、根に足す。</summary>
    public static EntityData CreateEntity(this SceneDocument scene, string name)
    {
        var schema = SampleScenes.LoadSchema();
        return scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, [
            SampleScenes.Info(schema, name),
            ComponentData.CreateDefault(schema, "Transform"),
        ]);
    }

    public static EntityInfoView GetEntityInfo(this SceneDocument scene, EntityData entity)
    {
        return new EntityInfoView(scene.Find(entity.Id)!.FindComponent(EntityInfoView.TypeName)!);
    }

    /// <summary>空のシーンと Undo の履歴。型情報は <see cref="SchemaFixtures.LightLike"/> を使う（ComponentOf も同じ）。</summary>
    public static (SceneDocument Scene, UndoStack Undo) CreateWithSchema(SchemaDocument schema)
    {
        _ = schema;
        return (new SceneDocument(), new UndoStack());
    }

    /// <summary>EntityInfo、Transform と、指定した型のコンポーネント（型情報の既定値）を持つエンティティを、根に足す。</summary>
    public static EntityData CreateEntityWith(this SceneDocument scene, string typeName)
    {
        var schema = SchemaFixtures.LightLike;
        var components = new List<ComponentData>
        {
            SampleScenes.Info(schema, typeName + " Object"),
            ComponentData.CreateDefault(schema, "Transform"),
        };
        if (typeName != "Transform")
        {
            components.Add(ComponentData.CreateDefault(schema, typeName));
        }
        return scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, components);
    }

    /// <summary>エンティティのコンポーネントを、型の名前で選んだ ViewModel にする（型情報は <see cref="SchemaFixtures.LightLike"/>）。</summary>
    public static ComponentInspectorViewModel ComponentOf(
        SceneDocument scene, EntityData entity, string typeName, UndoStack undo, FakeBrowser browser)
    {
        var data = scene.Find(entity.Id)!.FindComponent(typeName)!;
        return InspectorViewModelBuilder.Build(SchemaFixtures.LightLike, data, new ComponentEditContext(scene, entity.Id, undo, browser));
    }

    /// <summary>新しいシーンに、指定した型を持つエンティティを作って、そのコンポーネントの ViewModel を返す。</summary>
    public static ComponentInspectorViewModel ComponentOf(string typeName, FakeBrowser browser)
    {
        var (scene, undo) = CreateWithSchema(SchemaFixtures.LightLike);
        var entity = scene.CreateEntityWith(typeName);
        return ComponentOf(scene, entity, typeName, undo, browser);
    }

    public static void SetField(this SceneDocument scene, EntityData entity, string typeName, string field, JsonNode? value)
    {
        scene.SetFields(entity.Id, typeName, [(field, value)]);
    }

    public static void SetField(this SceneDocument scene, EntityData entity, string typeName, string field, float value)
    {
        scene.SetField(entity, typeName, field, JsonValue.Create(value));
    }

    public static T GetField<T>(this SceneDocument scene, EntityData entity, string typeName, string field)
    {
        return scene.Find(entity.Id)!.FindComponent(typeName)!.Get(field)!.GetValue<T>();
    }
}