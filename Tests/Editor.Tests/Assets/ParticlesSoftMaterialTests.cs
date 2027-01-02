using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// 粒の材質の Soft Particles: 行の編集、.mat の往復、Undo
public class ParticlesSoftMaterialTests
{
    private const string TextureGuid = "7f1a0000000000000000000000000001";

    private static T Row<T>(ParticlesUnlitMaterialInspectorViewModel inspector, string id) where T : MaterialRowViewModel =>
        Assert.IsType<T>(Assert.Single(inspector.Sections.SelectMany(section => section.Rows), row => row.Id == id));

    [Fact]
    public void Editing_the_rows_matches_the_sample_file_and_undo_restores_it()
    {
        var document = MaterialDocument.CreateParticlesUnlit("soft_alpha");
        document.SetColor("_BaseColor", new MaterialColor(0.5f, 0.25f, 1f, 0.5f));
        document.SetColor("_EmissionColor", new MaterialColor(4f, 2f, 0.5f, 1f));
        document.SetTexture("_BaseMap", new MaterialTexture(TextureGuid, 2800000));
        var before = MaterialSerializer.Write(document);
        var undo = new UndoStack();
        using var inspector = new ParticlesUnlitMaterialInspectorViewModel(document, undo);

        Row<MaterialToggleRowViewModel>(inspector, "SoftParticles").IsChecked = true;
        Row<MaterialFloatRowViewModel>(inspector, "SoftNearFade").Value = 0.5f;
        Row<MaterialFloatRowViewModel>(inspector, "SoftFarFade").Value = 2f;

        var written = MaterialSerializer.Write(document);
        Assert.Equal(written, MaterialSerializer.Write(MaterialSerializer.Read(written)));
        Assert.Equal(RepoFile.Read("Tests/Data/Particles/soft_alpha.mat"), written);

        Assert.Equal(3, undo.UndoCount);
        for (var step = 0; step < 3; step++)
        {
            undo.Undo();
        }
        Assert.Equal(before, MaterialSerializer.Write(document));
    }

    [Fact]
    public void Fade_rows_show_only_when_enabled_and_keep_valid_values()
    {
        var document = MaterialDocument.CreateParticlesUnlit("Smoke");
        var undo = new UndoStack();
        using var inspector = new ParticlesUnlitMaterialInspectorViewModel(document, undo);
        Assert.Equal("Advanced Options", inspector.Sections[^1].Title);
        string[] fades = ["SoftNearFade", "SoftFarFade"];
        Assert.DoesNotContain(inspector.VisibleRows, row => fades.Contains(row.Id));

        Row<MaterialToggleRowViewModel>(inspector, "SoftParticles").IsChecked = true;

        Assert.Equal(["SoftParticles", .. fades], inspector.VisibleRows.Select(row => row.Id).TakeLast(3));
        var near = Row<MaterialFloatRowViewModel>(inspector, "SoftNearFade");
        var far = Row<MaterialFloatRowViewModel>(inspector, "SoftFarFade");
        Assert.Equal(0f, near.Value);
        Assert.Equal(1f, far.Value);

        near.Value = 0.5f;
        near.Value = -1f;
        Assert.Equal(0f, near.Value);
        Assert.Equal(0f, document.GetFloat("_SoftParticlesNearFadeDistance"));

        var text = MaterialSerializer.Write(document);
        var count = undo.UndoCount;
        far.Value = float.NaN;
        far.Value = float.PositiveInfinity;
        far.Value = float.NegativeInfinity;
        Assert.Equal(text, MaterialSerializer.Write(document));
        Assert.Equal(count, undo.UndoCount);

        far.Value = 2.5f;
        Assert.Equal(2.5f, far.Value);
        Assert.Equal(count + 1, undo.UndoCount);
    }
}
