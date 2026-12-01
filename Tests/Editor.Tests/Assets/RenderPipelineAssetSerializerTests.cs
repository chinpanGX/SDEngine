using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// Render Pipeline Asset の Inspector: Render Pipeline Asset の読み書きの往復が完全に一致し、知らない項目を保ち、既定のファイルを書く
public sealed class RenderPipelineAssetSerializerTests : IDisposable
{
    private readonly string _root = Path.Combine(Path.GetTempPath(), "sd-rpa-" + Guid.NewGuid().ToString("N"));

    public void Dispose()
    {
        if (Directory.Exists(_root))
        {
            Directory.Delete(_root, recursive: true);
        }
    }

    private static string Known()
    {
        return RepoFile.Read(Path.Combine("Tests", "Data", "RenderPipeline", "known.renderpipeline"));
    }

    [Fact]
    public void Reading_known_file_gives_the_written_values()
    {
        var document = RenderPipelineAssetSerializer.Read(Known(), "known.renderpipeline");

        var values = document.Values;
        Assert.Equal(0.75f, values.RenderScale);
        Assert.Equal(80f, values.ShadowMaxDistance);
        Assert.Equal(2, values.ShadowCascadeCount);
        Assert.Equal(1024, values.ShadowResolution);
        Assert.Equal(16, values.LutSize);
        Assert.True(values.ToonReceiveSsao);
        Assert.False(values.ToonReceiveSsr);
        Assert.Equal("6a0000000000000000000000000000f2", values.DefaultVolumeProfile!.Guid);
        Assert.Equal([new("ToonFeature", true), new("SurfaceCacheGiFeature", false)], values.RendererFeatures);
    }

    // D-EDT-41: enabled の無い要素と、名前だけの古い形の要素は有効として読み、書くときは { name, enabled } の形にする。
    [Fact]
    public void Renderer_features_without_enabled_are_read_as_enabled()
    {
        var text = Known().Replace(
            "  - name: ToonFeature\n    enabled: 1\n  - name: SurfaceCacheGiFeature\n    enabled: 0\n",
            "  - name: ToonFeature\n  - SurfaceCacheGiFeature\n",
            StringComparison.Ordinal);
        Assert.NotEqual(Known(), text);

        var document = RenderPipelineAssetSerializer.Read(text, "known.renderpipeline");

        Assert.Equal([new("ToonFeature", true), new("SurfaceCacheGiFeature", true)], document.Values.RendererFeatures);
        Assert.Contains("  - name: SurfaceCacheGiFeature\n    enabled: 1\n", RenderPipelineAssetSerializer.Write(document), StringComparison.Ordinal);
    }

    [Fact]
    public void Round_trip_of_known_file_is_identical()
    {
        var text = Known();
        var document = RenderPipelineAssetSerializer.Read(text, "known.renderpipeline");

        Assert.Equal(text, RenderPipelineAssetSerializer.Write(document));
    }

    [Fact]
    public void Unknown_keys_are_kept_as_extras()
    {
        var text = Known().Replace("  m_LutSize: 16\n", "  m_LutSize: 16\n  m_Future: 7\n", StringComparison.Ordinal);
        var document = RenderPipelineAssetSerializer.Read(text, "known.renderpipeline");

        Assert.Contains("m_Future: 7", RenderPipelineAssetSerializer.Write(document), StringComparison.Ordinal);
    }

    [Fact]
    public void Hdr_output_defaults_to_off_and_is_written_and_read_as_an_integer()
    {
        var document = RenderPipelineAssetSerializer.Read(Known(), "known.renderpipeline");
        Assert.Equal(0, document.Values.HdrOutput);

        new UndoStack().Execute(RenderPipelineAssetCommands.Set(document, "Set HDR Output", v => v with { HdrOutput = 1 }));
        var text = RenderPipelineAssetSerializer.Write(document);

        Assert.Contains("m_HdrOutput: 1", text, StringComparison.Ordinal);
        Assert.Equal(1, RenderPipelineAssetSerializer.Read(text, "known.renderpipeline").Values.HdrOutput);
    }

    [Fact]
    public void Edited_values_survive_save_and_load_and_undo_clears_dirty()
    {
        var path = Path.Combine(_root, "Assets", "Settings", "A.renderpipeline");
        var document = new RenderPipelineAssetDocument(path);
        var undo = new UndoStack();

        undo.Execute(RenderPipelineAssetCommands.Set(document, "Set HDR", v => v with { Hdr = false, ShadowResolution = 4096 }));
        Assert.True(document.IsDirty);
        document.Save();
        Assert.False(document.IsDirty);

        var loaded = RenderPipelineAssetSerializer.ReadFile(path);
        Assert.False(loaded.Values.Hdr);
        Assert.Equal(4096, loaded.Values.ShadowResolution);

        undo.Undo();
        Assert.True(document.Values.Hdr);
        Assert.True(document.IsDirty);
        undo.Redo();
        Assert.False(document.IsDirty);
    }

