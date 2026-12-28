using System.Text.Json.Nodes;
using SDEngine.Editor.Cli;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Scripts;
using SDEngine.Editor.Tests.Scripts;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

/// <summary><c>build player</c>: ゲームの一式に写すもの、写さないもの、失敗の扱い。</summary>
[Collection(RenderLauncherCollection.Name)]
public sealed class BuildVerbsTests : IDisposable
{
    private const string Scene = "Assets/Scenes/main.scene";

    private static readonly string[] s_gameFiles =
    [
        "Runtime.exe", "SDEngine.dll", "ThirdPartyNotices.txt", "dxcompiler.dll", "dxil.dll", "WinPixEventRuntime.dll",
        "D3D12/D3D12Core.dll", "Shaders/Triangle.hlsl", "Shaders/PostProcess/Uber.hlsl",
        "Resources/PostProcess/FilmGrain/Thin1.png", "Fonts/MaterialSymbolsOutlined.ttf",
        "Resources/Fonts/NotoSansJP-Regular.ttf", "Resources/Fonts/NotoSansJP-OFL.txt",
    ];

    private static readonly string[] s_otherFiles =
    [
        "Editor.exe", "Editor.dll", "Editor.Cli.exe", "Editor.Core.dll", "Editor.Mcp.exe", "Editor.deps.json",
        "AvalonDock.dll", "ja/AvalonDock.resources.dll", "VYaml.dll", "CommunityToolkit.Mvvm.dll",
        "ProtocolGen.exe", "ProtocolGen.dll", "schema.json", "Layout/Default.xml",
        "a.pdb", "x.lib", "x.exp", "D3D12/D3D12Core.pdb",
    ];

    private static readonly string[] s_projectFiles =
    [
        "Assets/Fonts/Title.otf", "Assets/Fonts/Title.otf.meta",
        "Assets/Health.cpp", "Assets/Scenes/main.scene", "Assets/Scenes/main.scene.meta",
        "Assets/Tests/GameTests.asmdef", "Assets/Tests/HealthTests.cpp",
    ];

    private readonly ScriptTestProject _project = new();
    private readonly DirectoryInfo _bin = Directory.CreateTempSubdirectory("sd-player-bin");
    private readonly Func<ScriptBuilder> _factory = ScriptVerbs.BuilderFactory;
    private readonly string _runtimeDirectory = RenderVerbs.RuntimeDirectory;

    public BuildVerbsTests()
    {
        foreach (var file in s_gameFiles.Concat(s_otherFiles))
        {
            var path = Path.Combine(_bin.FullName, file);
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            File.WriteAllText(path, file);
        }
        _project.Write("Health.cpp", "int Health() { return 1; }\n");
        _project.Write("Fonts/Title.otf", "font\n");
        _project.Write("Fonts/Title.otf.meta", "meta\n");
        _project.Write("Scenes/main.scene", "scene\n");
        _project.Write("Scenes/main.scene.meta", "meta\n");
        _project.Write("Tests/GameTests.asmdef", """{ "testAssembly": true }""");
        _project.Write("Tests/HealthTests.cpp", "int HealthTests() { return 1; }\n");
        RenderVerbs.RuntimeDirectory = _bin.FullName;
    }

    private string Out => Path.Combine(_project.Root, "Game");

    public void Dispose()
    {
        ScriptVerbs.BuilderFactory = _factory;
        RenderVerbs.RuntimeDirectory = _runtimeDirectory;
        _bin.Delete(true);
        _project.Dispose();
    }

    private CliResult Run(params string[] args)
    {
        using var output = new StringWriter();
        using var error = new StringWriter();
        var code = CliApp.Run([.. args, "--project", _project.Root], output, error);
        return new CliResult(code, output.ToString(), error.ToString());
    }

    private CliResult BuildPlayer() => Run("build", "player", Scene, "--out", "Game");

    private void UseEngineStub()
    {
        var environment = _project.CreateEngineStub();
        ScriptVerbs.BuilderFactory = () => new ScriptBuilder(ScriptTestProject.Locator, environment,
            new ScriptSchemaGenerator("Runtime.exe", (_, _) => new ToolResult(0, "")));
    }

    /// <summary>一式のファイルの相対パスの一覧が、<paramref name="expected"/> と完全に一致するか。</summary>
    private void AssertPackage(IEnumerable<string> expected)
    {
        var actual = Directory.GetFiles(Out, "*", SearchOption.AllDirectories)
            .Select(f => Path.GetRelativePath(Out, f).Replace('\\', '/'));
        Assert.Equal(expected.Order(StringComparer.Ordinal), actual.Order(StringComparer.Ordinal));
    }

