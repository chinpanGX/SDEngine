using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-TOON-07: MToon の Inspector の行と、変更 1 回で Undo 1 つ
public sealed class MToonMaterialInspectorViewModelTests : IDisposable
{
    private readonly string _dir = Directory.CreateTempSubdirectory("mtoonvm").FullName;

    public void Dispose() => Directory.Delete(_dir, true);

    private (MToonMaterialInspectorViewModel View, VrmMaterialOverrides Doc, UndoStack Undo) Create()
    {
        var doc = new VrmMaterialOverrides(VrmMaterialOverridesTests.CreateVrm(_dir));
        var undo = new UndoStack();
        return (new MToonMaterialInspectorViewModel(doc, 0, undo), doc, undo);
    }

    [Fact]
    public void Every_spec_row_is_shown_in_section_order()
    {
        var (view, _, _) = Create();

        Assert.Equal(MToonMaterialProperties.Sections.Select(s => s.Title), view.Sections.Select(s => s.Title));
        Assert.Equal(MToonMaterialProperties.Sections.Sum(s => s.Rows.Count), view.Sections.Sum(s => s.Rows.Count));
        Assert.Equal("Face (Material, MToon)", view.Header);
        Assert.Contains("later", view.UvAnimationNote);
    }

    [Fact]
    public void One_change_is_one_undo_and_one_document_event()
    {
        var (view, doc, undo) = Create();
        var events = 0;
        doc.ValueChanged += (_, _) => events++;
        var row = view.Sections.SelectMany(s => s.Rows).OfType<MToonSliderRowViewModel>().First(r => r.Id == "ShadingToony");

        row.Value = 0.2f;

        Assert.Equal(1, events);
        Assert.Equal(1, undo.UndoCount);
        Assert.Equal(0.2f, row.Value);
        undo.Undo();
        Assert.Equal(0.5f, row.Value);
        Assert.False(row.IsOverridden);
    }

    [Fact]
    public void Color_row_keeps_alpha_and_choice_row_clamps()
    {
        var (view, doc, _) = Create();
        var rows = view.Sections.SelectMany(s => s.Rows).ToList();
        var color = rows.OfType<MToonColorRowViewModel>().First(r => r.Id == "ShadeColor");
        var choice = rows.OfType<MToonChoiceRowViewModel>().First(r => r.Id == "AlphaMode");

        color.ColorText = "#FF0000";
        choice.SelectedIndex = 9;
        choice.SelectedIndex = 2;

        Assert.Equal([1f, 0f, 0f, 1f], doc.Get(0, "shadeColorFactor"));
        Assert.Equal([2f], doc.Get(0, "alphaMode"));
    }
}
