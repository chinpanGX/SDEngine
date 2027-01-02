using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// 粒用の光を受ける材質（Particles/Lit）: .mat の往復、Shader の行での切り替え、値の編集と Undo
public class ParticlesLitMaterialTests
{
    private const string BaseMapGuid = "7f1a0000000000000000000000000001";
    private const string NormalMapGuid = "7f1a0000000000000000000000000002";
    private const string ShaderLine = "  m_Shader: {fileID: 4800000, guid: b7839dad95683814aa64166edc107ae2, type: 3}";
    private static readonly string[] BlendNames = ["alpha", "premultiply", "additive", "multiply"];

    // 見本の .mat（C++ の読み込みのテストと共有する）と同じ値。multiply だけは画像なし。
    private static MaterialDocument Sample(int blend)
    {
        var document = MaterialDocument.CreateParticlesLit("lit_" + BlendNames[blend]);
        document.SetFloat("_Blend", blend);
        document.SetFloat("_Metallic", 0.25f);
        document.SetFloat("_Smoothness", 0.75f);
        document.SetFloat("_BumpScale", 1.5f);
        document.SetColor("_BaseColor", new MaterialColor(0.5f, 0.25f, 1f, 0.5f));
        document.SetColor("_EmissionColor", new MaterialColor(4f, 2f, 0.5f, 1f));
        if (blend != 3)
        {
            document.SetTexture("_BaseMap", new MaterialTexture(BaseMapGuid, 2800000));
            document.SetTexture("_BumpMap", new MaterialTexture(NormalMapGuid, 2800000));
        }
        document.SetFloat("_SoftParticlesEnabled", 1f);
        document.SetFloat("_SoftParticlesNearFadeDistance", 0.5f);
        document.SetFloat("_SoftParticlesFarFadeDistance", 2f);
        return document;
    }

    // .mat の中の項目の行（「- 名前: 値」）を、書かれた順に並べる。画像は値が次の行にあるので、名前だけになる。
    private static string[] Properties(string text) =>
        [.. text.Split('\n').Where(line => line.StartsWith("    - ", StringComparison.Ordinal)).Select(line => line[6..])];

    [Fact]
    public void A_new_material_has_the_default_properties_in_order()
    {
        var document = MaterialDocument.CreateParticlesLit("Smoke");

        var text = MaterialSerializer.Write(document);

        Assert.Equal(
            [
                "_BaseMap:", "_BumpMap:", "_Blend: 0", "_Metallic: 0", "_Smoothness: 0.5", "_BumpScale: 1", "_Surface: 1",
                "_BaseColor: {r: 1, g: 1, b: 1, a: 1}", "_EmissionColor: {r: 0, g: 0, b: 0, a: 1}",
            ],
            Properties(text));
        Assert.Contains(ShaderLine, text.Split('\n'));
        Assert.True(document.GetTexture("_BaseMap").IsNone);
        Assert.True(document.GetTexture("_BumpMap").IsNone);
        Assert.False(document.IsDirty);
    }

    [Theory]
    [InlineData(0)]
    [InlineData(1)]
    [InlineData(2)]
    [InlineData(3)]
    public void Write_read_write_is_identical_and_matches_the_sample_file(int blend)
    {
        var written = MaterialSerializer.Write(Sample(blend));

        Assert.Equal(written, MaterialSerializer.Write(MaterialSerializer.Read(written)));
        Assert.Equal(RepoFile.Read($"Tests/Data/Particles/lit_{BlendNames[blend]}.mat"), written);
    }

    [Theory]
    [InlineData("Lit")]
    [InlineData("Particles/Unlit")]
    public void Switching_shaders_keeps_colors_and_textures_and_one_undo_restores(string other)
    {
        var document = other == "Lit" ? MaterialDocument.CreateLit("M") : MaterialDocument.CreateParticlesUnlit("M");
        var color = new MaterialColor(0.5f, 0.25f, 1f, 0.5f);
        var texture = new MaterialTexture(BaseMapGuid, 2800000);
        document.SetColor("_BaseColor", color);
        document.SetTexture("_BaseMap", texture);
        foreach (var target in new[] { "Particles/Lit", other })
        {
            var undo = new UndoStack();
            using var inspector = MaterialInspectorRegistry.Create(document, undo);
            var before = MaterialSerializer.Write(document);

            inspector.Shader.SelectedShader = target;

            Assert.Equal(target, MaterialInspectorRegistry.NameOf(document.ShaderGuid));
            Assert.Equal(color, document.GetColor("_BaseColor"));
            Assert.Equal(texture, document.GetTexture("_BaseMap"));
            Assert.Equal(1f, document.GetFloat("_Surface"));
            Assert.Equal(0.5f, document.GetFloat("_Smoothness"));
            Assert.Equal(1, undo.UndoCount);
            using var switched = MaterialInspectorRegistry.Create(document, undo);
            Assert.Equal(target == "Particles/Lit", switched is ParticlesLitMaterialInspectorViewModel);
            var after = MaterialSerializer.Write(document);

            undo.Undo();
            Assert.Equal(before, MaterialSerializer.Write(document));
            undo.Redo();
            Assert.Equal(after, MaterialSerializer.Write(document));
        }
    }

