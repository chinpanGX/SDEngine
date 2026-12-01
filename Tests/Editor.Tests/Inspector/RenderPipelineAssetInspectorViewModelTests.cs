using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.RenderPipeline;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// Render Pipeline Asset の Inspector: Render Pipeline Asset の Inspector の項目の並びと名前、1 回の変更が Undo 1 回
public sealed class RenderPipelineAssetInspectorViewModelTests
{
    private static (RenderPipelineAssetInspectorViewModel View, RenderPipelineAssetDocument Document, UndoStack Undo) Create()
    {
        var document = new RenderPipelineAssetDocument();
        var undo = new UndoStack();
        return (new RenderPipelineAssetInspectorViewModel(document, undo), document, undo);
    }

    [Fact]
    public void Rows_follow_s10_order_and_names()
    {
        var (view, _, _) = Create();

        Assert.Equal(
            ["Rendering", "Quality", "Shadows", "Post-processing", "Volumes", "Toon", "Renderer Features"],
            view.Sections.Select(section => section.Name));
        Assert.Equal(
            [
                "Rendering Path", "Depth Priming", "HDR", "HDR Output", "Render Scale", "Upscaler Priority", "Max Distance", "Cascade Count", "Resolution", "Grading Mode",
                "LUT Size", "Default Volume Profile", "Toon: Receive SSAO", "Toon: Receive SSR", "Renderer Features",
            ],
            view.Rows.Select(row => row.Label));
        Assert.Equal("Inspector.RenderPipelineAsset.Toon: Receive SSAO", view.Rows.First(r => r.Label == "Toon: Receive SSAO").AutomationId);
    }

    [Fact]
    public void Each_change_is_one_undo()
    {
        var (view, document, undo) = Create();
        var hdr = (RenderPipelineAssetBoolRow)view.Rows.First(r => r.Label == "HDR");
        var resolution = (RenderPipelineAssetChoiceRow)view.Rows.First(r => r.Label == "Resolution");
        var scale = (RenderPipelineAssetFloatRow)view.Rows.First(r => r.Label == "Render Scale");

        hdr.Value = false;
        resolution.SelectedOption = "4096";
        scale.Value = 0.5f;
        Assert.False(document.Values.Hdr);
        Assert.Equal(4096, document.Values.ShadowResolution);
        Assert.Equal(0.5f, document.Values.RenderScale);

        undo.Undo();
        Assert.Equal(1.0f, document.Values.RenderScale);
        undo.Undo();
        Assert.Equal(2048, document.Values.ShadowResolution);
        undo.Undo();
        Assert.True(document.Values.Hdr);
        Assert.True(hdr.Value);
    }

    [Fact]
    public void Hdr_output_row_chooses_off_hdr10_scrgb_as_one_undo()
    {
        var (view, document, undo) = Create();
        var output = (RenderPipelineAssetChoiceRow)view.Rows.First(r => r.Label == "HDR Output");

        Assert.Equal("Off", output.SelectedOption);
        output.SelectedOption = "scRGB";
        Assert.Equal(2, document.Values.HdrOutput);
        output.SelectedOption = "HDR10";
        Assert.Equal(1, document.Values.HdrOutput);

        undo.Undo();
        undo.Undo();
        Assert.Equal(0, document.Values.HdrOutput);
        Assert.Equal("Off", output.SelectedOption);
    }

    [Fact]
    public void Same_value_makes_no_undo_entry_and_float_is_clamped()
    {
        var (view, document, undo) = Create();
        ((RenderPipelineAssetBoolRow)view.Rows.First(r => r.Label == "HDR")).Value = true;
        Assert.False(undo.CanUndo);

        ((RenderPipelineAssetFloatRow)view.Rows.First(r => r.Label == "Render Scale")).Value = 99f;
        Assert.Equal(2.0f, document.Values.RenderScale);
    }

    [Fact]
    public void Default_volume_profile_assign_and_none()
    {
        var (view, document, undo) = Create();
        var row = (RenderPipelineAssetReferenceRow)view.Rows.First(r => r.Label == "Default Volume Profile");
        var guid = AssetGuid.Parse("6a0000000000000000000000000000f2");

        Assert.Equal("None (Volume Profile)", row.DisplayText);
        Assert.True(row.Drop(new AssetDragData(guid, AssetDragData.MainAssetFileId, AssetTypeResolver.VolumeProfile)));
        Assert.Equal("6a0000000000000000000000000000f2", document.Values.DefaultVolumeProfile!.Guid);
        Assert.False(row.Drop(new AssetDragData(guid, AssetDragData.MainAssetFileId, "Texture")));

        row.Assign(null);
        Assert.Null(document.Values.DefaultVolumeProfile);
        undo.Undo();
        Assert.NotNull(document.Values.DefaultVolumeProfile);
    }

    [Fact]
    public void Renderer_features_add_and_remove()
    {
        var (view, document, undo) = Create();
        var row = (RenderPipelineAssetFeaturesRow)view.Rows.First(r => r.Label == "Renderer Features");

        row.Add("ToonFeature");
        row.Add("ToonFeature");
        Assert.Equal([new RendererFeature("ToonFeature", true)], document.Values.RendererFeatures);
        Assert.Equal(["ToonFeature"], row.Features.Select(f => f.Name));
        row.Remove("ToonFeature");
        Assert.Empty(row.Features);
        undo.Undo();
        Assert.Equal(["ToonFeature"], row.Features.Select(f => f.Name));
    }

    // D-EDT-41: Renderer Feature のチェックを外すと enabled が false になり、Undo 1 回で戻る。
    [Fact]
    public void Renderer_feature_enabled_check_toggles_with_undo()
    {
        var (view, document, undo) = Create();
        var row = (RenderPipelineAssetFeaturesRow)view.Rows.First(r => r.Label == "Renderer Features");
        row.Add("Surface Cache GI");
        Assert.True(row.Features.Single().Enabled);

        row.Features.Single().Enabled = false;

        Assert.Equal([new RendererFeature("Surface Cache GI", false)], document.Values.RendererFeatures);
        Assert.False(row.Features.Single().Enabled);
        Assert.Equal("Inspector.RenderPipelineAsset.Renderer Features.Surface Cache GI.Enabled", row.Features.Single().EnabledAutomationId);
        undo.Undo();
        Assert.Equal([new RendererFeature("Surface Cache GI", true)], document.Values.RendererFeatures);
        Assert.True(row.Features.Single().Enabled);
    }
}
