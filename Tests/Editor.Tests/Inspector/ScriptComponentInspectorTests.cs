using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Tests.Scripts;
using Xunit;

namespace SDEngine.Editor.Tests;

// スクリプトのコンポーネントは、プロジェクトの schema.json の型情報で、組み込みと同じ Inspector に出る。
public sealed class ScriptComponentInspectorTests
{
    [Fact]
    public void The_fields_of_a_script_component_appear_in_the_inspector()
    {
        var (scene, selection, undo, builtin) = InspectorFixture.Create();
        var schema = builtin.MergedWith(SchemaDocument.Parse(ScriptSchemaSample.Json));
        var entity = scene.CreateEntity("Player");
        scene.AddComponent(entity.Id, ComponentData.CreateDefault(schema, ScriptSchemaSample.TypeName));
        using var inspector = new InspectorViewModel(scene, selection, undo, schema);

        selection.Set([entity.Id], entity.Id);

        var health = Assert.Single(inspector.Components, component => component.TypeName == ScriptSchemaSample.TypeName);
        Assert.Equal(ScriptSchemaSample.FieldNames, health.Fields.Select(field => field.Name));
    }

    [Fact]
    public void A_script_component_is_offered_by_add_component()
    {
        var schema = SampleScenes.LoadSchema().MergedWith(SchemaDocument.Parse(ScriptSchemaSample.Json));

        var popup = AddComponentFixture.Open(schema, entityWith: []);

        Assert.Contains(popup.AllItems, item => item.TypeName == ScriptSchemaSample.TypeName);
    }
}
