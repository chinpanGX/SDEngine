using SDEngine.Editor.Core.Data;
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
}