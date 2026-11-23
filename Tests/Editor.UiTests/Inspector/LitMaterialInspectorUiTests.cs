using Xunit;

namespace SDEngine.Editor.UiTests;

/// <summary>仕様書 25_Inspector の S-09（Inspector: Material（Lit））の要素の名前と並び。</summary>
internal static class S09
{
    /// <summary>ヘッダ（アセットの名前と「(Material)」）。</summary>
    public const string Header = "Floor_Lit (Material)";

    /// <summary>行のラベルと見出し（画面の順）。Threshold は図に無いので含めない（Alpha Clipping が有効のときだけ出る行）。</summary>
    public static readonly string[] ExpectedLabels =
    [
        "Shader",
        "Surface Options", "Surface Type", "Alpha Clipping", "Double Sided",
        "Surface Inputs", "Base Map", "Metallic Map", "Smoothness", "Normal Map", "Occlusion Map", "Emission",
    ];
}

// 受け入れ条件（FR-INS-08）: S-09 の要素が、仕様書の S-09 の並びと名前で存在する（画素は判定しない）。
// 本物の Editor.exe を --test-scene Tests/Scenes/inspector_basic.scene --select-asset Tests/Data/Inspector/Floor_Lit.mat で起動する（D-PH-37）。
public class LitMaterialInspectorUiTests
{
    private const string Scene = "Tests/Scenes/inspector_basic.scene";
    private const string Asset = "Tests/Data/Inspector/Floor_Lit.mat";

    [DesktopFact]
    public void S09_elements_exist_in_order_with_their_names()
    {
        using var app = EditorApp.Launch(testScene: Scene, selectAsset: Asset);
        var inspector = app.Inspector();

        Assert.Equal([S09.Header], inspector.ComponentHeaders());
        Assert.Equal(S09.ExpectedLabels, inspector.RowLabels("Material"));
        Assert.True(inspector.Exists("Inspector.Material.Shader"));
        Assert.True(inspector.Exists("Inspector.Material.SurfaceType"));
        Assert.True(inspector.Exists("Inspector.Material.AlphaClipping"));
        Assert.True(inspector.Exists("Inspector.Material.DoubleSided"));
        Assert.True(inspector.Exists("Inspector.Material.BaseMap"));
        Assert.True(inspector.Exists("Inspector.Material.MetallicMap"));
        Assert.True(inspector.Exists("Inspector.Material.Smoothness"));
        Assert.True(inspector.Exists("Inspector.Material.NormalMap"));
        Assert.True(inspector.Exists("Inspector.Material.OcclusionMap"));
        Assert.True(inspector.Exists("Inspector.Material.Emission"));
        // Alpha Clipping が外れているので、Threshold の行は出ない
        Assert.False(inspector.Exists("Inspector.Material.Threshold"));
        app.CloseNormally();
    }

    [DesktopFact]
    public void Threshold_appears_when_alpha_clipping_is_turned_on()
    {
        using var app = EditorApp.Launch(testScene: Scene, selectAsset: Asset);
        var inspector = app.Inspector();
        Assert.False(inspector.Exists("Inspector.Material.Threshold"));

        inspector.Toggle("Inspector.Material.AlphaClipping");

        Assert.True(inspector.Exists("Inspector.Material.Threshold"));
        app.CloseNormally();
    }
}
