using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// Material（Lit）の Inspector（補助）: 行の並び、Alpha Clipping で Threshold、値の変更が Undo に 1 つ積まれて未保存になる
public class LitMaterialInspectorViewModelTests
{
    private static LitMaterialInspectorViewModel Create(out MaterialDocument material, out UndoStack undo)
    {
        material = MaterialDocument.CreateLit("Floor_Lit");
        undo = new UndoStack();
        return new LitMaterialInspectorViewModel(material, undo);
    }

    [Fact]
    public void Rows_follow_the_S09_order()
    {
        var inspector = Create(out _, out _);

        Assert.Equal(
            ["Shader", "Surface Type", "Alpha Clipping", "Double Sided", "Base Map", "Metallic Map", "Smoothness", "Normal Map", "Occlusion Map", "Emission"],
            inspector.VisibleRows.Select(row => row.Label));
        Assert.Equal(["Surface Options", "Surface Inputs"], inspector.Sections.Select(section => section.Title));
        Assert.Equal("Floor_Lit (Material)", inspector.Header);
        Assert.Equal(["Lit", "MToon", "Particles/Unlit", "Particles/Lit"], inspector.Shader.Choices);
    }

    [Fact]
    public void Threshold_row_appears_only_with_alpha_clipping()
    {
        var inspector = Create(out _, out _);
        var alphaClipping = inspector.Sections[0].Rows.OfType<MaterialToggleRowViewModel>().First(row => row.Label == "Alpha Clipping");

        alphaClipping.IsChecked = true;

        var labels = inspector.VisibleRows.Select(row => row.Label).ToList();
        Assert.Equal("Threshold", labels[labels.IndexOf("Alpha Clipping") + 1]);
        alphaClipping.IsChecked = false;
        Assert.DoesNotContain("Threshold", inspector.VisibleRows.Select(row => row.Label));
    }

    [Fact]
    public void Changing_smoothness_pushes_one_undo_and_marks_the_material_dirty()
    {
        var inspector = Create(out var material, out var undo);
        var smoothness = inspector.Sections[1].Rows.OfType<MaterialSliderRowViewModel>().Single(row => row.Label == "Smoothness");
        Assert.Equal(0.5f, smoothness.Value);

        smoothness.Value = 0.8f;

        Assert.Equal(1, undo.UndoCount);
        Assert.True(material.IsDirty);
        Assert.Equal("Floor_Lit* (Material)", inspector.Header);
        undo.Undo();
        Assert.Equal(0.5f, material.GetFloat("_Smoothness"));
        Assert.Equal(0.5f, smoothness.Value);
        undo.Redo();
        Assert.Equal(0.8f, material.GetFloat("_Smoothness"));
    }

    [Fact]
    public void A_slider_drag_is_one_undo()
    {
        var inspector = Create(out var material, out var undo);
        var smoothness = inspector.Sections[1].Rows.OfType<MaterialSliderRowViewModel>().Single(row => row.Label == "Smoothness");

        smoothness.BeginDrag();
        smoothness.Value = 0.6f;
        smoothness.Value = 0.7f;
        smoothness.Value = 0.9f;
        smoothness.EndDrag();

        Assert.Equal(1, undo.UndoCount);
        Assert.Equal(0.9f, material.GetFloat("_Smoothness"));
        undo.Undo();
        Assert.Equal(0.5f, material.GetFloat("_Smoothness"));
    }

    [Fact]
    public void Double_sided_writes_Cull_Off_and_surface_type_writes_an_integer()
    {
        var inspector = Create(out var material, out _);
        var doubleSided = inspector.Sections[0].Rows.OfType<MaterialToggleRowViewModel>().Single(row => row.Label == "Double Sided");
        var surface = inspector.Sections[0].Rows.OfType<MaterialChoiceRowViewModel>().Single();
        Assert.False(doubleSided.IsChecked);

        doubleSided.IsChecked = true;
        surface.SelectedIndex = 1;

        Assert.Equal(0f, material.GetFloat("_Cull"));
        Assert.Equal(1f, material.GetFloat("_Surface"));
        Assert.True(doubleSided.IsChecked);
        Assert.Equal(["Opaque", "Transparent"], surface.Choices);
    }

    [Fact]
    public void Assigning_a_texture_and_a_color_are_undoable()
    {
        var inspector = Create(out var material, out var undo);
        var baseMap = inspector.Sections[1].Rows.OfType<MaterialTextureRowViewModel>().Single(row => row.Label == "Base Map");
        Assert.Equal("None (Texture2D)", baseMap.DisplayText);
        var guid = AssetGuid.NewId();

        baseMap.Assign(new AssetDragData(guid, AssetDragData.MainAssetFileId, "Texture2D"));
        baseMap.ColorText = "#FF8000";

        Assert.Equal(new MaterialTexture(guid.ToString(), 2800000), material.GetTexture("_BaseMap"));
        Assert.Equal(2, undo.UndoCount);
        Assert.Equal("#FF8000", baseMap.ColorText);
        undo.Undo();
        undo.Undo();
        Assert.True(material.GetTexture("_BaseMap").IsNone);
        Assert.Equal(new MaterialColor(1, 1, 1, 1), material.GetColor("_BaseColor"));
    }
}
