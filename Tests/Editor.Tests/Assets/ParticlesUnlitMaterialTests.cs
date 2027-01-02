using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// 粒用の光を受けない材質（Particles/Unlit）: .mat の往復、Shader の行での切り替え、値の編集と Undo
public class ParticlesUnlitMaterialTests
{
    private const string TextureGuid = "7f1a0000000000000000000000000001";
    private const string ShaderLine = "  m_Shader: {fileID: 4800000, guid: 0406db5a14f94604a8c57ccfbc9f3b46, type: 3}";
    private static readonly string[] BlendNames = ["alpha", "premultiply", "additive", "multiply"];

    // 見本の .mat（C++ の読み込みのテストと共有する）と同じ値。multiply だけは画像なし。
    private static MaterialDocument Sample(int blend)
    {
        var document = MaterialDocument.CreateParticlesUnlit("unlit_" + BlendNames[blend]);
        document.SetFloat("_Blend", blend);
        document.SetColor("_BaseColor", new MaterialColor(0.5f, 0.25f, 1f, 0.5f));
        document.SetColor("_EmissionColor", new MaterialColor(4f, 2f, 0.5f, 1f));
        if (blend != 3)
        {
            document.SetTexture("_BaseMap", new MaterialTexture(TextureGuid, 2800000));
        }
        return document;
    }

    [Theory]
    [InlineData(0)]
    [InlineData(1)]
    [InlineData(2)]
    [InlineData(3)]
    public void Write_read_write_is_identical_and_matches_the_sample_file(int blend)
    {
        var written = MaterialSerializer.Write(Sample(blend));

        var read = MaterialSerializer.Read(written);
        Assert.Equal(written, MaterialSerializer.Write(read));
        Assert.Equal(RepoFile.Read($"Tests/Data/Particles/unlit_{BlendNames[blend]}.mat"), written);
        Assert.Contains(ShaderLine, written.Split('\n'));
        Assert.Equal(1f, read.GetFloat("_Surface"));
        Assert.Equal(blend, read.GetFloat("_Blend"));
        Assert.Equal(new MaterialColor(0.5f, 0.25f, 1f, 0.5f), read.GetColor("_BaseColor"));
        Assert.Equal(new MaterialColor(4f, 2f, 0.5f, 1f), read.GetColor("_EmissionColor"));
        Assert.Equal(blend == 3 ? MaterialTexture.None : new MaterialTexture(TextureGuid, 2800000), read.GetTexture("_BaseMap"));
    }

