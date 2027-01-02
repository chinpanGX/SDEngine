using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Commands;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests;

// Material の編集を DocPatch / DocSet で Runtime へ送る。GUID は横の .meta から読む。
public class MaterialSyncBridgeTests
{
    private const string FloorLit = "Tests/Data/Inspector/Floor_Lit.mat";
    private const string FloorGuid = "6a0000000000000000000000000000f2";

    [Fact]
    public void Material_guid_is_read_from_the_sibling_meta()
    {
        var store = new MaterialStore(RepoFile.Root);

        Assert.Equal(FloorGuid, store.Open(FloorLit).Guid);
        Assert.Null(MaterialStore.ReadGuid("Tests/Data/Inspector/none.mat"));
    }

    [Fact]
    public void One_changed_value_sends_a_doc_patch()
    {
        var store = new MaterialStore(RepoFile.Root);
        var channel = new FakeRuntimeChannel(connected: true);
        using var bridge = new MaterialSyncBridge(store, channel);
        var document = store.Open(FloorLit);
        var undo = new UndoStack();

        undo.Execute(new SetMaterialPropertyCommand(document, new FloatChange("_Metallic", 0.75f)));

        var sent = Assert.Single(channel.SentEnvelopes);
        Assert.Equal(DocPatch.MessageType, sent.Type);
        var patch = sent.ReadBody<DocPatch>();
        Assert.Equal(FloorGuid, patch.Guid);
        Assert.Equal("m_SavedProperties.m_Floats._Metallic", patch.Path);
        Assert.Equal(0.75f, patch.Value!.GetValue<float>());
    }

    [Fact]
    public void Blend_change_sends_a_doc_patch()
    {
        var store = new MaterialStore(RepoFile.Root);
        var channel = new FakeRuntimeChannel(connected: true);
        using var bridge = new MaterialSyncBridge(store, channel);
        var document = store.Open("Tests/Data/Particles/unlit_alpha.mat");

        new UndoStack().Execute(new SetMaterialPropertyCommand(document, new FloatChange("_Blend", 2f)));

        var sent = Assert.Single(channel.SentEnvelopes);
        Assert.Equal(DocPatch.MessageType, sent.Type);
        var patch = sent.ReadBody<DocPatch>();
        Assert.Equal("7f1b0000000000000000000000000001", patch.Guid);
        Assert.Equal("m_SavedProperties.m_Floats._Blend", patch.Path);
        Assert.Equal(2f, patch.Value!.GetValue<float>());
    }

    [Fact]
    public void Soft_particles_changes_send_doc_patches()
    {
        var store = new MaterialStore(RepoFile.Root);
        var channel = new FakeRuntimeChannel(connected: true);
        using var bridge = new MaterialSyncBridge(store, channel);
        var document = store.Open("Tests/Data/Particles/unlit_alpha.mat");
        var undo = new UndoStack();

        foreach (var (name, value) in new[]
                 {
                     ("_SoftParticlesEnabled", 1f), ("_SoftParticlesNearFadeDistance", 0.5f), ("_SoftParticlesFarFadeDistance", 2f),
                 })
        {
            undo.Execute(new SetMaterialPropertyCommand(document, new FloatChange(name, value)));
            AssertSent(name, value);
        }
        foreach (var (name, value) in new[]
                 {
                     ("_SoftParticlesFarFadeDistance", 1f), ("_SoftParticlesNearFadeDistance", 0f), ("_SoftParticlesEnabled", 0f),
                 })
        {
            undo.Undo();
            AssertSent(name, value);
        }

        void AssertSent(string name, float value)
        {
            var sent = Assert.Single(channel.SentEnvelopes);
            Assert.Equal(DocPatch.MessageType, sent.Type);
            var patch = sent.ReadBody<DocPatch>();
            Assert.Equal("7f1b0000000000000000000000000001", patch.Guid);
            Assert.Equal("m_SavedProperties.m_Floats." + name, patch.Path);
            Assert.Equal(value, patch.Value!.GetValue<float>());
            channel.Clear();
        }
    }

