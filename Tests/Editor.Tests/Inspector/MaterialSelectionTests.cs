using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Settings;
using Xunit;

namespace SDEngine.Editor.Tests;

// Material（Lit）の Inspector: アセットを選ぶと Inspector に Material が出る（Project のダブルクリックと --select-asset の共有）。エンティティを選ぶと閉じる。
public class MaterialSelectionTests
{
    private const string FloorLit = "Tests/Data/Inspector/Floor_Lit.mat";

    [Fact]
    public void Select_asset_argument_is_read_with_forward_slashes()
    {
        var options = TestSceneOptions.FromArgs(["--test-scene", "a.scene", "--select-asset", "Tests\\Data\\Inspector\\Floor_Lit.mat"]);

        Assert.Equal(FloorLit, options.SelectAsset);
        Assert.Null(TestSceneOptions.FromArgs(["--no-spawn"]).SelectAsset);
        Assert.Throws<ArgumentException>(() => TestSceneOptions.FromArgs(["--select-asset"]));
    }

    [Fact]
    public void Selecting_a_mat_shows_the_material_inspector_and_selecting_an_entity_closes_it()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        var assetSelection = new Core.Selection.AssetSelectionService();
        var materials = new MaterialStore(RepoFile.Root);
        using var inspector = new InspectorViewModel(scene, selection, undo, schema, materials: materials, assetSelection: assetSelection);
        Assert.Null(inspector.Material);

        TestSceneOptions.FromArgs(["--select-asset", FloorLit]).ApplyAssetSelection(assetSelection);

        var lit = Assert.IsType<LitMaterialInspectorViewModel>(inspector.Material);
        Assert.True(inspector.HasMaterial);
        Assert.Equal("Floor_Lit (Material)", lit.Header);
        Assert.Null(inspector.Header);

        selection.Set([entity.Id], entity.Id);

        Assert.Null(inspector.Material);
        Assert.Null(assetSelection.Path);
        Assert.NotNull(inspector.Header);
    }

    [Fact]
    public void A_file_that_cannot_be_read_shows_nothing()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var assetSelection = new Core.Selection.AssetSelectionService();
        using var inspector = new InspectorViewModel(
            scene, selection, undo, schema, materials: new MaterialStore(RepoFile.Root), assetSelection: assetSelection);

        assetSelection.Select("Tests/Data/Inspector/Missing.mat");

        Assert.Null(inspector.Material);
    }
}
