using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Tests;

/// <summary>型情報の 1 フィールドから、型ごとの行の ViewModel を作るテスト用の部品（FR-INS-03）。</summary>
internal static class FieldFixture
{
    /// <summary>フィールド 1 つ（schema.json の形の JSON）だけを持つ型情報から、その行を作る。</summary>
    public static FieldRowViewModel Create(string fieldJson)
    {
        var component = InspectorViewModelBuilder.Build(SchemaFixtures.Component("[" + fieldJson + "]"), SchemaFixtures.EmptyData);
        var name = JsonNode.Parse(fieldJson)!["name"]!.GetValue<string>();
        return component.Field<FieldRowViewModel>(name);
    }

    /// <summary>Undo の履歴につないだ行。確定は SetFieldsCommand になる。</summary>
    public static (FieldRowViewModel Row, SceneDocument Scene, Core.Undo.UndoStack Undo, EntityData Entity) CreateWithUndo(string fieldJson)
    {
        var schema = SchemaFixtures.Component("[" + fieldJson + "]");
        var scene = new SceneDocument();
        var entity = scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, [ComponentData.CreateDefault(schema, SchemaFixtures.ComponentTypeName)]);
        var undo = new Core.Undo.UndoStack();
        var data = scene.Find(entity.Id)!.FindComponent(SchemaFixtures.ComponentTypeName)!;
        var component = InspectorViewModelBuilder.Build(schema, data, new ComponentEditContext(scene, entity.Id, undo, null));
        var name = JsonNode.Parse(fieldJson)!["name"]!.GetValue<string>();
        return (component.Field<FieldRowViewModel>(name), scene, undo, entity);
    }

    /// <summary>履歴につないだ行で、データにまだ値が無いフィールド（型情報に足されたばかり）。</summary>
    public static (FieldRowViewModel Row, SceneDocument Scene, Core.Undo.UndoStack Undo, EntityData Entity) CreateWithUndoMissingData(string fieldJson)
    {
        var schema = SchemaFixtures.Component("[" + fieldJson + "]");
        var scene = new SceneDocument();
        var entity = scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, [ComponentData.CreateDefault(SchemaFixtures.Component("[]"), SchemaFixtures.ComponentTypeName)]);
        var undo = new Core.Undo.UndoStack();
        var data = scene.Find(entity.Id)!.FindComponent(SchemaFixtures.ComponentTypeName)!;
        var component = InspectorViewModelBuilder.Build(schema, data, new ComponentEditContext(scene, entity.Id, undo, null));
        var name = JsonNode.Parse(fieldJson)!["name"]!.GetValue<string>();
        return (component.Field<FieldRowViewModel>(name), scene, undo, entity);
    }
}
