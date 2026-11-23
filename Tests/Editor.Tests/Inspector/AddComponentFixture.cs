using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests;

/// <summary>Add Component のテスト用の部品（シーン、Undo の履歴、ポップアップの ViewModel）。</summary>
internal static class AddComponentFixture
{
    /// <summary>指定した型を（値は空で）持つエンティティを 1 つ作り、その Add Component を開く。</summary>
    public static AddComponentViewModel Open(SchemaDocument schema, string[] entityWith)
    {
        return OpenWithScene(schema, entityWith).ViewModel;
    }

    public static (SceneDocument Scene, EntityData Entity, UndoStack Undo, AddComponentViewModel ViewModel) OpenWithScene(
        SchemaDocument schema, string[]? entityWith = null)
    {
        var scene = new SceneDocument();
        var undo = new UndoStack();
        var entity = scene.CreateEntity(
            EntityId.NewId(), null, int.MaxValue, [.. (entityWith ?? []).Select(type => new ComponentData(type))]);
        return (scene, entity, undo, new AddComponentViewModel(scene, entity.Id, undo, schema));
    }

    public static bool HasComponent(this SceneDocument scene, EntityData entity, string typeName)
    {
        return scene.Find(entity.Id)!.FindComponent(typeName) is not null;
    }
}
