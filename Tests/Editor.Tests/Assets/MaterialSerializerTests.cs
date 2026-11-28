using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Commands;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// Material（Lit）の Inspector（補助）: .mat の往復の完全一致、知らないプロパティの書き戻し、C++ の MaterialLoaderTests と同じ値、未保存の印と保存
public sealed class MaterialSerializerTests : IDisposable
{
    private readonly string _folder = Path.Combine(Path.GetTempPath(), "sd-material-" + Guid.NewGuid().ToString("N"));

    public MaterialSerializerTests()
    {
        Directory.CreateDirectory(_folder);
    }

    public void Dispose()
    {
        Directory.Delete(_folder, recursive: true);
    }

    private static string KnownLit()
    {
        return RepoFile.Read("Tests/Data/Material/known_lit.mat").Replace("\r\n", "\n", StringComparison.Ordinal);
    }

    [Fact]
    public void Material_round_trips_byte_for_byte()
    {
        var material = MaterialDocument.CreateLit("Floor_Lit");
        material.SetFloat("_Smoothness", 0.75f);
        material.SetColor("_BaseColor", new MaterialColor(0.8f, 0.4f, 0.2f, 1f));
        var yaml = MaterialSerializer.Write(material);

        var reloaded = MaterialSerializer.Read(yaml);

        Assert.Equal(0.75f, reloaded.GetFloat("_Smoothness"));
        Assert.Equal(new MaterialColor(0.8f, 0.4f, 0.2f, 1f), reloaded.GetColor("_BaseColor"));
        Assert.Equal(yaml, MaterialSerializer.Write(reloaded));
    }

    [Fact]
    public void Reads_the_same_values_as_the_runtime_loader()
    {
        var material = MaterialSerializer.Read(KnownLit());

        Assert.Equal(1.0f, material.GetFloat("_Metallic"));
        Assert.Equal(0.25f, material.GetFloat("_Smoothness"));
        Assert.Equal(0.75f, material.GetFloat("_BumpScale"));
        Assert.Equal(0.5f, material.GetFloat("_OcclusionStrength"));
        Assert.Equal(0.4f, material.GetFloat("_Cutoff"));
        Assert.Equal(new MaterialColor(0.8f, 0.4f, 0.2f, 1f), material.GetColor("_BaseColor"));
        Assert.Equal(new MaterialColor(0.1f, 0.2f, 0.3f, 1f), material.GetColor("_EmissionColor"));
        Assert.Equal(new MaterialTexture("7f1a0000000000000000000000000001", 2800000), material.GetTexture("_BaseMap"));
        Assert.True(material.GetTexture("_BumpMap").IsNone);
    }

    [Fact]
    public void A_file_in_the_Unity_form_is_written_back_unchanged()
    {
        var yaml = KnownLit();

        Assert.Equal(yaml, MaterialSerializer.Write(MaterialSerializer.Read(yaml)));
    }

    [Fact]
    public void Unknown_properties_and_entries_are_written_back()
    {
        var yaml = KnownLit()
            .Replace("    - _Cull: 0\n", "    - _Cull: 0\n    - _FutureFloat: 3\n", StringComparison.Ordinal)
            .Replace("  m_ShaderKeywords: _NORMALMAP\n", "  m_ShaderKeywords: _NORMALMAP\n  m_CustomRenderQueue: 2450\n", StringComparison.Ordinal);
        var material = MaterialSerializer.Read(yaml);

        material.SetFloat("_Smoothness", 0.9f);
        var written = MaterialSerializer.Write(material);

        Assert.Contains("    - _FutureFloat: 3\n", written, StringComparison.Ordinal);
        Assert.Contains("  m_CustomRenderQueue: 2450\n", written, StringComparison.Ordinal);
        Assert.Contains("    - _Smoothness: 0.9\n", written, StringComparison.Ordinal);
        Assert.Equal(3f, MaterialSerializer.Read(written).GetFloat("_FutureFloat"));
    }

    [Fact]
    public void A_missing_property_reads_as_the_Lit_default()
    {
        var material = MaterialSerializer.Read(KnownLit().Replace("    - _OcclusionStrength: 0.5\n", string.Empty, StringComparison.Ordinal));

        Assert.Equal(1f, material.GetFloat("_OcclusionStrength"));
        Assert.Equal(0f, material.GetFloat("_NotAProperty"));
    }

    [Fact]
    public void Editing_marks_the_material_dirty_and_saving_clears_it()
    {
        var path = Path.Combine(_folder, "Floor_Lit.mat");
        MaterialDocument.CreateLit("Floor_Lit", path).Save();
        var material = MaterialSerializer.Load(path);
        var undo = new UndoStack();
        Assert.False(material.IsDirty);

        undo.Execute(new SetMaterialPropertyCommand(material, new FloatChange("_Smoothness", 0.8f)));

        Assert.True(material.IsDirty);
        Assert.Equal("Floor_Lit*", material.DisplayName);
        material.Save();
        Assert.False(material.IsDirty);
        Assert.Equal(0.8f, MaterialSerializer.Load(path).GetFloat("_Smoothness"));
    }

    [Fact]
    public void The_dirty_tracker_saves_a_material_from_the_store()
    {
        MaterialDocument.CreateLit("Sample", Path.Combine(_folder, "Sample.mat")).Save();
        var tracker = new DirtyAssetTracker();
        var store = new MaterialStore(_folder, tracker);
        var material = store.Open("Sample.mat");
        Assert.Same(material, store.Open("Sample.mat"));

        new UndoStack().Execute(new SetMaterialPropertyCommand(material, new FloatChange("_Metallic", 1f)));

        Assert.True(tracker.HasDirty);
        tracker.SaveAll();
        Assert.False(tracker.HasDirty);
        Assert.Equal(1f, MaterialSerializer.Load(Path.Combine(_folder, "Sample.mat")).GetFloat("_Metallic"));
    }

    [Fact]
    public void A_document_that_is_not_a_Material_is_rejected()
    {
        Assert.Throws<MaterialException>(() => MaterialSerializer.Read("%YAML 1.1\n--- !u!1 &1\nGameObject:\n  m_Name: x\n"));
    }

    [Fact]
    public void The_test_data_Floor_Lit_is_in_the_written_form()
    {
        var yaml = RepoFile.Read("Tests/Data/Inspector/Floor_Lit.mat").Replace("\r\n", "\n", StringComparison.Ordinal);

        Assert.Equal(yaml, MaterialSerializer.Write(MaterialSerializer.Read(yaml)));
        Assert.Equal(MaterialSerializer.Write(MaterialDocument.CreateLit("Floor_Lit")), yaml);
    }
}
