using Xunit;

namespace SDEngine.Editor.UiTests;

// 受け入れ条件（FR-TOON-07）: VRM の Material（MToon）の Inspector に、仕様書 S-11 の節と行が、名前どおりに存在する（画素は判定しない）。
// 本物の Editor.exe を --test-scene と --select-asset "パス#番号"（VRM の Material のサブアセット）で起動する。
public class MToonMaterialInspectorUiTests
{
    private const string Scene = "Tests/Scenes/inspector_basic.scene";
    private const string Asset = "Tests/Data/Toon/toon_alpha.vrm#0";

    [DesktopFact]
    public void S11_sections_and_rows_exist_with_their_names()
    {
        using var app = EditorApp.Launch(testScene: Scene, selectAsset: Asset);
        var inspector = app.Inspector();
        var labels = inspector.RowLabels("MToon").ToList();

        // 仕様書 S-11 の図の見出しと行を、上から順に並べた全部（実装の表とは別に写した。UV Animation は見出しだけ）。
        string[] expected =
        [
            "Rendering", "Alpha Mode", "Cutoff", "Double Sided", "Transparent ZWrite", "Render Queue Offset",
            "Lighting", "Lit Color", "Shade Color", "Shading Shift", "Shading Toony", "Normal Map",
            "Global Illumination", "GI Equalization",
            "Emission", "Emission",
            "Rim", "MatCap", "Parametric Rim Color", "Rim Fresnel Power", "Rim Lift", "Rim Multiply Texture", "Rim Lighting Mix",
            "Outline", "Outline Width Mode", "Outline Width", "Outline Color", "Outline Lighting Mix",
            "UV Animation (later)",
        ];
        var known = expected.ToHashSet();
        Assert.Equal(expected, labels.Where(known.Contains).ToList());
        Assert.DoesNotContain("Textures", labels);
        Assert.True(inspector.Exists("Inspector.MToon.Shader"));

        foreach (var id in new[] { "LitColor", "ShadeColor", "ShadingShift", "ShadingToony", "Emission", "MatCap", "OutlineWidthMode", "NormalMap", "RimMultiplyTexture", "RenderQueueOffset" })
        {
            Assert.True(inspector.Exists("Inspector.MToon." + id), id);
        }
        app.CloseNormally();
    }
}
