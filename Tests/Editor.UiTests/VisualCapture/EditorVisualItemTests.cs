using System.Collections;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.Reflection;
using System.Resources;
using System.Text;
using System.Text.Json.Nodes;
using Xunit;

namespace SDEngine.Editor.UiTests;

/// <summary>エディタの見た目の項目を、本物の VisualCapture.exe で撮り、本物の Runtime.exe --visual-item で判定する。</summary>
public sealed class EditorVisualItemTests
{
    private static readonly Color Selection = Color.FromArgb(0x2C, 0x5D, 0x87);
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(120);

    // 選んだ行の帯の上端。Post Volume は上から 10 行目（1 行目はシーン）、Materials は 5 行目。
    // 上の行の開閉を誤ると、1 行（約 21 px）以上ずれる。
    [Theory]
    [InlineData("hierarchy_tree", 294, 192)]
    [InlineData("project_tree", 200, 86)]
    public void CapturesTreeWithSelectedRow(string item, int width, int selectionTop)
    {
        using var folder = TempFolder.Create();
        Assert.Equal(0, CaptureItem(item, folder.Path));

        using var image = new Bitmap(Path.Combine(folder.Path, "default.png"));
        Assert.Equal(width, image.Width);
        Assert.Equal(96, Math.Round(image.HorizontalResolution));
        var rows = Enumerable.Range(0, image.Height)
            .Where(y => Enumerable.Range(0, image.Width).Count(x => image.GetPixel(x, y) == Selection) > image.Width / 3)
            .ToList();
        Assert.InRange(rows.Count, 18, 26);
        Assert.InRange(rows[0], selectionTop - 4, selectionTop + 4);
        Assert.Equal(0, ReadJson(Path.Combine(folder.Path, "capture.json"))["debug_layer_messages"]!.GetValue<int>());
    }

    // 閉じたヘッダが 3 つ縦に並ぶ。どのヘッダにも、左に名前、右の 50 px にヘルプと ⋮ がある。
    [Fact]
    public void CapturesThreeCollapsedComponentHeaders()
    {
        using var folder = TempFolder.Create();
        Assert.Equal(0, CaptureItem("inspector_header", folder.Path));

        using var image = new Bitmap(Path.Combine(folder.Path, "default.png"));
        Assert.Equal(307, image.Width);
        Assert.InRange(image.Height, 95, 115);
        for (var header = 0; header < 3; header++)
        {
            var top = image.Height * header / 3;
            var bottom = image.Height * (header + 1) / 3;
            Assert.True(CountLight(image, 0, image.Width - 50, top, bottom) >= 100, $"{header} 番目のヘッダに名前が無い");
            Assert.True(CountLight(image, image.Width - 50, image.Width, top, bottom) >= 15, $"{header} 番目のヘッダに右のアイコンが無い");
        }
    }

    // Transform だけが開く。増えるのは Position、Rotation、Scale の 3 行分。
    [Fact]
    public void ExpandOpensOnlyNamedComponent()
    {
        using var folder = TempFolder.Create();
        using var closed = CaptureWith("inspector_header", Path.Combine(folder.Path, "closed"), "Crate");
        using var opened = CaptureWith("inspector_header", Path.Combine(folder.Path, "opened"), "Crate", "Transform");

        Assert.InRange(opened.Height - closed.Height, 40, 120);
    }

    // リソースが無いと、WPF は例外を出さずに別のフォントで描く。
    [Fact]
    public void VisualCaptureHasEditorFonts()
    {
        var assembly = Assembly.LoadFile(Path.ChangeExtension(VisualCaptureExe, ".dll"));
        using var stream = assembly.GetManifestResourceStream("VisualCapture.g.resources");
        Assert.NotNull(stream);
        using var reader = new ResourceReader(stream);
        var names = reader.Cast<DictionaryEntry>().Select(entry => (string)entry.Key).ToList();

        Assert.Contains("fonts/notosansjp-regular.ttf", names);
        Assert.Contains("fonts/notosansjp-bold.ttf", names);
        Assert.Contains("fonts/materialsymbolsoutlined.ttf", names);
    }

