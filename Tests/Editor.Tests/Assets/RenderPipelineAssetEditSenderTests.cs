using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests;

// Render Pipeline Asset の Inspector: 編集と Undo のたびに、DocPatch（参照の変更は DocSet）がランタイムへ送られる
public sealed class RenderPipelineAssetEditSenderTests : IDisposable
{
    private readonly string _root = Path.Combine(Path.GetTempPath(), "sd-rpa-send-" + Guid.NewGuid().ToString("N"));

    public void Dispose()
    {
        if (Directory.Exists(_root))
        {
            Directory.Delete(_root, recursive: true);
        }
    }

    [Fact]
    public void Hdr_output_change_sends_m_HdrOutput_as_an_integer()
    {
        var document = RenderPipelineAssetLocator.LoadOrCreate(_root);
        var channel = new FakeRuntimeChannel(connected: true);
        using var sender = new RenderPipelineAssetEditSender(document, channel);

        new UndoStack().Execute(RenderPipelineAssetCommands.Set(document, "HdrOutput", v => v with { HdrOutput = 1 }));

        var body = Assert.Single(channel.SentEnvelopes).Body;
        Assert.Equal("m_HdrOutput", (string?)body["path"]);
        Assert.Equal(1, (int)body["value"]!);
    }

    [Fact]
    public void Edit_and_undo_send_doc_patch_with_meta_guid()
    {
        var document = RenderPipelineAssetLocator.LoadOrCreate(_root);
        var guid = RenderPipelineAssetSyncSource.GuidOf(document)!;
        var channel = new FakeRuntimeChannel(connected: true);
        using var sender = new RenderPipelineAssetEditSender(document, channel);
        var undo = new UndoStack();

        undo.Execute(RenderPipelineAssetCommands.Set(document, "Hdr", v => v with { Hdr = false }));
        undo.Undo();

        Assert.Equal(2, channel.SentEnvelopes.Count);
        Assert.All(channel.SentEnvelopes, e => Assert.Equal(DocPatch.MessageType, e.Type));
        var first = channel.SentEnvelopes[0].Body;
        Assert.Equal(guid, (string?)first["guid"]);
        Assert.Equal("m_Hdr", (string?)first["path"]);
        Assert.False((bool)first["value"]!);
        Assert.True((bool)channel.SentEnvelopes[1].Body["value"]!);
    }

    [Fact]
    public void Reference_change_sends_doc_set_with_yaml()
    {
        var document = RenderPipelineAssetLocator.LoadOrCreate(_root);
        var channel = new FakeRuntimeChannel(connected: true);
        using var sender = new RenderPipelineAssetEditSender(document, channel);
        var undo = new UndoStack();

        undo.Execute(RenderPipelineAssetCommands.Set(document, "Profile", v => v with { DefaultVolumeProfile = null }));

        var envelope = Assert.Single(channel.SentEnvelopes);
        Assert.Equal(DocSet.MessageType, envelope.Type);
        Assert.Equal(RenderPipelineAssetSyncSource.Kind, (string?)envelope.Body["kind"]);
        Assert.Contains("m_DefaultVolumeProfile: {fileID: 0}", (string?)envelope.Body["body"], StringComparison.Ordinal);
    }
}