    private void AssertStartScene()
    {
        var player = JsonNode.Parse(File.ReadAllText(Path.Combine(Out, "player.json")))!;
        Assert.Equal(Scene, (string?)player["startScene"]);
    }

    private void WriteList(params (bool Enabled, string Path)[] rows)
    {
        var document = new EditorBuildSettingsDocument(
            scenes: [.. rows.Select(row => new EditorBuildSettingsScene(row.Enabled, row.Path, AssetGuid.NewId()))]);
        _project.Write("Settings/EditorBuildSettings.asset", EditorBuildSettingsSerializer.Write(document));
    }

    /// <summary>オフの off、オンの second と main の一覧と、そのシーンのファイル。</summary>
    private void WriteThreeSceneList()
    {
        _project.Write("Scenes/off.scene", "scene\n");
        _project.Write("Scenes/second.scene", "scene\n");
        WriteList((false, "Assets/Scenes/off.scene"), (true, "Assets/Scenes/second.scene"), (true, Scene));
    }

    private void AssertPlayerJson(string startScene, params string[] scenes)
    {
        var player = JsonNode.Parse(File.ReadAllText(Path.Combine(Out, "player.json")))!;
        Assert.Equal(startScene, (string?)player["startScene"]);
        Assert.Equal(scenes, player["scenes"]!.AsArray().Select(s => (string?)s));
    }

    /// <summary>ビルドせずに終了コード 1 で終わり、<c>--out</c> を作らず、文に <paramref name="expected"/> を含むか。</summary>
    private void AssertRejected(string expected, params string[] scene)
    {
        ScriptVerbs.BuilderFactory = () => throw new InvalidOperationException("入力の誤りでは、ビルドしない");

        var result = Run(["build", "player", .. scene, "--out", "Game"]);

        Assert.Equal(1, result.ExitCode);
        Assert.Contains(expected, result.Error);
        Assert.False(Directory.Exists(Out));
    }

    private void WriteKeepFile()
    {
        Directory.CreateDirectory(Out);
        File.WriteAllText(Path.Combine(Out, "keep.txt"), "keep");
    }

    private void AssertOnlyKeepFile()
    {
        var entry = Assert.Single(Directory.GetFileSystemEntries(Out));
        Assert.Equal("keep.txt", Path.GetFileName(entry));
        Assert.Equal("keep", File.ReadAllText(entry));
    }

    [Fact]
    public void Player_copies_exactly_the_game_files()
    {
        UseEngineStub();

        var result = BuildPlayer();

        Assert.True(result.ExitCode == 0, result.Error);
        // テスト用の DLL ができていないと、写さないことを確かめたことにならない。
        Assert.True(File.Exists(Path.Combine(_project.Root, "Library", "TestAssemblies", "GameTests.dll")));
        string[] expected =
            [.. s_gameFiles, .. s_projectFiles, "Library/ScriptAssemblies/Assembly-Cpp.dll", "player.json"];
        AssertPackage(expected);
        // 偽の出力のファイルの中身は自分の相対パスなので、写し先の取り違えも見つかる。
        Assert.All(s_gameFiles, f => Assert.Equal(f, File.ReadAllText(Path.Combine(Out, f))));

        var json = JsonNode.Parse(result.Output)!;
        Assert.True((bool)json["ok"]!);
        Assert.True((bool)json["build"]!["ok"]!);
        Assert.Equal(Out, (string?)json["out"]);
        Assert.Equal(expected.Length - 1, (int)json["files"]!);
        AssertStartScene();
    }

    [Theory]
    [InlineData(@"Assets\Scenes\main.scene", true)]
    [InlineData(@"Assets\Scenes\main.scene", false)]
    [InlineData("assets/Scenes/main.scene", false)]
    public void Player_writes_the_start_scene_relative_to_the_project(string scene, bool absolute)
    {
        UseEngineStub();

        var result = Run("build", "player", absolute ? Path.Combine(_project.Root, scene) : scene, "--out", "Game");

        Assert.True(result.ExitCode == 0, result.Error);
        AssertStartScene();
    }