    [Fact]
    public void Shader_change_sends_one_doc_set()
    {
        var store = new MaterialStore(RepoFile.Root);
        var channel = new FakeRuntimeChannel(connected: true);
        using var bridge = new MaterialSyncBridge(store, channel);
        var document = store.Open(FloorLit);

        new UndoStack().Execute(new SetMaterialPropertyCommand(
            document, SDEngine.Editor.Core.Inspector.Material.MaterialInspectorRegistry.ChangeFor("Particles/Unlit")!));

        var sent = Assert.Single(channel.SentEnvelopes);
        Assert.Equal(DocSet.MessageType, sent.Type);
        var set = sent.ReadBody<DocSet>();
        Assert.Equal(FloorGuid, set.Guid);
        Assert.Equal(MaterialSerializer.Write(document), set.Body);
        Assert.Contains("guid: 0406db5a14f94604a8c57ccfbc9f3b46, type: 3", set.Body);
    }

    [Fact]
    public void Undo_of_several_values_sends_a_doc_set_with_the_file_yaml()
    {
        var store = new MaterialStore(RepoFile.Root);
        var channel = new FakeRuntimeChannel(connected: true);
        using var bridge = new MaterialSyncBridge(store, channel);
        var document = store.Open(FloorLit);
        var undo = new UndoStack();

        undo.Execute(new SetMaterialPropertyCommand(document, [new FloatChange("_Metallic", 0.5f), new FloatChange("_Smoothness", 0.2f)], "複数"));
        Assert.All(channel.SentEnvelopes, envelope => Assert.Equal(DocPatch.MessageType, envelope.Type));   // 実行は値ごとの DocPatch
        channel.Clear();

        undo.Undo();   // 戻すと複数の値が一度に変わるので DocSet

        var sent = Assert.Single(channel.SentEnvelopes);
        Assert.Equal(DocSet.MessageType, sent.Type);
        var set = sent.ReadBody<DocSet>();
        Assert.Equal(FloorGuid, set.Guid);
        Assert.Equal("Material", set.Kind);
        Assert.Equal(MaterialSerializer.Write(document), set.Body);
    }

    [Fact]
    public void Returning_to_the_saved_content_clears_dirty()
    {
        var store = new MaterialStore(RepoFile.Root);
        var document = store.Open(FloorLit);
        var undo = new UndoStack();
        undo.Execute(new SetMaterialPropertyCommand(document, new FloatChange("_Metallic", 0.75f)));
        Assert.True(document.IsDirty);

        undo.Undo();

        Assert.False(document.IsDirty);
    }

    [Fact]
    public void Full_resend_includes_an_open_material_with_unsaved_edits_only()
    {
        var schema = SampleScenes.LoadSchema();
        var scene = SampleScenes.InspectorBasic(schema);
        var store = new MaterialStore(RepoFile.Root);
        var channel = new FakeRuntimeChannel(connected: true);
        using var session = new SyncSession(
            channel, scene, schema, new MaterialSyncSource(store), new TestTimeProvider(), new SyncSessionOptions());
        var document = store.Open(FloorLit);

        session.StartConnectSync();
        Assert.Empty(channel.Sent<SyncDoc>());   // 開いているだけで未保存の編集が無い Material は、Runtime がファイルから読むので送らない

        channel.Clear();
        new UndoStack().Execute(new SetMaterialPropertyCommand(document, new FloatChange("_Metallic", 0.75f)));
        session.StartConnectSync();

        var doc = Assert.Single(channel.Sent<SyncDoc>());
        Assert.Equal("Material", doc.Kind);
        Assert.Equal(FloorGuid, doc.Guid);
        Assert.Equal(MaterialSerializer.Write(document), doc.Yaml);
    }
}
