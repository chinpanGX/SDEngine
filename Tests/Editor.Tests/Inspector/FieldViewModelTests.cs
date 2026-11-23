using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Registration;
using Xunit;

namespace SDEngine.Editor.Tests;

// 受け入れ条件 1（FR-INS-03）。型ごとの ViewModel、メタ情報、見出しの行、条件付き表示（25_Inspector 3.4 節、21_通信と同期 3.4 節）。
// 受け入れ条件 2（C++ と型情報の既定値の一致）は、FR-EDT-02 の SchemaWriterTests（doctest）が全コンポーネントで確かめる。
public class FieldViewModelTests
{
    [Fact]   // 1
    public void Float_with_range_is_a_slider_and_is_clamped()
    {
        var vm = (FloatFieldViewModel)FieldFixture.Create("""{"name":"scatter","ftype":"float","default":0.7,"meta":{"range":[0,1]}}""");
        Assert.True(vm.IsSlider);
        vm.Commit(1.5f);
        Assert.Equal(1.0f, vm.Value);
        vm.Commit(-2.0f);
        Assert.Equal(0.0f, vm.Value);
    }

    [Fact]   // 2
    public void Float_with_min_is_clamped_from_below_and_shows_its_unit()
    {
        var vm = (FloatFieldViewModel)FieldFixture.Create("""{"name":"intensity","ftype":"float","default":1,"meta":{"min":0,"unit":"lux"}}""");
        Assert.False(vm.IsSlider);
        vm.Commit(-3.0f);
        Assert.Equal(0.0f, vm.Value);
        vm.Commit(250000.0f);
        Assert.Equal(250000.0f, vm.Value);
        Assert.Equal("lux", vm.Unit);
    }

    [Theory]  // 3
    [InlineData("int", "3", typeof(IntFieldViewModel))]
    [InlineData("float", "0.5", typeof(FloatFieldViewModel))]
    [InlineData("bool", "true", typeof(BoolFieldViewModel))]
    [InlineData("string", "\"abc\"", typeof(StringFieldViewModel))]
    [InlineData("vec2", "[1.0,2.0]", typeof(VectorFieldViewModel))]
    [InlineData("vec3", "[1.0,2.0,3.0]", typeof(VectorFieldViewModel))]
    [InlineData("vec4", "[1.0,2.0,3.0,4.0]", typeof(VectorFieldViewModel))]
    [InlineData("color", "[1.0,0.5,0.25,1.0]", typeof(ColorFieldViewModel))]
    public void Each_ftype_creates_its_view_model_with_the_schema_default(string ftype, string defaultJson, Type expected)
    {
        var vm = FieldFixture.Create($$$"""{"name":"value","ftype":"{{{ftype}}}","default":{{{defaultJson}}},"meta":{}}""");

        Assert.IsType(expected, vm);
        Assert.True(JsonNode.DeepEquals(JsonNode.Parse(defaultJson), vm.Field.Value));
    }

    [Fact]   // 3
    public void Typed_values_read_the_schema_default()
    {
        Assert.Equal(3, ((IntFieldViewModel)FieldFixture.Create("""{"name":"v","ftype":"int","default":3,"meta":{}}""")).Value);
        Assert.True(((BoolFieldViewModel)FieldFixture.Create("""{"name":"v","ftype":"bool","default":true,"meta":{}}""")).Value);
        Assert.Equal("abc", ((StringFieldViewModel)FieldFixture.Create("""{"name":"v","ftype":"string","default":"abc","meta":{}}""")).Value);
        var vector = (VectorFieldViewModel)FieldFixture.Create("""{"name":"v","ftype":"vec3","default":[1,2,3],"meta":{}}""");
        Assert.Equal(3, vector.ComponentCount);
        Assert.Equal([1.0f, 2.0f, 3.0f], vector.Value);
        Assert.Equal(["X", "Y", "Z"], vector.ComponentLabels);
    }