    [Fact]
    public void Player_warns_about_missing_optional_files()
    {
        UseEngineStub();
        string[] files = ["dxcompiler.dll", "dxil.dll", "WinPixEventRuntime.dll"];
        string[] folders = ["D3D12/", "Resources/", "Fonts/"];
        foreach (var file in files)
        {
            File.Delete(Path.Combine(_bin.FullName, file));
        }
        foreach (var folder in folders)
        {
            Directory.Delete(Path.Combine(_bin.FullName, folder), true);
        }

        var result = BuildPlayer();

        Assert.True(result.ExitCode == 0, result.Error);
        Assert.True((bool)JsonNode.Parse(result.Output)!["ok"]!);
        Assert.All(files.Concat(folders), name => Assert.Contains($"{name} が無いので写さない", result.Error));
        AssertPackage(
        [
            "Runtime.exe", "SDEngine.dll", "ThirdPartyNotices.txt", "Shaders/Triangle.hlsl", "Shaders/PostProcess/Uber.hlsl",
            .. s_projectFiles, "Library/ScriptAssemblies/Assembly-Cpp.dll", "player.json",
        ]);
    }

    [Fact]
    public void Player_without_scripts_copies_no_dll()
    {
        UseEngineStub();
        File.Delete(Path.Combine(_project.AssetsDir, "Health.cpp"));
        Directory.Delete(Path.Combine(_project.AssetsDir, "Tests"), true);

        var result = BuildPlayer();

        Assert.True(result.ExitCode == 0, result.Error);
        Assert.True((bool)JsonNode.Parse(result.Output)!["ok"]!);
        AssertPackage([.. s_gameFiles, "Assets/Fonts/Title.otf", "Assets/Fonts/Title.otf.meta", Scene, Scene + ".meta", "player.json"]);
    }

    [Fact]
    public void Player_keeps_a_non_empty_out()
    {
        UseEngineStub();
        WriteKeepFile();

        var result = BuildPlayer();

        Assert.Equal(1, result.ExitCode);
        Assert.Contains(Out, result.Error);
        AssertOnlyKeepFile();
    }

