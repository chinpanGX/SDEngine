using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Selection;
using Xunit;

namespace SDEngine.Editor.Tests;

// 受け入れ条件 1（FR-INS-02）。コンポーネントの折りたたみヘッダ（有効チェック、ヘルプ、Reset / Remove）と、2 列の行（25_Inspector 3.6 節、S-02、S-03）。
public class ComponentHeaderTests
{
    [Fact]
    public void Component_header_lists_one_row_per_visible_field_in_schema_order()
    {
        var (scene, undo) = InspectorFixture.CreateWithSchema(SchemaFixtures.LightLike);   // enabled を含む
        var entity = scene.CreateEntityWith("Light");
        var component = InspectorFixture.ComponentOf(scene, entity, "Light", undo, new FakeBrowser());

        Assert.Equal("Light", component.DisplayName);
        Assert.Equal(["Type", "Color", "Intensity", "Shadow Type"], component.Rows.Select(row => row.Label));   // shadowType の Nicify（FR-INS-05）
        Assert.True(component.IsExpanded);
    }

    [Fact]
    public void Rows_wrap_the_field_view_models()
    {
        var (scene, undo) = InspectorFixture.CreateWithSchema(SchemaFixtures.LightLike);
        var entity = scene.CreateEntityWith("Light");
        var component = InspectorFixture.ComponentOf(scene, entity, "Light", undo, new FakeBrowser());

        var row = Assert.IsAssignableFrom<FieldRowViewModel>(component.Rows[2]);   // 型ごとの部品（FR-INS-03）は派生
        Assert.Same(component.Field("intensity"), row.Field);
        Assert.Equal("intensity", row.Name);
        Assert.True(row.IsVisible);
        Assert.True(row.IsEnabled);
    }

    [Fact]
    public void Reset_restores_schema_defaults_and_is_one_undo_step()
    {
        var (scene, undo) = InspectorFixture.CreateWithSchema(SchemaFixtures.LightLike);
        var entity = scene.CreateEntityWith("Light");
        scene.SetField(entity, "Light", "intensity", 5.0f);
        var component = InspectorFixture.ComponentOf(scene, entity, "Light", undo, new FakeBrowser());

        component.ResetCommand.Execute(null);
        Assert.Equal(1.0f, scene.GetField<float>(entity, "Light", "intensity"));   // 型情報の既定値
        Assert.Equal(1, undo.UndoCount);
        undo.Undo();
        Assert.Equal(5.0f, scene.GetField<float>(entity, "Light", "intensity"));
    }

    [Fact]
    public void Remove_takes_the_component_off_and_undo_brings_back_the_same_values()
    {
        var (scene, undo) = InspectorFixture.CreateWithSchema(SchemaFixtures.LightLike);
        var entity = scene.CreateEntityWith("Light");
        scene.AddComponent(entity.Id, ComponentData.CreateDefault(SchemaFixtures.LightLike, "Camera"));   // Light のあとに並べる
        scene.SetField(entity, "Light", "intensity", 5.0f);
        var component = InspectorFixture.ComponentOf(scene, entity, "Light", undo, new FakeBrowser());
        var before = scene.Find(entity.Id)!.Components.Select(c => c.TypeName).ToList();

        Assert.True(component.RemoveCommand.CanExecute(null));
        component.RemoveCommand.Execute(null);
        Assert.Null(scene.Find(entity.Id)!.FindComponent("Light"));

        undo.Undo();
        Assert.NotNull(scene.Find(entity.Id)!.FindComponent("Light"));
        Assert.Equal(5.0f, scene.GetField<float>(entity, "Light", "intensity"));
        Assert.Equal(before, scene.Find(entity.Id)!.Components.Select(c => c.TypeName));   // 並びの位置も同じ

        undo.Redo();
        Assert.Null(scene.Find(entity.Id)!.FindComponent("Light"));
    }

    [Fact]
    public void Help_opens_the_unity_manual_page_in_the_default_browser()
    {
        var browser = new FakeBrowser();
        var component = InspectorFixture.ComponentOf("Light", browser);

        Assert.True(component.OpenHelpCommand.CanExecute(null));
        component.OpenHelpCommand.Execute(null);

        Assert.Equal(new Uri("https://docs.unity3d.com/Manual/class-Light.html"), browser.OpenedUrls.Single());
    }