    [Fact]   // 4
    public void Enum_lists_the_schema_values_and_color_keeps_hdr_and_alpha_flags()
    {
        var choice = (EnumFieldViewModel)FieldFixture.Create("""{"name":"type","ftype":"enum","enum":"FixtureLightType","default":"Directional","meta":{}}""");
        Assert.Equal(["Directional", "Point", "Spot"], choice.Choices);
        Assert.Equal("Directional", choice.Value);
        choice.Commit("Spot");
        Assert.Equal("Spot", choice.Value);
        Assert.Throws<ArgumentException>(() => choice.Commit("Area"));

        var hdr = (ColorFieldViewModel)FieldFixture.Create("""{"name":"emission","ftype":"color","default":[1,1,1,1],"meta":{"hdr":true,"showAlpha":false}}""");
        Assert.True(hdr.IsHdr);
        Assert.False(hdr.ShowAlpha);
        var plain = (ColorFieldViewModel)FieldFixture.Create("""{"name":"tint","ftype":"color","default":[1,1,1,1],"meta":{"showAlpha":true}}""");
        Assert.False(plain.IsHdr);
        Assert.True(plain.ShowAlpha);
    }

    [Fact]   // 4
    public void Color_is_clamped_to_zero_one_unless_hdr()
    {
        var plain = (ColorFieldViewModel)FieldFixture.Create("""{"name":"tint","ftype":"color","default":[1,1,1,1],"meta":{}}""");
        plain.Commit([2.0f, -1.0f, 0.5f, 3.0f]);
        Assert.Equal([1.0f, 0.0f, 0.5f, 1.0f], plain.Value);

        var hdr = (ColorFieldViewModel)FieldFixture.Create("""{"name":"emission","ftype":"color","default":[1,1,1,1],"meta":{"hdr":true}}""");
        hdr.Commit([4.0f, 0.0f, 0.0f, 1.0f]);
        Assert.Equal(4.0f, hdr.Value[0]);
    }

    [Fact]   // 5
    public void Header_meta_adds_a_heading_row_and_hidden_fields_get_no_row()
    {
        var component = InspectorViewModelBuilder.Build(SchemaFixtures.Component("""
            [{"name":"a","ftype":"float","default":0,"meta":{"header":"Emission"}},
             {"name":"b","ftype":"float","default":0,"meta":{"hideInInspector":true}}]
            """), SchemaFixtures.EmptyData);

        Assert.Collection(component.Rows,
            row => Assert.Equal("Emission", Assert.IsType<HeaderRowViewModel>(row).Text),
            row => Assert.Equal("a", Assert.IsType<FloatFieldViewModel>(row).Name));
        Assert.Equal(["a", "b"], component.Fields.Select(field => field.Name));   // 実装済みの Fields は全フィールドのまま
    }

    [Fact]   // 6
    public void VisibleIf_follows_the_compared_field()
    {
        var component = InspectorViewModelBuilder.Build(SchemaFixtures.Component("""
            [{"name":"type","ftype":"enum","enum":"FixtureLightType","default":"Directional","meta":{}},
             {"name":"spotAngle","ftype":"float","default":30,"meta":{},"visibleIf":{"field":"type","op":"==","value":"Spot"}}]
            """), SchemaFixtures.EmptyData);
        var type = component.Field<EnumFieldViewModel>("type");
        var spotAngle = component.Field<FloatFieldViewModel>("spotAngle");

        Assert.False(spotAngle.IsVisible);
        type.Commit("Spot");
        Assert.True(spotAngle.IsVisible);
        type.Commit("Directional");
        Assert.False(spotAngle.IsVisible);
    }

    [Fact]
    public void EnabledIf_with_and_or_disables_the_row_and_raises_property_changed()
    {
        var component = InspectorViewModelBuilder.Build(SchemaFixtures.Component("""
            [{"name":"type","ftype":"enum","enum":"FixtureLightType","default":"Directional","meta":{}},
             {"name":"on","ftype":"bool","default":false,"meta":{}},
             {"name":"range","ftype":"float","default":10,"meta":{},"enabledIf":{"op":"and","children":[
                {"field":"type","op":"!=","value":"Directional"},{"field":"on","op":"==","value":true}]}},
             {"name":"either","ftype":"float","default":1,"meta":{},"enabledIf":{"op":"or","children":[
                {"field":"type","op":"==","value":"Point"},{"field":"on","op":"==","value":true}]}}]
            """), SchemaFixtures.EmptyData);
        var range = component.Field<FloatFieldViewModel>("range");
        var either = component.Field<FloatFieldViewModel>("either");
        var changed = new List<string?>();
        range.PropertyChanged += (_, e) => changed.Add(e.PropertyName);

        Assert.False(range.IsEnabled);
        Assert.True(range.IsVisible);
        Assert.False(either.IsEnabled);
        component.Field<EnumFieldViewModel>("type").Commit("Point");
        Assert.False(range.IsEnabled);
        Assert.True(either.IsEnabled);
        component.Field<BoolFieldViewModel>("on").Commit(true);
        Assert.True(range.IsEnabled);
        Assert.Contains(nameof(FieldRowViewModel.IsEnabled), changed);
    }