    [Fact]
    public void Rows_show_and_write()
    {
        var document = MaterialDocument.CreateParticlesLit("Smoke");
        var undo = new UndoStack();
        using var inspector = new ParticlesLitMaterialInspectorViewModel(document, undo);
        string[] ids = ["Shader", "BlendingMode", "BaseMap", "Metallic", "Smoothness", "NormalMap", "Emission", "SoftParticles"];
        string[] labels = ["Shader", "Blending Mode", "Base Map", "Metallic", "Smoothness", "Normal Map", "Emission", "Soft Particles"];
        Assert.Equal(labels, inspector.VisibleRows.Select(row => row.Label));
        Assert.Equal(ids, inspector.VisibleRows.Select(row => row.Id));
        Assert.Equal(["Surface Options", "Surface Inputs", "Advanced Options"], inspector.Sections.Select(section => section.Title));

        var blending = Assert.IsType<MaterialChoiceRowViewModel>(inspector.Sections[0].Rows[0]);
        Assert.Equal(["Alpha", "Premultiply", "Additive", "Multiply"], blending.Choices);
        var inputs = inspector.Sections[1].Rows;
        var baseMap = Assert.IsType<MaterialTextureRowViewModel>(inputs[0]);
        Assert.True(baseMap.HasColor);
        Assert.False(baseMap.HasScalar);
        var metallic = Assert.IsType<MaterialSliderRowViewModel>(inputs[1]);
        var smoothness = Assert.IsType<MaterialSliderRowViewModel>(inputs[2]);
        foreach (var slider in new[] { metallic, smoothness })
        {
            Assert.Equal(0f, slider.Minimum);
            Assert.Equal(1f, slider.Maximum);
        }
        var normalMap = Assert.IsType<MaterialTextureRowViewModel>(inputs[3]);
        Assert.True(normalMap.HasScalar);
        Assert.False(normalMap.HasColor);
        Assert.Equal(0f, normalMap.ScalarMinimum);
        Assert.Equal(8f, normalMap.ScalarMaximum);
        var emission = Assert.IsType<MaterialHdrColorRowViewModel>(inputs[4]);
        var advanced = inspector.Sections[2].Rows;
        var soft = Assert.IsType<MaterialToggleRowViewModel>(advanced[0]);
        var nearFade = Assert.IsType<MaterialFloatRowViewModel>(advanced[1]);
        var farFade = Assert.IsType<MaterialFloatRowViewModel>(advanced[2]);

        var texture = AssetGuid.NewId();
        var count = 0;
        void Edit(Action edit, Action check)
        {
            var before = MaterialSerializer.Write(document);
            edit();
            check();
            Assert.Equal(++count, undo.UndoCount);
            var after = MaterialSerializer.Write(document);
            undo.Undo();
            Assert.Equal(before, MaterialSerializer.Write(document));
            undo.Redo();
            Assert.Equal(after, MaterialSerializer.Write(document));
        }
        void EditFloat(Action edit, string property, float expected) => Edit(edit, () => Assert.Equal(expected, document.GetFloat(property)));

        EditFloat(() => blending.SelectedIndex = 2, "_Blend", 2f);
        Edit(() => baseMap.ColorText = "#FF8000", () => Assert.Equal(new MaterialColor(1f, 128f / 255f, 0f, 1f), document.GetColor("_BaseColor")));
        EditFloat(() => metallic.Value = 0.25f, "_Metallic", 0.25f);
        EditFloat(() => metallic.Value = 2f, "_Metallic", 1f);
        EditFloat(() => smoothness.Value = 0.75f, "_Smoothness", 0.75f);
        EditFloat(() => smoothness.Value = -1f, "_Smoothness", 0f);
        Edit(() => normalMap.Assign(new AssetDragData(texture, AssetDragData.MainAssetFileId, "Texture2D")),
            () => Assert.Equal(new MaterialTexture(texture.ToString(), 2800000), document.GetTexture("_BumpMap")));
        Assert.True(document.GetTexture("_BaseMap").IsNone);
        EditFloat(() => normalMap.Scalar = 1.5f, "_BumpScale", 1.5f);
        EditFloat(() => normalMap.Scalar = 9f, "_BumpScale", 8f);
        Edit(() => emission.Components[0].Value = 4f, () => Assert.Equal(new MaterialColor(4f, 0f, 0f, 1f), document.GetColor("_EmissionColor")));

        EditFloat(() => soft.IsChecked = true, "_SoftParticlesEnabled", 1f);
        Assert.Equal([.. ids, "SoftNearFade", "SoftFarFade"], inspector.VisibleRows.Select(row => row.Id));
        Assert.Equal([.. labels, "Near Fade", "Far Fade"], inspector.VisibleRows.Select(row => row.Label));
        EditFloat(() => nearFade.Value = 0.5f, "_SoftParticlesNearFadeDistance", 0.5f);
        EditFloat(() => farFade.Value = 2f, "_SoftParticlesFarFadeDistance", 2f);
        EditFloat(() => soft.IsChecked = false, "_SoftParticlesEnabled", 0f);
        Assert.Equal(ids, inspector.VisibleRows.Select(row => row.Id));
    }
}