    // 見つからない名前を黙って捨てると、違う状態の画像が golden の候補になる。
    [Theory]
    [InlineData("hierarchy_tree", "expand")]
    [InlineData("hierarchy_tree", "select")]
    [InlineData("hierarchy_tree", "element")]
    [InlineData("project_tree", "expand")]
    [InlineData("project_tree", "select")]
    [InlineData("inspector_header", "expand")]
    public void UnknownNameFailsCapture(string item, string key)
    {
        using var folder = TempFolder.Create();
        var json = ReadJson(ItemPath(item));
        json["variants"]![0]![key] = key == "expand" ? new JsonArray("Nope") : JsonValue.Create("Nope");
        var path = Path.Combine(folder.Path, "item.json");
        File.WriteAllText(path, json.ToJsonString());

        var (exitCode, error) = RunCapture(path, folder.Path);

        Assert.Equal(1, exitCode);
        Assert.Contains("Nope", error);
        Assert.False(File.Exists(Path.Combine(folder.Path, "capture.json")));
    }

    // 許容値は、平均 1/255、最大 8/255（tolerances.json）。灰色の 100x100 の画像のうち count 個の画素の RGB に delta を足す。
    [GpuDesktopTheory]
    [InlineData(1, 8, "pass", 0)]        // 最大誤差がちょうど許容値
    [InlineData(1, 9, "fail", 1)]        // 最大誤差だけが超える
    [InlineData(10000, 2, "fail", 1)]    // 平均だけが超える（アルファを含む平均は 1.5）
    public void ApprovedGoldenIsJudgedByTolerance(int count, int delta, string vrt, int exitCode)
    {
        using var repository = TempFolder.Create();
        PrepareRepository(repository.Path, "{\"kind\": \"editor\", \"variants\": [{\"name\": \"default\"}]}");
        WriteImage(repository.Path, 0, 0);
        Assert.Equal(4, Judge(repository.Path));
        Assert.Equal("new", Report(repository.Path)["vrt"]!.GetValue<string>());
        Approve(repository.Path);

        WriteImage(repository.Path, count, delta);

        Assert.Equal(exitCode, Judge(repository.Path));
        var report = Report(repository.Path);
        Assert.Equal(vrt, report["vrt"]!.GetValue<string>());
        Assert.True(report["approved"]!.GetValue<bool>());
        Assert.Equal("none", report["response"]!.GetValue<string>());
    }

    // 応答の検査を省けるのは、editor の項目だけ。editr の行は、kind のほかは正しい項目なので、kind を見ない実装では 4（NEW）になる。
    [GpuDesktopTheory]
    [InlineData("variants と responses が 1 つ以上要る", "{\"regions\": \"regions.json\", \"responses\": [], \"variants\": [{\"name\": \"default\"}]}")]
    [InlineData("kind", "{\"kind\": \"editr\", \"regions\": \"regions.json\", \"variants\": [{\"name\": \"default\"}], \"responses\": [{\"region\": \"all\", \"metric\": \"edge_pixel_count\", \"order\": [\"default\", \"default\"], \"expect\": \"unchanged\"}]}")]
    [InlineData("regions", "{\"kind\": \"editor\", \"regions\": \"regions.json\", \"variants\": [{\"name\": \"default\"}]}")]
    [InlineData("responses", "{\"kind\": \"editor\", \"responses\": [], \"variants\": [{\"name\": \"default\"}]}")]
    public void ItemWithoutResponseCheckIsRejected(string expectedWord, string json)
    {
        using var repository = TempFolder.Create();
        PrepareRepository(repository.Path, json);
        WriteImage(repository.Path, 0, 0);

        var (exitCode, error) = RunJudge(repository.Path);

        // ほかの理由（regions.json を開けないなど）で 2 になったのではないことも確かめる。
        Assert.Equal(2, exitCode);
        Assert.Contains(expectedWord, error);
    }