    [Fact]
    public void Tooltip_is_shown_on_the_label()
    {
        var row = FieldFixture.Create("""{"name":"shadowBias","ftype":"float","default":0,"meta":{"tooltip":"影の浮きを抑える"}}""");

        Assert.Equal("影の浮きを抑える", row.Tooltip);
        Assert.Equal("Shadow Bias", row.Label);
        Assert.Equal(string.Empty, FieldFixture.Create("""{"name":"plain","ftype":"float","default":0,"meta":{}}""").Tooltip);
    }

    [Fact]
    public void Step_is_the_arrow_and_drag_increment()
    {
        var vm = (FloatFieldViewModel)FieldFixture.Create("""{"name":"angle","ftype":"float","default":0,"meta":{"step":0.5}}""");
        Assert.Equal(0.5f, vm.Step);
        var integer = (IntFieldViewModel)FieldFixture.Create("""{"name":"count","ftype":"int","default":0,"meta":{"step":2,"min":0,"max":10}}""");
        Assert.Equal(2, integer.Step);
        integer.Commit(99);
        Assert.Equal(10, integer.Value);
        integer.Commit(-5);
        Assert.Equal(0, integer.Value);
    }

    [Fact]
    public void Vector_commits_a_component_and_clamps_with_min_max()
    {
        var vm = (VectorFieldViewModel)FieldFixture.Create("""{"name":"size","ftype":"vec2","default":[1,2],"meta":{"min":0}}""");
        vm.CommitComponent(1, -4.0f);
        Assert.Equal([1.0f, 0.0f], vm.Value);
        Assert.Throws<ArgumentOutOfRangeException>(() => vm.CommitComponent(2, 1.0f));
    }

    // FR-INS-07 受け入れ条件 2（型情報からの自動表示。FR-INS-03 から移した）: アセット参照の型（ftype が ref）の型ごとの ViewModel
    [Fact]
    public void An_asset_reference_field_creates_the_asset_reference_view_model_with_its_asset_type()
    {
        var vm = FieldFixture.Create("""{"name":"mesh","ftype":"ref","ref":{"kind":"asset","assetType":"Mesh"},"default":null,"meta":{}}""");

        var asset = Assert.IsType<AssetReferenceFieldViewModel>(vm);
        Assert.Equal("Mesh", asset.AssetType);
        Assert.Equal("Mesh", asset.Label);
        Assert.True(asset.IsNone);
        Assert.Null(asset.Field.Value);
    }

    [Fact]
    public void An_entity_reference_field_and_an_asset_reference_list_get_their_own_view_models()
    {
        var entity = FieldFixture.Create("""{"name":"target","ftype":"ref","ref":{"kind":"entity","requires":["Transform"]},"default":null,"meta":{}}""");
        var list = FieldFixture.Create("""{"name":"materials","ftype":"list","default":[],"meta":{},"element":{"name":"","ftype":"ref","default":null,"meta":{},"ref":{"kind":"asset","assetType":"Material"}}}""");

        Assert.Equal(["Transform"], Assert.IsType<EntityReferenceFieldViewModel>(entity).RequiredComponents);
        Assert.IsType<AssetReferenceListFieldViewModel>(list);
    }

    [Fact]
    public void An_entity_reference_still_reads_the_old_requiredComponents_key()
    {
        var entity = FieldFixture.Create("""{"name":"target","ftype":"ref","ref":{"kind":"entity","requiredComponents":["Light"]},"default":null,"meta":{}}""");

        Assert.Equal(["Light"], Assert.IsType<EntityReferenceFieldViewModel>(entity).RequiredComponents);
    }

