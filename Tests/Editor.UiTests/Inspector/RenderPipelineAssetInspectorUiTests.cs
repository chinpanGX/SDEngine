using Xunit;

namespace SDEngine.Editor.UiTests;

// Render Pipeline Asset の Inspector に、決まった節と項目が、決まった名前と順番で出る（画素は判定しない）。
// 本物の Editor.exe を、Tests/Data/RenderPipeline/known.renderpipeline の使い捨てのコピーで --select-asset 起動する。
public class RenderPipelineAssetInspectorUiTests
{
    private const string Prefix = "Inspector.RenderPipelineAsset.";

    [DesktopFact]
    public void The_inspector_lists_the_sections_and_items_in_order()
    {
        using var folder = TempFolder.Create();
        var source = Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Data", "RenderPipeline", "known.renderpipeline");
        var asset = Path.Combine(folder.Path, "known.renderpipeline");
        File.Copy(source, asset);
        File.Copy(source + ".meta", asset + ".meta");

        using var app = EditorApp.LaunchWithAsset(asset);
        var timeout = TimeSpan.FromSeconds(15);

        Assert.NotNull(app.WaitForElementAnywhere(Prefix + "Title", timeout));
        var order = new[]
        {
            "Section.Rendering", "Rendering Path", "Depth Priming",
            "Section.Quality", "HDR", "HDR Output", "Render Scale", "Upscaler Priority",
            "Section.Shadows", "Max Distance", "Cascade Count", "Resolution",
            "Section.Post-processing", "Grading Mode", "LUT Size",
            "Section.Volumes", "Default Volume Profile",
            "Section.Toon", "Toon: Receive SSAO", "Toon: Receive SSR",
            "Section.Renderer Features", "Renderer Features",
        };
        var tops = new List<double>();
        foreach (var name in order)
        {
            var element = app.FindElementAnywhere(Prefix + name);
            Assert.True(element is not null, $"{name} が無い");
            tops.Add(element.BoundingRectangle.Top);
        }
        for (var i = 1; i < tops.Count; i++)
        {
            Assert.True(tops[i] >= tops[i - 1], $"{order[i]} が {order[i - 1]} より上にある");
        }
        Assert.NotNull(app.FindElementAnywhere(Prefix + "Default Volume Profile.Pick"));
        Assert.NotNull(app.FindElementAnywhere(Prefix + "Renderer Features.Add"));
        app.CloseNormally();
    }

    // トゥーンの描画経路: Renderer Features の追加の一覧に「Toon (MToon)」が出る（Add を UI Automation の Invoke で押す）。
    [DesktopFact]
    public void The_renderer_features_list_offers_toon()
    {
        using var folder = TempFolder.Create();
        var source = Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Data", "RenderPipeline", "known.renderpipeline");
        var asset = Path.Combine(folder.Path, "known.renderpipeline");
        File.Copy(source, asset);
        File.Copy(source + ".meta", asset + ".meta");

        using var app = EditorApp.LaunchWithAsset(asset);
        var timeout = TimeSpan.FromSeconds(15);

        var add = app.WaitForElementAnywhere(Prefix + "Renderer Features.Add", timeout);
        Assert.NotNull(add);
        add.Patterns.Invoke.Pattern.Invoke();
        var option = app.WaitForElementAnywhere(Prefix + "Renderer Features.Option.Toon (MToon)", timeout);
        Assert.NotNull(option);
        // 開いたままのメニューは終了を止めるので、項目を Invoke して閉じる。
        option.Patterns.Invoke.Pattern.Invoke();
        app.CloseNormally();
    }

    // Renderer Features の追加の一覧に「Surface Cache GI」が出る。
    [DesktopFact]
    public void The_renderer_features_list_offers_surface_cache_gi()
    {
        using var folder = TempFolder.Create();
        var source = Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Data", "RenderPipeline", "known.renderpipeline");
        var asset = Path.Combine(folder.Path, "known.renderpipeline");
        File.Copy(source, asset);
        File.Copy(source + ".meta", asset + ".meta");

        using var app = EditorApp.LaunchWithAsset(asset);
        var timeout = TimeSpan.FromSeconds(15);

        var add = app.WaitForElementAnywhere(Prefix + "Renderer Features.Add", timeout);
        Assert.NotNull(add);
        add.Patterns.Invoke.Pattern.Invoke();
        var option = app.WaitForElementAnywhere(Prefix + "Renderer Features.Option.Surface Cache GI", timeout);
        Assert.NotNull(option);
        // 開いたままのメニューは終了を止めるので、項目を Invoke して閉じる。
        option.Patterns.Invoke.Pattern.Invoke();
        app.CloseNormally();
    }
}
