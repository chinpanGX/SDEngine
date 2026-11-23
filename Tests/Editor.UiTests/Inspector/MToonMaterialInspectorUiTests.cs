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

        // 節の見出しは仕様書の順で並ぶ。UV Animation は見出しだけ（後で作る）。
        string[] headings = ["Rendering", "Lighting", "GI", "Emission", "Rim", "Outline", "Textures"];
        var found = headings.Select(h => labels.IndexOf(h)).ToArray();
        Assert.All(found, i => Assert.True(i >= 0));
        Assert.Equal(found.OrderBy(i => i), found);

        // Outline の行名は D-PH-37 の名前。
        string[] outline = ["Outline Width Mode", "Outline Width", "Outline Color", "Outline Lighting Mix"];
        Assert.All(outline, l => Assert.Contains(l, labels));
        Assert.Contains("UV Animation (later)", labels);

        foreach (var id in new[] { "LitColor", "ShadeColor", "ShadingShift", "ShadingToony", "Emission", "MatCap", "OutlineWidthMode", "BaseMap" })
        {
            Assert.True(inspector.Exists("Inspector.MToon." + id), id);
        }
        app.CloseNormally();
    }
}