    [Fact]
    public void Locator_picks_first_in_ordinal_ignore_case_order()
    {
        var folder = Path.Combine(_root, "Assets", "Settings");
        Directory.CreateDirectory(folder);
        File.WriteAllText(Path.Combine(folder, "b.renderpipeline"), Known());
        File.WriteAllText(Path.Combine(folder, "A.renderpipeline"), Known());

        Assert.Equal("A.renderpipeline", Path.GetFileName(RenderPipelineAssetLocator.Find(_root)));
    }

    [Fact]
    public void Locator_writes_default_file_when_none_exists()
    {
        var document = RenderPipelineAssetLocator.LoadOrCreate(_root);

        Assert.Equal(RenderPipelineAssetLocator.DefaultFileName, Path.GetFileName(document.Path));
        Assert.True(File.Exists(document.Path));
        Assert.Equal(150f, document.Values.ShadowMaxDistance);
        Assert.Equal(4, document.Values.ShadowCascadeCount);
        Assert.Equal(2048, document.Values.ShadowResolution);
    }

    [Fact]
    public void Locator_writes_meta_and_empty_profile_and_sets_reference()
    {
        var document = RenderPipelineAssetLocator.LoadOrCreate(_root);

        var folder = Path.Combine(_root, "Assets", "Settings");
        var meta = MetaFile.Read(File.ReadAllText(document.Path + ".meta"));
        Assert.Equal(MetaFile.NativeFormatImporter, meta.ImporterName);
        Assert.Equal(11400000, meta.MainObjectFileId);
        var profilePath = Path.Combine(folder, RenderPipelineAssetLocator.DefaultProfileFileName);
        Assert.True(File.Exists(profilePath));
        Assert.Contains("components: []", File.ReadAllText(profilePath), StringComparison.Ordinal);
        var profileMeta = MetaFile.Read(File.ReadAllText(profilePath + ".meta"));
        Assert.Equal(MetaFile.NativeFormatImporter, profileMeta.ImporterName);
        Assert.Equal(11400000, profileMeta.MainObjectFileId);
        Assert.Equal(new RenderPipelineAssetReference(11400000, profileMeta.Guid.ToString()), document.Values.DefaultVolumeProfile);
        var reread = RenderPipelineAssetSerializer.ReadFile(document.Path!);
        Assert.Equal(document.Values.DefaultVolumeProfile, reread.Values.DefaultVolumeProfile);
    }

    [Fact]
    public void Locator_warns_when_several_assets_exist()
    {
        var folder = Path.Combine(_root, "Assets", "Settings");
        Directory.CreateDirectory(folder);
        File.WriteAllText(Path.Combine(folder, "b.renderpipeline"), Known());
        File.WriteAllText(Path.Combine(folder, "A.renderpipeline"), Known());
        var warnings = new List<string>();

        var document = RenderPipelineAssetLocator.LoadOrCreate(_root, warnings.Add);

        Assert.Equal("A.renderpipeline", Path.GetFileName(document.Path));
        var warning = Assert.Single(warnings);
        Assert.Contains("A.renderpipeline", warning, StringComparison.Ordinal);
        Assert.Contains("b.renderpipeline", warning, StringComparison.Ordinal);
    }

    [Fact]
    public void Locator_does_not_warn_for_single_asset()
    {
        var folder = Path.Combine(_root, "Assets", "Settings");
        Directory.CreateDirectory(folder);
        File.WriteAllText(Path.Combine(folder, "A.renderpipeline"), Known());
        var warnings = new List<string>();

        RenderPipelineAssetLocator.LoadOrCreate(_root, warnings.Add);

        Assert.Empty(warnings);
    }

    [Fact]
    public void Unknown_keys_keep_their_original_order()
    {
        var text = Known().Replace("  m_LutSize: 16\n", "  m_LutSize: 16\n  m_Future: 7\n", StringComparison.Ordinal)
            .Replace("MonoBehaviour:\n", "MonoBehaviour:\n  m_First: 1\n", StringComparison.Ordinal);
        var document = RenderPipelineAssetSerializer.Read(text, "known.renderpipeline");

        Assert.Equal(text, RenderPipelineAssetSerializer.Write(document));
    }
}
