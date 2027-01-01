using Xunit;
using SDEngine.Editor.Core.Console;
using SDEngine.Editor.Core.Logging;
using SDEngine.Tests.VisualCapture;

namespace SDEngine.Editor.Tests.VisualCapture;

/// <summary>ビジュアルテストの項目の読み込み（撮り手が使う）。</summary>
public sealed class VisualItemTests
{
    private const string Responses = "\"responses\": []";

    [Fact]
    public void Parse_ReadsShotsInOrderWithDefaultSize()
    {
        var item = VisualItem.Parse(
            "{\"variants\": [{\"name\": \"off\", \"scene\": \"a/off.scene\"}, {\"name\": \"on\", \"scene\": \"a/on.scene\"}], "
            + Responses + "}");

        Assert.Equal([new VisualShot("off", "a/off.scene"), new VisualShot("on", "a/on.scene")], item.Shots);
        Assert.Equal(640, item.Width);
        Assert.Equal(360, item.Height);
    }

    [Fact]
    public void Parse_ReadsSize()
    {
        var item = VisualItem.Parse(
            "{\"width\": 320, \"height\": 200, \"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\"}]}");

        Assert.Equal(320, item.Width);
        Assert.Equal(200, item.Height);
    }

    [Fact]
    public void Parse_ReadsAssetRootsOfCapture()
    {
        var item = VisualItem.Parse(
            "{\"capture\": {\"asset_roots\": [\"Tests/Data/Material\", \"Tests/Data/PostProcess\"]}, "
            + "\"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\"}]}");

        Assert.Equal(["Tests/Data/Material", "Tests/Data/PostProcess"], item.AssetRoots);
        Assert.Null(item.RenderPipelineAsset);
    }

    [Fact]
    public void Parse_ReadsRenderPipelineAssetOfCapture()
    {
        var item = VisualItem.Parse(
            "{\"capture\": {\"render_pipeline_asset\": \"a/b.renderpipeline\"}, "
            + "\"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\"}]}");

        Assert.Equal("a/b.renderpipeline", item.RenderPipelineAsset);
    }

    [Fact]
    public void Parse_ReadsRenderPipelineAssetOfVariant()
    {
        var item = VisualItem.Parse(
            "{\"capture\": {\"render_pipeline_asset\": \"a/b.renderpipeline\"}, "
            + "\"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\", \"render_pipeline_asset\": \"a/c.renderpipeline\"}, "
            + "{\"name\": \"on\", \"scene\": \"a.scene\"}]}");

        Assert.Equal("a/c.renderpipeline", item.Shots[0].RenderPipelineAsset);
        Assert.Null(item.Shots[1].RenderPipelineAsset);
    }

    [Theory]
    // リポジトリの外のフォルダは、ランタイムが黙って無視する。
    [InlineData("{\"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\", \"render_pipeline_asset\": \"../b.renderpipeline\"}]}", "render_pipeline_asset")]
    [InlineData("{\"capture\": {\"asset_roots\": [\"../x\"]}, \"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\"}]}", "asset_roots")]
    [InlineData("{\"capture\": {\"asset_roots\": [\"C:/x\"]}, \"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\"}]}", "asset_roots")]
    [InlineData("{\"capture\": {\"render_pipeline_asset\": \"../b.renderpipeline\"}, \"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\"}]}", "render_pipeline_asset")]
    // 知らない撮り方は、黙って捨てない。
    [InlineData("{\"capture\": {\"frames\": 2}, \"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\"}]}", "frames")]
    // メモリの上の上書きは、エディタの保存と読み込みを通らない。
    [InlineData("{\"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\", \"overrides\": []}]}", "overrides")]
    // 共通のシーンは、上書きとの組でしか意味が無い。
    [InlineData("{\"scene\": \"a.scene\", \"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\"}]}", "scene")]
    [InlineData("{\"variants\": [{\"name\": \"off\"}]}", "scene")]
    [InlineData("{\"variants\": [{\"name\": \"a/b\", \"scene\": \"a.scene\"}]}", "name")]
    [InlineData("{\"variants\": []}", "variants")]
    [InlineData("{}", "variants")]
    // 起動の引数は、エディタの経路では渡せない。黙って捨てずに断る。
    [InlineData("{\"args\": [\"--asset-root\", \"Material\"], \"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\"}]}", "args")]
    public void Parse_RejectsWhatTheEditorPathCannotCapture(string json, string expectedWord)
    {
        var error = Assert.Throws<InvalidDataException>(() => VisualItem.Parse(json));

        Assert.Contains(expectedWord, error.Message);
    }

