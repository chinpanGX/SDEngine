using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Schema;
using Xunit;

namespace SDEngine.Editor.Tests;

// 受け入れ条件 2（FR-EDT-02）。見本の schema.json は Tests/Data/Protocol/schema_inspector_sample.json。
public class InspectorViewModelBuilderTests
{
    private static SchemaDocument LoadSample()
    {
        return SchemaDocument.Parse(RepoFile.ReadTestData("schema_inspector_sample.json"));
    }

    private static ComponentInspectorViewModel BuildLight(SchemaDocument schema)
    {
        return InspectorViewModelBuilder.Build(schema, ComponentData.CreateDefault(schema, "SampleLight"));
    }

    [Fact]
    public void VisibleIf_HidesFieldUntilConditionHolds()
    {
        var schema = LoadSample();
        var component = ComponentData.CreateDefault(schema, "SampleLight");   // type = Directional
        var inspector = InspectorViewModelBuilder.Build(schema, component);

        Assert.False(inspector.Field("spotAngle").IsVisible);
        inspector.Field("type").SetValue("Spot");
        Assert.True(inspector.Field("spotAngle").IsVisible);
        Assert.Equal("Spot", component.Get("type")!.GetValue<string>());

        inspector.Field("type").SetValue("Directional");
        Assert.False(inspector.Field("spotAngle").IsVisible);
    }

    [Fact]
    public void VisibleIf_RaisesPropertyChangedWhenTheRowAppears()
    {
        var inspector = BuildLight(LoadSample());
        var changed = new List<string?>();
        inspector.Field("spotAngle").PropertyChanged += (_, e) => changed.Add(e.PropertyName);

        inspector.Field("type").SetValue("Spot");

        Assert.Contains(nameof(FieldViewModel.IsVisible), changed);
    }

    [Fact]
    public void NotEqual_IsEvaluatedByEditor()
    {
        var inspector = BuildLight(LoadSample());
        Assert.False(inspector.Field("notDirectional").IsVisible);
        inspector.Field("type").SetValue("Spot");
        Assert.True(inspector.Field("notDirectional").IsVisible);
    }

    [Fact]
    public void EnabledIf_DisablesTheRowButKeepsItVisible()
    {
        var inspector = BuildLight(LoadSample());
        var strength = inspector.Field("shadowStrength");
        Assert.True(strength.IsVisible);
        Assert.False(strength.IsEnabled);

        inspector.Field("shadows").SetValue(true);

        Assert.True(strength.IsEnabled);
    }

    [Fact]
    public void EnabledIf_WithAnd_IsEvaluatedByEditor()
    {
        // advanced: type == Spot かつ（shadows == true または count in [1, 2]）
        var inspector = BuildLight(LoadSample());
        var advanced = inspector.Field("advanced");
        Assert.False(advanced.IsVisible);

        inspector.Field("type").SetValue("Spot");
        Assert.False(advanced.IsVisible);   // 右の or がまだ成り立たない

        inspector.Field("count").SetValue(2);
        Assert.True(advanced.IsVisible);    // in

        inspector.Field("count").SetValue(5);
        Assert.False(advanced.IsVisible);

        inspector.Field("shadows").SetValue(true);
        Assert.True(advanced.IsVisible);    // or の別の枝

        inspector.Field("type").SetValue("Directional");
        Assert.False(advanced.IsVisible);   // and の左が崩れる
    }

    [Fact]
    public void ReferenceField_CarriesAssetTypeOrEntityKind()
    {
        var inspector = BuildLight(LoadSample());

        var cookie = inspector.Field("cookie").Reference;
        Assert.NotNull(cookie);
        Assert.Equal(ReferenceKind.Asset, cookie.Kind);
        Assert.Equal("Texture", cookie.AssetType);

        var target = inspector.Field("target").Reference;
        Assert.NotNull(target);
        Assert.Equal(ReferenceKind.Entity, target.Kind);
        Assert.Equal(new[] { "Light" }, target.RequiredComponents);

        Assert.Null(inspector.Field("type").Reference);
    }

    [Fact]
    public void VolumeField_ExposesOverrideAndValue()
    {
        var schema = LoadSample();
        var component = ComponentData.CreateDefault(schema, "SampleVolume");   // {"override": false, "value": 1.0}
        var inspector = InspectorViewModelBuilder.Build(schema, component);

        var intensity = inspector.Field("intensity");
        Assert.True(intensity.HasOverride);
        Assert.False(intensity.IsOverridden);
        Assert.Equal(1.0, intensity.Value!.GetValue<double>());

        intensity.SetOverride(true);
        intensity.SetValue(2.5);

        var stored = component.Get("intensity")!.AsObject();
        Assert.True(stored["override"]!.GetValue<bool>());
        Assert.Equal(2.5, stored["value"]!.GetValue<double>());
        Assert.True(intensity.IsOverridden);
        Assert.Equal(2.5, intensity.Value!.GetValue<double>());
    }

    [Fact]
    public void VolumeField_KeepsItsOwnOverrideSeparateFromOtherRows()
    {
        var schema = LoadSample();
        var inspector = InspectorViewModelBuilder.Build(schema, ComponentData.CreateDefault(schema, "SampleVolume"));

        Assert.True(inspector.Field("tint").IsOverridden);    // 既定値が override: true
        Assert.False(inspector.Field("priority").HasOverride);
        Assert.Equal(0.0, inspector.Field("priority").Value!.GetValue<double>());
    }

    [Fact]
    public void Build_UsesTheValuesAlreadyInTheComponentData()
    {
        var schema = LoadSample();
        var component = ComponentData.CreateDefault(schema, "SampleLight");
        component.Set("type", JsonValue.Create("Spot"));

        var inspector = InspectorViewModelBuilder.Build(schema, component);

        Assert.True(inspector.Field("spotAngle").IsVisible);
        Assert.Equal("Spot", inspector.Field("type").Value!.GetValue<string>());
    }

    [Fact]
    public void Field_WithAnUnknownName_Throws()
    {
        var inspector = BuildLight(LoadSample());
        Assert.Throws<KeyNotFoundException>(() => inspector.Field("noSuchField"));
    }
}
