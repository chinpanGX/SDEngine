using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using Xunit;

namespace SDEngine.Editor.Tests;

// Camera の Anti-aliasing は、C++ の型情報（schema.json）から None、FXAA、TAA の順の 3 択で出る。
public sealed class CameraAntiAliasingViewModelTests
{
    private static ComponentInspectorViewModel Build()
    {
        return InspectorViewModelBuilder.Build(SampleScenes.LoadSchema(), new ComponentData("Camera"));
    }

    [Fact]
    public void Anti_aliasing_offers_None_FXAA_and_TAA_in_that_order()
    {
        using var camera = Build();

        var field = camera.Field<EnumFieldViewModel>("antialiasing");
        Assert.Equal(["None", "FastApproximateAntiAliasing", "TemporalAntiAliasing"], field.Choices);
    }

    [Fact]
    public void Anti_aliasing_shows_the_URP_camera_labels()
    {
        using var camera = Build();

        var field = camera.Field<EnumFieldViewModel>("antialiasing");
        Assert.Equal(["None", "Fast Approximate Anti-aliasing (FXAA)", "Temporal Anti-aliasing (TAA)"],
                     field.Options.Select(option => option.Label));
        Assert.Equal(field.Choices, field.Options.Select(option => option.Name));
    }

    [Fact]
    public void Anti_aliasing_defaults_to_TAA_and_can_select_FXAA()
    {
        using var camera = Build();

        var field = camera.Field<EnumFieldViewModel>("antialiasing");
        Assert.Equal("TemporalAntiAliasing", field.Value);
        field.Commit("FastApproximateAntiAliasing");
        Assert.Equal("FastApproximateAntiAliasing", field.Value);
    }
}