    // パネルの全体を撮る。選んだ行の帯の上端で、選択と、その上に並ぶ行を確かめる。1 行は約 21 px。
    [Theory]
    [InlineData("hierarchy_panel", 292, 402, 77)]
    [InlineData("project_panel", 940, 180, 22)]
    [InlineData("console_panel", 940, 240, 75)]
    public void CapturesWholePanelWithSelectedRow(string item, int width, int height, int selectionTop)
    {
        using var folder = TempFolder.Create();
        using var image = CapturePanel(item, folder.Path);

        Assert.Equal((width, height), (image.Width, image.Height));
        var rows = Enumerable.Range(0, image.Height).Where(y => LongestSelectionRun(image, y) >= 100).ToList();
        Assert.InRange(rows.Count, 18, 26);
        Assert.InRange(rows[0], selectionTop - 4, selectionTop + 4);
    }

    // Environment の下の Floor と Props の行。閉じていれば、何も無い。
    [Fact]
    public void HierarchyPanelShowsExpandedChildren()
    {
        using var folder = TempFolder.Create();
        using var image = CapturePanel("hierarchy_panel", folder.Path);

        Assert.True(CountLight(image, 55, 120, 120, 141) >= 30, "Floor の行が無い");
        Assert.True(CountLight(image, 55, 120, 141, 162) >= 30, "Props の行が無い");
        Assert.Equal(0, CountLight(image, 0, image.Width, 170, 390));
    }

    // Light の色の見本（1、0.5、0.25）は、Light を開いたときだけ出る。下に Add Component がある。
    [Fact]
    public void InspectorPanelShowsOpenedComponents()
    {
        using var folder = TempFolder.Create();
        using var image = CapturePanel("inspector_panel", folder.Path);

        Assert.Equal((305, 559), (image.Width, image.Height));
        var swatch = Color.FromArgb(255, 128, 64);
        var swatchRows = Enumerable.Range(0, image.Height)
            .Where(y => Enumerable.Range(0, image.Width).Count(x => image.GetPixel(x, y) == swatch) >= 20)
            .ToList();
        Assert.InRange(swatchRows.Count, 12, 20);
        Assert.InRange(swatchRows[0], 270, 285);
        Assert.True(CountLight(image, 100, 205, 375, 402) >= 100, "Add Component が無い");
    }

    // 右の一覧は、Assets/Props の 5 つ。6 つ目の場所は空。
    [Fact]
    public void ProjectPanelShowsItemsOfSelectedFolder()
    {
        using var folder = TempFolder.Create();
        using var image = CapturePanel("project_panel", folder.Path);

        for (var index = 0; index < 5; index++)
        {
            Assert.True(CountLight(image, 210 + 76 * index, 278 + 76 * index, 45, 110) >= 300, $"{index} 番目のアイコンが無い");
        }
        Assert.Equal(0, CountLight(image, 590, 800, 45, 135));
    }

    // 3 行のログと、選んだ行の全文（2 行）。
    [Fact]
    public void ConsolePanelShowsLinesAndDetail()
    {
        using var folder = TempFolder.Create();
        using var image = CapturePanel("console_panel", folder.Path);

        foreach (var (top, bottom) in new[] { (33, 54), (54, 75), (75, 97), (124, 138), (138, 152) })
        {
            Assert.True(CountLight(image, 0, image.Width, top, bottom) >= 100, $"{top} の行が無い");
        }
        Assert.Equal(0, CountLight(image, 0, image.Width, 160, 235));
    }

    // Move、Pivot、Global の 3 つだけが選択の色。再生していないので、Play は明るく、Pause と Step は無効の色。
    [Fact]
    public void ToolbarIsCapturedWhileStopped()
    {
        using var folder = TempFolder.Create();
        using var image = CapturePanel("toolbar", folder.Path);

        Assert.Equal((1267, 30), (image.Width, image.Height));
        var selected = Enumerable.Range(0, image.Width).Where(x => image.GetPixel(x, 4) == Selection).ToList();
        var starts = selected.Where(x => !selected.Contains(x - 1)).ToList();
        Assert.Equal(3, starts.Count);
        Assert.InRange(starts[0], 32, 40);
        Assert.InRange(starts[1], 135, 143);
        Assert.InRange(starts[2], 195, 203);
        Assert.InRange(Brightest(image, 590, 617), 195, 255);
        Assert.InRange(Brightest(image, 620, 647), 120, 185);
        Assert.InRange(Brightest(image, 650, 677), 120, 185);
    }

