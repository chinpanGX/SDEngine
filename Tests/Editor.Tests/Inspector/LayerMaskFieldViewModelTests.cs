using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using Xunit;

namespace SDEngine.Editor.Tests;

// Camera の Volume Mask（FR-INS-05。25_Inspector 3.4 節「LayerMask の選び方」）。
public class LayerMaskFieldViewModelTests
{
    private const uint AllLayers = 0xFFFFFFFFu;

    private static (SDEngine.Editor.Core.Data.SceneDocument Scene, SDEngine.Editor.Core.Data.EntityData Entity, SDEngine.Editor.Core.Undo.UndoStack Undo, LayerMaskFieldViewModel Mask) Create()
    {
        var (scene, entity, undo, camera) = InspectorFixture.ComponentOfNew("Camera");
        return (scene, entity, undo, camera.Field<LayerMaskFieldViewModel>("volumeMask"));
    }

    private static uint Stored(SDEngine.Editor.Core.Data.SceneDocument scene, SDEngine.Editor.Core.Data.EntityData entity)
    {
        return uint.Parse(
            scene.Find(entity.Id)!.FindComponent("Camera")!.Get("volumeMask")!.ToJsonString(), System.Globalization.CultureInfo.InvariantCulture);
    }

    [Fact]
    public void The_default_selects_every_layer()
    {
        var (_, _, _, mask) = Create();

        Assert.Equal(AllLayers, mask.Bits);
        Assert.True(mask.IsEverything);
        Assert.False(mask.IsNothing);
        Assert.Equal("Everything", mask.Summary);
        Assert.All(mask.Layers, layer => Assert.True(layer.IsChecked));
    }

    [Fact]
    public void The_choices_are_the_named_layers_of_the_fixed_list()
    {
        var (_, _, _, mask) = Create();

        Assert.Equal([(0, "Default"), (1, "TransparentFX"), (2, "Ignore Raycast"), (4, "Water"), (5, "UI")],
                     mask.Layers.Select(layer => (layer.Index, layer.Name)));
    }

    [Fact]
    public void Nothing_and_Everything_are_one_undo_step_each()
    {
        var (scene, entity, undo, mask) = Create();

        mask.SelectNothing();
        Assert.Equal(0u, Stored(scene, entity));
        Assert.True(mask.IsNothing);
        Assert.Equal("Nothing", mask.Summary);

        mask.SelectEverything();
        Assert.Equal(AllLayers, Stored(scene, entity));
        Assert.Equal(2, undo.UndoCount);

        undo.Undo();
        Assert.Equal(0u, Stored(scene, entity));
        Assert.True(mask.IsNothing);
    }

    [Fact]
    public void Checking_a_layer_changes_only_its_bit()
    {
        var (scene, entity, undo, mask) = Create();
        mask.SelectNothing();

        mask.Layers.Single(layer => layer.Name == "Default").IsChecked = true;
        mask.Layers.Single(layer => layer.Name == "UI").IsChecked = true;

        Assert.Equal((1u << 0) | (1u << 5), Stored(scene, entity));
        Assert.Equal("Default, UI", mask.Summary);
        Assert.False(mask.Layers.Single(layer => layer.Name == "Water").IsChecked);
        Assert.Equal(3, undo.UndoCount);
    }

    [Fact]
    public void Unchecking_a_layer_of_everything_keeps_the_unnamed_layers_and_shows_mixed()
    {
        var (scene, entity, _, mask) = Create();

        mask.Layers.Single(layer => layer.Name == "Water").IsChecked = false;

        Assert.Equal(AllLayers & ~(1u << 4), Stored(scene, entity));
        Assert.False(mask.IsEverything);
        Assert.Equal("Mixed ...", mask.Summary);
        Assert.True(mask.Layers.Single(layer => layer.Name == "Default").IsChecked);
    }

    [Fact]
    public void Committing_the_same_bits_pushes_nothing()
    {
        var (_, _, undo, mask) = Create();

        mask.Commit(AllLayers);
        mask.Layers.Single(layer => layer.Name == "Default").IsChecked = true;

        Assert.Equal(0, undo.UndoCount);
    }

    [Fact]
    public void The_row_follows_undo()
    {
        var (_, _, undo, mask) = Create();
        var changed = new List<string?>();
        mask.PropertyChanged += (_, e) => changed.Add(e.PropertyName);
        mask.SelectNothing();

        undo.Undo();

        Assert.True(mask.IsEverything);
        Assert.Contains(nameof(LayerMaskFieldViewModel.Summary), changed);
        Assert.All(mask.Layers, layer => Assert.True(layer.IsChecked));
    }
}