    [Fact]
    public void Player_keeps_a_file_at_out()
    {
        UseEngineStub();
        File.WriteAllText(Out, "keep");

        var result = BuildPlayer();

        Assert.Equal(1, result.ExitCode);
        Assert.Contains("--out が空のフォルダでない", result.Error);
        Assert.Equal("keep", File.ReadAllText(Out));
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void Player_with_build_errors_creates_nothing(bool nonEmptyOut)
    {
        UseEngineStub();
        _project.Write("Bad.cpp", "int Bad() { int value = \"text\"; return value; }\n");
        if (nonEmptyOut)
        {
            WriteKeepFile();
        }

        var result = BuildPlayer();

        Assert.True(result.ExitCode == 0, result.Error);
        var json = JsonNode.Parse(result.Output)!;
        Assert.False((bool)json["ok"]!);
        Assert.NotEmpty(json["build"]!["errors"]!.AsArray());
        if (nonEmptyOut)
        {
            AssertOnlyKeepFile();
        }
        else
        {
            Assert.False(Directory.Exists(Out));
        }
    }

    [Fact]
    public void Player_skips_visual_tests()
    {
        UseEngineStub();
        _project.Write("VisualTests/pbr/a.scene", "scene\n");
        _project.Write("VisualTests/Data/b.mat", "mat\n");
        _project.Write("VisualTestsExtra/c.txt", "c\n");

        var result = BuildPlayer();

        Assert.True(result.ExitCode == 0, result.Error);
        Assert.False(Directory.Exists(Path.Combine(Out, "Assets", "VisualTests")));
        // 名前の先頭が同じだけのフォルダは、ゲームのアセットなので写す。
        Assert.True(File.Exists(Path.Combine(Out, "Assets", "VisualTestsExtra", "c.txt")));
        Assert.True(File.Exists(Path.Combine(Out, "Assets", "Scenes", "main.scene")));
    }

    [Theory]
    [InlineData("Assets/VisualTests/pbr/a.scene")]
    [InlineData("assets/visualtests/pbr/a.scene")]
    public void Player_rejects_a_visual_test_scene(string scene)
    {
        ScriptVerbs.BuilderFactory = () => throw new InvalidOperationException("入力の誤りでは、ビルドしない");
        _project.Write("VisualTests/pbr/a.scene", "scene\n");

        var result = Run("build", "player", scene, "--out", "Game");

        Assert.Equal(1, result.ExitCode);
        Assert.Contains("Assets/VisualTests/ の中にある", result.Error);
        Assert.False(Directory.Exists(Out));
    }

    [Fact]
    public void Player_rejects_bad_input_before_building()
    {
        ScriptVerbs.BuilderFactory = () => throw new InvalidOperationException("入力の誤りでは、ビルドしない");
        File.WriteAllText(Path.Combine(_project.Root, "outside.scene"), "scene\n");

        Assert.Equal(2, Run("build", "player", Scene).ExitCode);
        Assert.Equal(1, Run("build", "player", "Assets/Scenes/none.scene", "--out", "Game").ExitCode);
        Assert.Equal(1, Run("build", "player", "outside.scene", "--out", "Game").ExitCode);
        Assert.False(Directory.Exists(Out));
    }

    [Theory]
    [InlineData("Runtime.exe")]
    [InlineData("SDEngine.dll")]
    [InlineData("Shaders/")]
    public void Player_rejects_a_missing_required_file(string name)
    {
        ScriptVerbs.BuilderFactory = () => throw new InvalidOperationException("入力の誤りでは、ビルドしない");
        var path = Path.Combine(_bin.FullName, name);
        if (name.EndsWith('/'))
        {
            Directory.Delete(path, true);
        }
        else
        {
            File.Delete(path);
        }

        var result = BuildPlayer();

        Assert.Equal(1, result.ExitCode);
        Assert.Contains($"{name} が無い", result.Error);
        Assert.False(Directory.Exists(Out));
    }

    [Theory]
    [InlineData("Assets/Game")]
    [InlineData("assets/Game")]
    [InlineData("Scenes/../Assets/Game")]
    [InlineData("Assets")]
    public void Player_rejects_an_out_inside_assets(string output)
    {
        ScriptVerbs.BuilderFactory = () => throw new InvalidOperationException("入力の誤りでは、ビルドしない");
        var assets = Path.Combine(_project.Root, "Assets");
        var before = Directory.GetFileSystemEntries(assets, "*", SearchOption.AllDirectories);

        var result = Run("build", "player", Scene, "--out", output);

        Assert.Equal(1, result.ExitCode);
        Assert.Contains("Assets/ の中にある", result.Error);
        Assert.Equal(before, Directory.GetFileSystemEntries(assets, "*", SearchOption.AllDirectories));
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void Player_removes_a_partial_out(bool emptyOutExists)
    {
        UseEngineStub();
        if (emptyOutExists)
        {
            Directory.CreateDirectory(Out);
        }

        const string fontName = "Fonts/MaterialSymbolsOutlined.ttf";
        var font = Path.Combine(_bin.FullName, fontName);
        File.SetAttributes(font, FileAttributes.ReadOnly);
        try
        {
            using (File.Open(Path.Combine(_project.Root, Scene), FileMode.Open, FileAccess.Read, FileShare.None))
            {
                Assert.Equal(1, BuildPlayer().ExitCode);
            }

            Assert.Equal(emptyOutExists, Directory.Exists(Out));
            if (emptyOutExists)
            {
                Assert.Empty(Directory.GetFileSystemEntries(Out));
            }
            var retry = BuildPlayer();
            Assert.True(retry.ExitCode == 0, retry.Error);
            Assert.False(File.GetAttributes(Path.Combine(Out, fontName)).HasFlag(FileAttributes.ReadOnly));
        }
        finally
        {
            // 読み取り専用のままでは、Dispose が一時フォルダを消せない。
            File.SetAttributes(font, FileAttributes.Normal);
        }
    }

    [Fact]
    public void Player_without_a_scene_starts_from_the_first_enabled_row()
    {
        UseEngineStub();
        WriteThreeSceneList();

        var result = Run("build", "player", "--out", "Game");

        Assert.True(result.ExitCode == 0, result.Error);
        AssertPlayerJson("Assets/Scenes/second.scene", "Assets/Scenes/second.scene", Scene);
    }

    [Fact]
    public void Player_with_a_listed_scene_keeps_the_list_order()
    {
        UseEngineStub();
        WriteThreeSceneList();

        var result = Run("build", "player", "assets/scenes/MAIN.scene", "--out", "Game");

        Assert.True(result.ExitCode == 0, result.Error);
        AssertPlayerJson(Scene, "Assets/Scenes/second.scene", Scene);
    }

    [Theory]
    [InlineData("Assets/Scenes/off.scene")]
    [InlineData("Assets/Scenes/other.scene")]
    public void Player_rejects_a_scene_that_is_not_enabled(string scene)
    {
        WriteThreeSceneList();
        _project.Write("Scenes/other.scene", "scene\n");

        AssertRejected(scene, scene);
    }

    [Fact]
    public void Player_without_a_scene_and_a_list_fails()
    {
        AssertRejected("EditorBuildSettings.asset");
    }

    [Fact]
    public void Player_rejects_an_enabled_row_without_a_file()
    {
        WriteList((true, Scene), (true, "Assets/Scenes/gone.scene"));

        AssertRejected("Assets/Scenes/gone.scene", Scene);
    }

    [Fact]
    public void Player_rejects_an_enabled_row_in_visual_tests()
    {
        _project.Write("VisualTests/pbr/a.scene", "scene\n");
        WriteList((true, Scene), (true, "Assets/VisualTests/pbr/a.scene"));

        AssertRejected("Assets/VisualTests/pbr/a.scene", Scene);
    }

    [Fact]
    public void Player_ignores_disabled_rows_when_checking_files()
    {
        UseEngineStub();
        _project.Write("VisualTests/pbr/a.scene", "scene\n");
        WriteList((true, Scene), (false, "Assets/Scenes/gone.scene"), (false, "Assets/VisualTests/pbr/a.scene"));

        var result = BuildPlayer();

        Assert.True(result.ExitCode == 0, result.Error);
        AssertPlayerJson(Scene, Scene);
    }

    [Theory]
    [InlineData(true, "行目")]
    [InlineData(false, "オンのシーンが無い")]
    public void Player_rejects_a_broken_or_empty_list(bool broken, string expected)
    {
        if (broken)
        {
            _project.Write("Settings/EditorBuildSettings.asset", "[broken");
        }
        else
        {
            WriteList((false, Scene));
        }

        AssertRejected(expected);
    }

    [Fact]
    public void Player_without_a_list_writes_only_the_start_scene()
    {
        UseEngineStub();

        var result = BuildPlayer();

        Assert.True(result.ExitCode == 0, result.Error);
        var player = JsonNode.Parse(File.ReadAllText(Path.Combine(Out, "player.json")))!.AsObject();
        Assert.Equal(["startScene", "companyName", "productName", "version"], player.Select(entry => entry.Key));
    }

    [Theory]
    [InlineData("  companyName: 会社\n  productName: ゲーム\n  bundleVersion: 1.2.3\n", "会社", "ゲーム", "1.2.3")]
    [InlineData("  companyName: 会社\n  productName: \"\"\n  bundleVersion: 1.2.3\n", "会社", null, "1.2.3")]
    [InlineData(null, "DefaultCompany", null, "0.1.0")]
    public void BuildPlayer_WritesTheProjectSettings(string? body, string company, string? product, string version)
    {
        UseEngineStub();
        if (body is not null)
        {
            _project.Write("Settings/ProjectSettings.asset", "--- !u!129 &1\nPlayerSettings:\n" + body);
        }

        var result = BuildPlayer();

        Assert.True(result.ExitCode == 0, result.Error);
        var player = JsonNode.Parse(File.ReadAllText(Path.Combine(Out, "player.json")))!;
        Assert.Equal(company, (string?)player["companyName"]);
        Assert.Equal(product ?? Path.GetFileName(_project.Root), (string?)player["productName"]);
        Assert.Equal(version, (string?)player["version"]);
    }

    [Theory]
    [InlineData("PhysicsManager:\n  companyName: A\n", "PlayerSettings")]
    [InlineData("PlayerSettings:\n  companyName: {a: 1}\n", "companyName")]
    public void BuildPlayer_BrokenProjectSettings_FailsBeforeBuild(string body, string expected)
    {
        _project.Write("Settings/ProjectSettings.asset", "--- !u!129 &1\n" + body);

        AssertRejected(expected, Scene);
    }

    [Fact]
    public void Help_json_lists_build_player_and_editor_open()
    {
        var commands = JsonNode.Parse(Run("help", "--json").Output)!["commands"]!.AsArray();

        Assert.Contains(commands, c => (string?)c!["group"] == "editor" && (string?)c["verb"] == "open");
        var player = Assert.Single(commands, c => (string?)c!["group"] == "build" && (string?)c["verb"] == "player")!;
        var argument = Assert.Single(player["arguments"]!.AsArray())!;
        Assert.Equal("scene", (string?)argument["name"]);
        Assert.False((bool)argument["required"]!);
        Assert.Empty(player["options"]!.AsArray());
    }
}