    // 判定が色を変換して読むと、候補が撮った画像と違う値になり、暗い色の差がつぶれる。
    [GpuDesktopFact]
    public void CandidateKeepsCapturedPixels()
    {
        using var repository = TempFolder.Create();
        PrepareRepository(repository.Path, "{\"kind\": \"editor\", \"variants\": [{\"name\": \"default\"}]}");
        var images = Directory.CreateDirectory(Path.Combine(repository.Path, "images")).FullName;
        using var captured = CapturePanel("toolbar", images);

        Assert.Equal(4, Judge(repository.Path));

        using var candidate = new Bitmap(Path.Combine(repository.Path, "Tests", "Images", "Visual", "editor", "item", "default.png"));
        Assert.Equal(captured.Size, candidate.Size);
        for (var y = 0; y < captured.Height; y++)
        {
            for (var x = 0; x < captured.Width; x++)
            {
                Assert.Equal(captured.GetPixel(x, y), candidate.GetPixel(x, y));
            }
        }
    }

    // テストの dll と同じ構成（フォルダの名前）の VisualCapture.exe。
    private static string VisualCaptureExe => Path.Combine(
        BuildOutput.BuildRoot,
        "visualcapture",
        new DirectoryInfo(AppContext.BaseDirectory.TrimEnd(Path.DirectorySeparatorChar)).Name,
        "VisualCapture.exe");

    private static string ItemPath(string item) =>
        Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Scenes", "visual", "editor", item + ".json");

    private static JsonNode ReadJson(string path) => JsonNode.Parse(File.ReadAllText(path))!;

    private static (int ExitCode, string Error) Run(string exe, params string[] arguments)
    {
        var start = new ProcessStartInfo(exe)
        {
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            StandardOutputEncoding = Encoding.UTF8,
            StandardErrorEncoding = Encoding.UTF8,
        };
        foreach (var argument in arguments)
        {
            start.ArgumentList.Add(argument);
        }
        using var process = Process.Start(start) ?? throw new InvalidOperationException($"起動できない: {exe}");
        // 標準出力は読み捨てる。読まないと、パイプが詰まって子のプロセスが止まる。
        process.OutputDataReceived += (_, _) => { };
        process.BeginOutputReadLine();
        var error = process.StandardError.ReadToEndAsync();
        if (!process.WaitForExit(s_wait))
        {
            process.Kill(entireProcessTree: true);
            throw new TimeoutException($"終わらない: {exe}");
        }
        return (process.ExitCode, error.GetAwaiter().GetResult());
    }

    // VisualCapture.exe は、リポジトリの場所を exe の場所から決める。項目の JSON は一時フォルダでもよい。
    private static (int ExitCode, string Error) RunCapture(string path, string folder) => Run(VisualCaptureExe, path, folder);

    private static int CaptureItem(string item, string folder) => RunCapture(ItemPath(item), folder).ExitCode;

    // height を 600 にするのは、開いた行がパネルの下で切れないようにするため。
    private static Bitmap CaptureWith(string item, string folder, string select, params string[] expand)
    {
        Directory.CreateDirectory(folder);
        var json = ReadJson(ItemPath(item));
        json["height"] = 600;
        json["variants"]![0]!["select"] = select;
        json["variants"]![0]!["expand"] = new JsonArray([.. expand.Select(name => JsonValue.Create(name))]);
        var path = Path.Combine(folder, "item.json");
        File.WriteAllText(path, json.ToJsonString());
        var (exitCode, error) = RunCapture(path, folder);
        Assert.True(exitCode == 0, $"撮れなかった（終了コード {exitCode}）: {error}");
        return new Bitmap(Path.Combine(folder, "default.png"));
    }