    [Fact]
    public void Help_is_disabled_for_a_type_without_a_manual_page()
    {
        var browser = new FakeBrowser();
        var component = InspectorFixture.ComponentOf("DummyOverrideA", browser);

        Assert.Null(UnityManualLink.GetUrl("DummyOverrideA"));
        Assert.False(component.OpenHelpCommand.CanExecute(null));
        Assert.Empty(browser.OpenedUrls);
    }

    [Theory]
    [InlineData("Light")]
    [InlineData("Camera")]
    [InlineData("MeshRenderer")]
    public void Manual_table_gives_the_class_page_url(string type)
    {
        Assert.Equal(new Uri($"https://docs.unity3d.com/Manual/class-{type}.html"), UnityManualLink.GetUrl(type));
    }

    [Theory]
    [InlineData("MeshRenderer", "Mesh Renderer")]
    [InlineData("spotAngle", "Spot Angle")]
    [InlineData("fieldOfView", "Field Of View")]
    [InlineData("m_Intensity", "Intensity")]
    [InlineData("_intensity", "Intensity")]
    [InlineData("kMaxValue", "Max Value")]
    [InlineData("keyword", "Keyword")]
    [InlineData("HDRColor", "HDR Color")]
    [InlineData("shadowType", "Shadow Type")]
    [InlineData("", "")]
    public void Display_names_follow_unity_nicify_rules(string name, string expected) =>
        Assert.Equal(expected, DisplayNames.Nicify(name));

    [Fact]
    public void Enabled_field_becomes_the_header_toggle_and_is_one_undo_step()
    {
        var (scene, undo) = InspectorFixture.CreateWithSchema(SchemaFixtures.LightLike);
        var entity = scene.CreateEntityWith("Light");
        var component = InspectorFixture.ComponentOf(scene, entity, "Light", undo, new FakeBrowser());
        var changed = new List<string?>();
        component.PropertyChanged += (_, e) => changed.Add(e.PropertyName);

        Assert.True(component.HasEnabledToggle);
        Assert.True(component.IsEnabled);
        Assert.DoesNotContain("Enabled", component.Rows.Select(row => row.Label));
        component.IsEnabled = false;
        Assert.False(scene.GetField<bool>(entity, "Light", "enabled"));
        Assert.False(component.IsEnabled);
        Assert.Equal(1, undo.UndoCount);
        undo.Undo();
        Assert.True(scene.GetField<bool>(entity, "Light", "enabled"));
        Assert.True(component.IsEnabled);   // Undo で戻ったことも、ヘッダのチェックに出る
        Assert.Contains(nameof(ComponentInspectorViewModel.IsEnabled), changed);
    }

    [Fact]
    public void Transform_has_no_enabled_toggle_and_cannot_be_removed()
    {
        var component = InspectorFixture.ComponentOf("Transform", new FakeBrowser());
        Assert.False(component.HasEnabledToggle);
        Assert.False(component.RemoveCommand.CanExecute(null));
    }

    [Fact]
    public void Inspector_builds_headers_that_edit_the_same_scene()
    {
        var (scene, undo) = InspectorFixture.CreateWithSchema(SchemaFixtures.LightLike);
        var selection = new SelectionService();
        var entity = scene.CreateEntityWith("Light");
        using var inspector = new InspectorViewModel(scene, selection, undo, SchemaFixtures.LightLike, new FakeBrowser());
        selection.Set([entity.Id], entity.Id);

        var light = Assert.Single(inspector.Components, component => component.TypeName == "Light");
        Assert.True(light.RemoveCommand.CanExecute(null));
        light.RemoveCommand.Execute(null);

        Assert.DoesNotContain(inspector.Components, component => component.TypeName == "Light");   // 外したあとの一覧は作り直される
        undo.Undo();
        Assert.Contains(inspector.Components, component => component.TypeName == "Light");
    }
}
