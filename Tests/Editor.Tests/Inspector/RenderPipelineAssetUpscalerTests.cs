using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.RenderPipeline;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests;

// アップスケーラの選択: Upscaler Priority の行の並べ替えが Undo でき、YAML の upscalerPriority に保存されて読み戻せる
public sealed class RenderPipelineAssetUpscalerTests
{
    private static (RenderPipelineAssetUpscalerPriorityRow Row, RenderPipelineAssetDocument Document, UndoStack Undo) Create()
    {
        var document = new RenderPipelineAssetDocument();
        var undo = new UndoStack();
        var view = new RenderPipelineAssetInspectorViewModel(document, undo);
        return ((RenderPipelineAssetUpscalerPriorityRow)view.Rows.First(r => r.Label == "Upscaler Priority"), document, undo);
    }

    [Fact]
    public void Default_order_is_dlss_fsr_xess_taau()
    {
        var (row, document, _) = Create();

        Assert.Equal([2, 1, 3, 0], document.Values.UpscalerPriority);
        Assert.Equal(["DLSS", "FSR", "XeSS", "TAAU"], row.Items.Select(item => item.Name));
        Assert.False(row.Items[0].CanMoveUp);
        Assert.False(row.Items[^1].CanMoveDown);
    }

    [Fact]
    public void MovingAnUpscalerUpIsUndoableAndSavedToYaml()
    {
        var (row, document, undo) = Create();

        row.MoveUp(1);
        Assert.Equal([1, 2, 3, 0], document.Values.UpscalerPriority);
        Assert.Equal(["FSR", "DLSS", "XeSS", "TAAU"], row.Items.Select(item => item.Name));

        var yaml = RenderPipelineAssetSerializer.Write(document);
        Assert.Contains("upscalerPriority: [1, 2, 3, 0]", yaml, StringComparison.Ordinal);
        Assert.Equal([1, 2, 3, 0], RenderPipelineAssetSerializer.Read(yaml).Values.UpscalerPriority);

        undo.Undo();
        Assert.Equal([2, 1, 3, 0], document.Values.UpscalerPriority);
        Assert.Equal(["DLSS", "FSR", "XeSS", "TAAU"], row.Items.Select(item => item.Name));
    }

    [Fact]
    public void Moving_past_the_ends_does_nothing()
    {
        var (row, document, undo) = Create();

        row.MoveUp(0);
        row.MoveDown(3);

        Assert.Equal([2, 1, 3, 0], document.Values.UpscalerPriority);
        Assert.False(undo.CanUndo);
    }

    [Fact]
    public void Reordering_sends_one_patch_with_the_new_order()
    {
        var root = Path.Combine(Path.GetTempPath(), "sd-rpa-upscaler-" + Guid.NewGuid().ToString("N"));
        try
        {
            var document = RenderPipelineAssetLocator.LoadOrCreate(root);
            var channel = new FakeRuntimeChannel(connected: true);
            using var sender = new RenderPipelineAssetEditSender(document, channel);

            new UndoStack().Execute(RenderPipelineAssetCommands.Set(document, "UpscalerPriority", v => v with { UpscalerPriority = [1, 2, 3, 0] }));

            var body = Assert.Single(channel.SentEnvelopes).Body;
            Assert.Equal("upscalerPriority", (string?)body["path"]);
            Assert.Equal([1, 2, 3, 0], body["value"]!.AsArray().Select(node => node!.GetValue<int>()));
        }
        finally
        {
            if (Directory.Exists(root))
            {
                Directory.Delete(root, recursive: true);
            }
        }
    }

    [Fact]
    public void Default_order_is_not_written_when_the_file_did_not_have_it()
    {
        var document = new RenderPipelineAssetDocument();

        Assert.DoesNotContain("upscalerPriority", RenderPipelineAssetSerializer.Write(document), StringComparison.Ordinal);
    }
}