    private static Bitmap CapturePanel(string item, string folder)
    {
        var (exitCode, error) = RunCapture(ItemPath(item), folder);
        Assert.True(exitCode == 0, $"撮れなかった（終了コード {exitCode}）: {error}");
        return new Bitmap(Path.Combine(folder, "default.png"));
    }

    private static int LongestSelectionRun(Bitmap image, int y)
    {
        var (run, longest) = (0, 0);
        for (var x = 0; x < image.Width; x++)
        {
            run = image.GetPixel(x, y) == Selection ? run + 1 : 0;
            longest = Math.Max(longest, run);
        }
        return longest;
    }

    // ツールバーのボタンの記号の明るさ。
    private static int Brightest(Bitmap image, int left, int right) =>
        (from x in Enumerable.Range(left, right - left)
         from y in Enumerable.Range(3, 24)
         let pixel = image.GetPixel(x, y)
         select (int)Math.Min(pixel.R, Math.Min(pixel.G, pixel.B))).Max();

    private static int CountLight(Bitmap image, int left, int right, int top, int bottom)
    {
        var count = 0;
        for (var y = top; y < bottom; y++)
        {
            for (var x = left; x < right; x++)
            {
                var pixel = image.GetPixel(x, y);
                if (Math.Min(pixel.R, Math.Min(pixel.G, pixel.B)) >= 160)
                {
                    count++;
                }
            }
        }
        return count;
    }

    // 一時フォルダを、判定が読み書きするリポジトリに見せる。リポジトリの golden と manifest.json には書かせない。
    private static void PrepareRepository(string repository, string json)
    {
        Directory.CreateDirectory(Path.Combine(repository, "Tests", "Data"));
        File.Copy(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "tolerances.json"), Path.Combine(repository, "Tests", "tolerances.json"));
        Directory.CreateDirectory(Path.GetDirectoryName(JudgedItemPath(repository))!);
        File.WriteAllText(JudgedItemPath(repository), json);
        // 判定は、regions をリポジトリの直下からの相対パスで読む。
        File.WriteAllText(Path.Combine(repository, "regions.json"), "{\"all\": {\"x\": 0, \"y\": 0, \"width\": 100, \"height\": 100}}");
    }

    private static string JudgedItemPath(string repository) =>
        Path.Combine(repository, "Tests", "Scenes", "visual", "editor", "item.json");

    private static void WriteImage(string repository, int count, int delta)
    {
        const int Size = 100;
        const int Gray = 128;
        var images = Directory.CreateDirectory(Path.Combine(repository, "images")).FullName;
        using var image = new Bitmap(Size, Size, PixelFormat.Format32bppArgb);
        for (var index = 0; index < Size * Size; index++)
        {
            var value = Gray + (index < count ? delta : 0);
            image.SetPixel(index % Size, index / Size, Color.FromArgb(255, value, value, value));
        }
        image.Save(Path.Combine(images, "default.png"), ImageFormat.Png);
        File.WriteAllText(Path.Combine(images, "capture.json"), "{\"debug_layer_messages\": 0}\n");
    }

    private static (int ExitCode, string Error) RunJudge(string repository) => Run(
        RuntimeExe.Path,
        "--visual-item", JudgedItemPath(repository),
        "--visual-images", Path.Combine(repository, "images"),
        "--data-dir", Path.Combine(repository, "Tests", "Data"));

    private static int Judge(string repository) => RunJudge(repository).ExitCode;

    private static JsonNode Report(string repository) => ReadJson(Path.Combine(repository, "Build", "visual", "editor", "item.json"));

    // GPU とドライバの名前は、1 回目の判定が書いた値のままにする（違うと stale になる）。
    private static void Approve(string repository)
    {
        var path = Path.Combine(repository, "Tests", "Images", "Visual", "manifest.json");
        var manifest = ReadJson(path);
        manifest["images"]!["editor/item"]!["approved"] = true;
        File.WriteAllText(path, manifest.ToJsonString());
    }
}