    [Fact]
    public void Shader_row_switches_a_lit_material_and_undo_restores_it()
    {
        var root = Path.Combine(Path.GetTempPath(), "sdengine-particles-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try
        {
            var source = MaterialDocument.CreateLit("Lit", Path.Combine(root, "Lit.mat"));
            source.SetFloat("_Smoothness", 0.8f);
            source.SetColor("_BaseColor", new MaterialColor(0.5f, 0.25f, 1f, 1f));
            source.Save();
            var (scene, selection, undo, schema) = InspectorFixture.Create();
            var assetSelection = new Core.Selection.AssetSelectionService();
            var materials = new MaterialStore(root);
            using var inspector = new InspectorViewModel(scene, selection, undo, schema, materials: materials, assetSelection: assetSelection);
            assetSelection.Select("Lit.mat");
            var lit = Assert.IsType<LitMaterialInspectorViewModel>(inspector.Material);
            var document = lit.Document;
            var before = MaterialSerializer.Write(document);

            lit.Shader.SelectedShader = "Particles/Unlit";

            var particles = Assert.IsType<ParticlesUnlitMaterialInspectorViewModel>(inspector.Material);
            Assert.Same(document, particles.Document);
            Assert.Equal("Particles/Unlit", particles.Shader.SelectedShader);
            Assert.Contains(ShaderLine, MaterialSerializer.Write(document).Split('\n'));
            Assert.Equal(1f, document.GetFloat("_Surface"));
            Assert.Equal(0f, document.GetFloat("_Blend"));
            Assert.Contains("- _Blend: 0", MaterialSerializer.Write(document));
            Assert.Equal(new MaterialColor(0.5f, 0.25f, 1f, 1f), document.GetColor("_BaseColor"));
            Assert.Equal(0.8f, document.GetFloat("_Smoothness"));
            Assert.Equal(1, undo.UndoCount);
            var after = MaterialSerializer.Write(document);

            undo.Undo();

            Assert.IsType<LitMaterialInspectorViewModel>(inspector.Material);
            Assert.Equal(before, MaterialSerializer.Write(document));

            undo.Redo();

            Assert.IsType<ParticlesUnlitMaterialInspectorViewModel>(inspector.Material);
            Assert.Equal(after, MaterialSerializer.Write(document));
        }
        finally
        {
            Directory.Delete(root, recursive: true);
        }
    }

    [Fact]
    public void Switching_to_lit_adds_the_lit_properties_and_keeps_the_blend()
    {
        var document = MaterialDocument.CreateParticlesUnlit("Smoke");
        document.SetFloat("_Blend", 2f);
        var undo = new UndoStack();
        using var inspector = new ParticlesUnlitMaterialInspectorViewModel(document, undo);

        inspector.Shader.SelectedShader = "Lit";

        var text = MaterialSerializer.Write(document);
        Assert.Equal(MaterialDocument.CreateLit("x").ShaderGuid, document.ShaderGuid);
        Assert.Contains($"  m_Shader: {{fileID: 4800000, guid: {document.ShaderGuid}, type: 0}}", text.Split('\n'));
        foreach (var name in LitMaterialProperties.TextureNames.Concat(LitMaterialProperties.FloatDefaults.Keys)
                     .Concat(LitMaterialProperties.ColorDefaults.Keys))
        {
            Assert.Contains($"- {name}:", text);
        }
        Assert.Equal(0.5f, document.GetFloat("_Smoothness"));
        Assert.Equal(2f, document.GetFloat("_Blend"));
        Assert.Contains("- _Blend: 2", text);
        Assert.Equal(1f, document.GetFloat("_Surface"));
        Assert.Equal(1, undo.UndoCount);
    }

    [Fact]
    public void Choosing_mtoon_changes_nothing()
    {
        foreach (var (document, name) in new[]
                 {
                     (MaterialDocument.CreateLit("A"), "Lit"),
                     (MaterialDocument.CreateParticlesUnlit("B"), "Particles/Unlit"),
                 })
        {
            var undo = new UndoStack();
            using var inspector = MaterialInspectorRegistry.Create(document, undo);
            var before = MaterialSerializer.Write(document);
            Assert.Equal(["Lit", "MToon", "Particles/Unlit", "Particles/Lit"], inspector.Shader.Choices);

            inspector.Shader.SelectedShader = "MToon";

            Assert.Equal(before, MaterialSerializer.Write(document));
            Assert.Equal(0, undo.UndoCount);
            Assert.Equal(name, inspector.Shader.SelectedShader);
            Assert.False(document.IsDirty);
        }
        Assert.Null(MaterialInspectorRegistry.ChangeFor("MToon"));
        Assert.Null(MaterialInspectorRegistry.ChangeFor("Unknown"));
    }

    [Fact]
    public void Editing_each_row_writes_its_property_and_undo_redo_walk_the_steps()
    {
        var document = MaterialDocument.CreateParticlesUnlit("Smoke");
        var undo = new UndoStack();
        using var inspector = new ParticlesUnlitMaterialInspectorViewModel(document, undo);
        Assert.Equal(["Shader", "Blending Mode", "Base Map", "Emission", "Soft Particles"], inspector.VisibleRows.Select(row => row.Label));
        Assert.Equal(["Shader", "BlendingMode", "BaseMap", "Emission", "SoftParticles"], inspector.VisibleRows.Select(row => row.Id));
        var blending = Assert.IsType<MaterialChoiceRowViewModel>(inspector.Sections[0].Rows[0]);
        Assert.Equal(["Alpha", "Premultiply", "Additive", "Multiply"], blending.Choices);
        var baseMap = Assert.IsType<MaterialTextureRowViewModel>(inspector.Sections[1].Rows[0]);
        var emission = Assert.IsType<MaterialHdrColorRowViewModel>(inspector.Sections[1].Rows[1]);
        Assert.Equal(["Inspector.Material.Emission.R", "Inspector.Material.Emission.G", "Inspector.Material.Emission.B"],
            emission.Components.Select(component => component.AutomationId));
        var texture = AssetGuid.NewId();
        var steps = new List<string> { MaterialSerializer.Write(document) };

        blending.SelectedIndex = 2;
        Assert.Equal(2f, document.GetFloat("_Blend"));
        steps.Add(MaterialSerializer.Write(document));

        baseMap.ColorText = "#FF8000";
        Assert.Equal(new MaterialColor(1f, 128f / 255f, 0f, 1f), document.GetColor("_BaseColor"));
        steps.Add(MaterialSerializer.Write(document));

        baseMap.Assign(new AssetDragData(texture, AssetDragData.MainAssetFileId, "Texture2D"));
        Assert.Equal(new MaterialTexture(texture.ToString(), 2800000), document.GetTexture("_BaseMap"));
        steps.Add(MaterialSerializer.Write(document));

        emission.Components[0].Value = 4f;
        Assert.Equal(new MaterialColor(4f, 0f, 0f, 1f), document.GetColor("_EmissionColor"));
        Assert.Equal(4f, emission.Components[0].Value);
        Assert.Equal("#FF0000", emission.Hex);
        steps.Add(MaterialSerializer.Write(document));

        emission.Components[0].Value = -1f;
        Assert.Equal(new MaterialColor(0f, 0f, 0f, 1f), document.GetColor("_EmissionColor"));
        steps.Add(MaterialSerializer.Write(document));

        emission.Components[1].Value = float.NaN;
        emission.Components[1].Value = float.PositiveInfinity;
        Assert.Equal(5, undo.UndoCount);
        Assert.Equal(steps[3], steps[5]);   // Emission を 0 に戻すと、入れる前の内容と同じ

        for (var step = 4; step >= 0; step--)
        {
            undo.Undo();
            Assert.Equal(steps[step], MaterialSerializer.Write(document));
        }
        Assert.True(document.GetTexture("_BaseMap").IsNone);
        Assert.Equal(new MaterialColor(1f, 1f, 1f, 1f), document.GetColor("_BaseColor"));
        for (var step = 1; step <= 5; step++)
        {
            undo.Redo();
            Assert.Equal(steps[step], MaterialSerializer.Write(document));
        }
    }
}