    [Fact]
    public void Parse_AcceptsEmptyArgs()
    {
        var item = VisualItem.Parse("{\"args\": [], \"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\"}]}");

        Assert.Single(item.Shots);
    }

    [Fact]
    public void Parse_ReadsStepsCapturedInTheSameSession()
    {
        var item = VisualItem.Parse(
            "{\"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\", \"steps\": ["
            + "{\"name\": \"moved\", \"scene\": \"b.scene\"}, "
            + "{\"name\": \"settled\", \"scene\": \"b.scene\", \"settle_stats\": 4}]}]}");

        Assert.Equal([new VisualStep("moved", "b.scene", 0), new VisualStep("settled", "b.scene", 4)], item.Shots[0].Steps);
    }

    [Theory]
    [InlineData("{\"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\", \"steps\": [{\"name\": \"moved\"}]}]}", "scene")]
    [InlineData("{\"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\", \"steps\": [{\"name\": \"a.b\", \"scene\": \"b.scene\"}]}]}", "name")]
    [InlineData("{\"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\", \"steps\": [{\"name\": \"moved\", \"scene\": \"b.scene\", \"settle_stats\": -1}]}]}", "settle_stats")]
    public void Parse_RejectsBrokenSteps(string json, string expectedWord)
    {
        var error = Assert.Throws<InvalidDataException>(() => VisualItem.Parse(json));

        Assert.Contains(expectedWord, error.Message);
    }

    [Fact]
    public void Parse_ReadsPathTracerReference()
    {
        var item = VisualItem.Parse(
            "{\"variants\": [{\"name\": \"low\", \"scene\": \"a.scene\"}, "
            + "{\"name\": \"reference\", \"scene\": \"a.scene\", \"path_tracer_spp\": 256}]}");

        Assert.Null(item.Shots[0].PathTracerSpp);
        Assert.Equal(256, item.Shots[1].PathTracerSpp);
    }

    [Theory]
    [InlineData("{\"variants\": [{\"name\": \"reference\", \"scene\": \"a.scene\", \"path_tracer_spp\": 0}]}")]
    [InlineData("{\"variants\": [{\"name\": \"reference\", \"scene\": \"a.scene\", \"path_tracer_spp\": \"many\"}]}")]
    [InlineData("{\"variants\": [{\"name\": \"reference\", \"scene\": \"a.scene\", \"path_tracer_spp\": 16, \"steps\": [{\"name\": \"moved\", \"scene\": \"b.scene\"}]}]}")]
    public void Parse_RejectsBrokenPathTracerReference(string json)
    {
        var error = Assert.Throws<InvalidDataException>(() => VisualItem.Parse(json));

        Assert.Contains("path_tracer_spp", error.Message);
    }

    [Fact]
    public void Parse_ReadsPlayFrames()
    {
        var item = VisualItem.Parse(
            "{\"variants\": [{\"name\": \"start\", \"scene\": \"a.scene\"}, "
            + "{\"name\": \"settled\", \"scene\": \"a.scene\", \"play_frames\": 300}]}");

        Assert.Null(item.Shots[0].PlayFrames);
        Assert.Equal(300, item.Shots[1].PlayFrames);
    }