    [Fact]
    public void Unsupported_reference_and_list_fields_get_no_row_but_other_types_fall_back_to_a_generic_row()
    {
        var component = InspectorViewModelBuilder.Build(SchemaFixtures.Component("""
            [{"name":"values","ftype":"list","default":[],"meta":{},"element":{"name":"","ftype":"float","default":0,"meta":{}}},
             {"name":"materials","ftype":"list","element":"ref","default":[],"meta":{}},
             {"name":"rotation","ftype":"quat","default":[0,0,0,1],"meta":{}}]
            """), SchemaFixtures.EmptyData);

        Assert.Equal(["Rotation"], component.Rows.Select(row => row.Label));
        Assert.IsType<FieldRowViewModel>(component.Rows[0]);
        Assert.Throws<KeyNotFoundException>(() => component.Field<FieldRowViewModel>("values"));
    }
    [Fact]
    public void Commit_goes_through_one_set_fields_command_and_skips_an_unchanged_value()
    {
        var (row, scene, undo, entity) = FieldFixture.CreateWithUndo("""{"name":"intensity","ftype":"float","default":1,"meta":{"min":0}}""");
        var vm = (FloatFieldViewModel)row;

        vm.Commit(-1.0f);   // 0 に丸まる
        Assert.Equal(0.0f, scene.GetField<float>(entity, SchemaFixtures.ComponentTypeName, "intensity"));
        Assert.Equal(1, undo.UndoCount);
        vm.Commit(0.0f);    // 同じ値は積まない
        Assert.Equal(1, undo.UndoCount);

        undo.Undo();
        Assert.Equal(1.0f, vm.Value);
        undo.Redo();
        Assert.Equal(0.0f, vm.Value);
    }

    [Fact]
    public void Slider_drag_applies_every_step_but_is_one_undo_entry()
    {
        var (row, scene, undo, entity) = FieldFixture.CreateWithUndo("""{"name":"scatter","ftype":"float","default":0.25,"meta":{"range":[0,1]}}""");
        var vm = (FloatFieldViewModel)row;

        vm.BeginDrag();
        vm.Drag(0.5f);
        vm.Drag(0.75f);
        Assert.Equal(0.75f, scene.GetField<float>(entity, SchemaFixtures.ComponentTypeName, "scatter"));   // ドラッグ中も反映する
        Assert.Equal(0, undo.UndoCount);
        vm.Drag(2.0f);   // 範囲に丸める
        vm.EndDrag(commit: true);

        Assert.Equal(1, undo.UndoCount);
        Assert.Equal(1.0f, vm.Value);
        undo.Undo();
        Assert.Equal(0.25f, vm.Value);
    }

    [Fact]
    public void Cancelled_slider_drag_restores_the_start_value_and_leaves_no_history()
    {
        var (row, _, undo, _) = FieldFixture.CreateWithUndo("""{"name":"scatter","ftype":"float","default":0.25,"meta":{"range":[0,1]}}""");
        var vm = (FloatFieldViewModel)row;

        vm.BeginDrag();
        vm.Drag(0.9f);
        vm.EndDrag(commit: false);

        Assert.Equal(0.25f, vm.Value);
        Assert.Equal(0, undo.UndoCount);
    }

    [Fact]
    public void Every_typed_view_model_is_registered_as_a_property_drawer()
    {
        var registry = EditorRegistry.Scan([typeof(FieldRowViewModel).Assembly]);
        var drawers = registry.PropertyDrawers.ToDictionary(drawer => drawer.FieldType, drawer => drawer.ViewModelType);

        Assert.Equal(typeof(BoolFieldViewModel), drawers["bool"]);
        Assert.Equal(typeof(IntFieldViewModel), drawers["int"]);
        Assert.Equal(typeof(FloatFieldViewModel), drawers["float"]);
        Assert.Equal(typeof(EnumFieldViewModel), drawers["enum"]);
        Assert.Equal(typeof(StringFieldViewModel), drawers["string"]);
        Assert.Equal(typeof(ColorFieldViewModel), drawers["color"]);
        Assert.Equal(typeof(VectorFieldViewModel), drawers["vec2"]);
        Assert.Equal(typeof(VectorFieldViewModel), drawers["vec3"]);
        Assert.Equal(typeof(VectorFieldViewModel), drawers["vec4"]);
    }

    [Fact]
    public void Row_with_history_but_no_stored_value_is_disabled_and_writes_nothing()
    {
        const string field = """{"name":"intensity","ftype":"float","default":1,"meta":{"min":0}}""";
        var (row, scene, undo, entity) = FieldFixture.CreateWithUndoMissingData(field);
        var vm = (FloatFieldViewModel)row;
        var changed = 0;
        scene.Changed += (_, _) => changed++;

        Assert.False(vm.IsEnabled);
        vm.Commit(0.5f);
        vm.BeginDrag();
        vm.Drag(0.7f);
        vm.EndDrag(commit: true);
        vm.BeginDrag();
        vm.Drag(0.9f);
        vm.EndDrag(commit: false);

        Assert.Equal(0, undo.UndoCount);
        Assert.Equal(0, changed);
        Assert.Equal(1.0f, vm.Value);   // 値は型情報の既定値のまま
    }
}