    [Theory]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"scene\": \"a.scene\", \"play_frames\": 0}]}")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"scene\": \"a.scene\", \"play_frames\": -1}]}")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"scene\": \"a.scene\", \"play_frames\": 1.5}]}")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"scene\": \"a.scene\", \"play_frames\": \"many\"}]}")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"scene\": \"a.scene\", \"play_frames\": 10, \"steps\": [{\"name\": \"moved\", \"scene\": \"b.scene\"}]}]}")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"scene\": \"a.scene\", \"play_frames\": 10, \"path_tracer_spp\": 16}]}")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"scene\": \"a.scene\", \"play_frames\": 10, \"render_scale\": 0.5}]}")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"builtin_scene\": \"triangle\", \"play_frames\": 10}]}")]
    public void Parse_RejectsBrokenPlayFrames(string json)
    {
        var error = Assert.Throws<InvalidDataException>(() => VisualItem.Parse(json));

        Assert.Contains("play_frames", error.Message);
    }

    [Fact]
    public void Parse_ReadsRenderScaleAndUpscaler()
    {
        var item = VisualItem.Parse(
            "{\"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\", \"render_scale\": 1}, "
            + "{\"name\": \"on\", \"scene\": \"a.scene\", \"render_scale\": 0.75, \"upscaler\": \"taau\"}, "
            + "{\"name\": \"editor\", \"scene\": \"a.scene\"}]}");

        Assert.Equal(1.0, item.Shots[0].RenderScale);
        Assert.Null(item.Shots[0].Upscaler);
        Assert.Equal(0.75, item.Shots[1].RenderScale);
        Assert.Equal("taau", item.Shots[1].Upscaler);
        Assert.Null(item.Shots[2].RenderScale);
    }

    [Theory]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"scene\": \"a.scene\", \"render_scale\": 0}]}", "render_scale")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"scene\": \"a.scene\", \"render_scale\": 1.5}]}", "render_scale")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"scene\": \"a.scene\", \"render_scale\": \"half\"}]}", "render_scale")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"scene\": \"a.scene\", \"render_scale\": 0.5, \"upscaler\": \"bilinear\"}]}", "upscaler")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"scene\": \"a.scene\", \"upscaler\": \"taau\"}]}", "upscaler")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"scene\": \"a.scene\", \"render_scale\": 0.5, \"path_tracer_spp\": 16}]}", "render_scale")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"scene\": \"a.scene\", \"render_scale\": 0.5, \"steps\": [{\"name\": \"moved\", \"scene\": \"b.scene\"}]}]}", "render_scale")]
    public void Parse_RejectsBrokenRenderScale(string json, string expectedWord)
    {
        var error = Assert.Throws<InvalidDataException>(() => VisualItem.Parse(json));

        Assert.Contains(expectedWord, error.Message);
    }

    [Fact]
    public void Parse_ReadsBuiltinScene()
    {
        var item = VisualItem.Parse(
            "{\"variants\": [{\"name\": \"off\", \"builtin_scene\": \"test_triangle_off\"}, "
            + "{\"name\": \"file\", \"scene\": \"a.scene\"}]}");

        Assert.True(item.Shots[0].IsBuiltinScene);
        Assert.Equal("test_triangle_off", item.Shots[0].Scene);
        Assert.False(item.Shots[1].IsBuiltinScene);
    }

    [Theory]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"builtin_scene\": \"test_triangle\", \"scene\": \"a.scene\"}]}")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"builtin_scene\": \"\"}]}")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"builtin_scene\": 3}]}")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"builtin_scene\": \"a/b.scene\"}]}")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"builtin_scene\": \"--frames\"}]}")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"builtin_scene\": \"test_triangle\", \"path_tracer_spp\": 16}]}")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"builtin_scene\": \"test_triangle\", \"render_scale\": 0.5}]}")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"builtin_scene\": \"test_triangle\", \"render_pipeline_asset\": \"a.asset\"}]}")]
    [InlineData("{\"variants\": [{\"name\": \"on\", \"builtin_scene\": \"test_triangle\", \"steps\": [{\"name\": \"moved\", \"scene\": \"b.scene\"}]}]}")]
    public void Parse_RejectsBrokenBuiltinScene(string json)
    {
        var error = Assert.Throws<InvalidDataException>(() => VisualItem.Parse(json));

        Assert.Contains("builtin_scene", error.Message);
    }

    private static string EditorItem(string root = "", string variant = "\"panel\": \"Hierarchy\"", string size = "\"width\": 294, \"height\": 300") =>
        "{\"kind\": \"editor\", \"project\": \"Tests/Data/P\", " + size + root
        + ", \"variants\": [{\"name\": \"default\", \"scene\": \"a.scene\", " + variant + "}]}";

    [Fact]
    public void Parse_ReadsEditorItem()
    {
        var item = VisualItem.Parse(EditorItem(
            variant: "\"panel\": \"Hierarchy\", \"element\": \"HierarchyList\", \"expand\": [\"A\", \"B\"], \"select\": \"C\""));

        Assert.Equal("Tests/Data/P", item.EditorProject);
        Assert.Equal((294, 300), (item.Width, item.Height));
        Assert.Empty(item.Shots);
        var shot = Assert.Single(item.EditorShots);
        Assert.Equal(("default", "a.scene", "Hierarchy", "HierarchyList", "C"), (shot.Name, shot.Scene, shot.Panel, shot.Element, shot.Select));
        Assert.Equal(["A", "B"], shot.Expand);
    }

    [Fact]
    public void Parse_ReadsAnimatorPanel()
    {
        var shot = Assert.Single(VisualItem.Parse(EditorItem(
            variant: "\"panel\": \"Animator\", \"select\": \"Assets/Animation/Hero.controller\"")).EditorShots);

        Assert.Equal(("Animator", "Assets/Animation/Hero.controller"), (shot.Panel, shot.Select));
    }

    [Fact]
    public void Parse_EditorShotDefaultsToWholePanelWithoutSelection()
    {
        var shot = Assert.Single(VisualItem.Parse(EditorItem()).EditorShots);

        Assert.Null(shot.Element);
        Assert.Null(shot.Select);
        Assert.Empty(shot.Expand);
    }

    [Fact]
    public void Parse_RuntimeItemIsNotEditorItem()
    {
        var item = VisualItem.Parse("{\"variants\": [{\"name\": \"off\", \"scene\": \"a.scene\"}]}");

        Assert.Null(item.EditorProject);
        Assert.Empty(item.EditorShots);
        Assert.Single(item.Shots);
    }

    public static TheoryData<string, string> BadEditorItems() => new()
    {
        { EditorItem(variant: "\"element\": \"HierarchyList\""), "panel" },
        { EditorItem(variant: "\"panel\": \"Nope\""), "Nope" },
        { EditorItem(variant: "\"panel\": \"Hierarchy\", \"steps\": []"), "steps" },
        { EditorItem(variant: "\"panel\": \"Hierarchy\", \"expand\": \"A\""), "expand" },
        { EditorItem(size: "\"height\": 300"), "width" },
        { EditorItem(size: "\"width\": 294, \"height\": 0"), "height" },
        { EditorItem(root: ", \"responses\": []"), "responses" },
        { EditorItem().Replace("Tests/Data/P", "../P"), "project" },
        { EditorItem().Replace("\"editor\"", "\"editr\""), "kind" },
    };

    [Theory]
    [MemberData(nameof(BadEditorItems))]
    public void Parse_RejectsBadEditorItem(string json, string expectedWord)
    {
        var error = Assert.Throws<InvalidDataException>(() => VisualItem.Parse(json));

        Assert.Contains(expectedWord, error.Message);
    }

    [Fact]
    public void Parse_ReadsConsoleLinesInOrder()
    {
        var shot = Assert.Single(VisualItem.Parse(EditorItem(
            variant: "\"panel\": \"Console\", \"console_lines\": ["
            + "{\"level\": \"Warning\", \"time\": \"12:00:02\", \"message\": \"first\\nsecond\"}, "
            + "{\"level\": \"Error\", \"time\": \"23:59:59\", \"message\": \"last\"}]")).EditorShots);

        // 画面が出す時刻（ローカル時刻）で比べる。
        Assert.Equal(
            [(LogLevel.Warning, "12:00:02", "first\nsecond"), (LogLevel.Error, "23:59:59", "last")],
            shot.ConsoleLines.Select(line => (line.Level, new ConsoleEntryViewModel(line).TimeText, line.Message)));
    }

    [Fact]
    public void Parse_AcceptsMainToolbar()
    {
        var shot = Assert.Single(VisualItem.Parse(EditorItem(variant: "\"panel\": \"MainToolbar\"")).EditorShots);

        Assert.Equal("MainToolbar", shot.Panel);
        Assert.Empty(shot.ConsoleLines);
    }

    // 誤った準備を黙って捨てると、違う状態の画像が golden の候補になる。
    [Theory]
    [InlineData("\"panel\": \"Console\"", "console_lines")]
    [InlineData("\"panel\": \"Console\", \"console_lines\": []", "console_lines")]
    [InlineData("\"panel\": \"Console\", \"console_lines\": [\"a\"]", "console_lines")]
    [InlineData("\"panel\": \"Hierarchy\", \"console_lines\": [{\"level\": \"Info\", \"time\": \"12:00:00\", \"message\": \"a\"}]", "console_lines")]
    [InlineData("\"panel\": \"Console\", \"console_lines\": [{\"level\": \"Fatal\", \"time\": \"12:00:00\", \"message\": \"a\"}]", "Fatal")]
    [InlineData("\"panel\": \"Console\", \"console_lines\": [{\"level\": \"Info\", \"time\": \"25:00:00\", \"message\": \"a\"}]", "25:00:00")]
    [InlineData("\"panel\": \"Console\", \"console_lines\": [{\"level\": \"Info\", \"time\": \"12:00:00\", \"message\": \"\"}]", "message")]
    [InlineData("\"panel\": \"Console\", \"console_lines\": [{\"level\": \"Info\", \"time\": \"12:00:00\", \"message\": \"a\", \"file\": \"b\"}]", "file")]
    [InlineData("\"panel\": \"Console\", \"select\": \"a\", \"console_lines\": [{\"level\": \"Info\", \"time\": \"12:00:00\", \"message\": \"a\"}]", "select")]
    [InlineData("\"panel\": \"MainToolbar\", \"expand\": [\"a\"]", "expand")]
    public void Parse_RejectsBrokenPanelPreparation(string variant, string expectedWord)
    {
        var error = Assert.Throws<InvalidDataException>(() => VisualItem.Parse(EditorItem(variant: variant)));

        Assert.Contains(expectedWord, error.Message);
    }
}
