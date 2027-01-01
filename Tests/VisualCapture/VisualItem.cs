using System.Globalization;
using System.Text.Json;
using SDEngine.Editor.Core.Logging;

namespace SDEngine.Tests.VisualCapture;

/// <summary>撮る 1 枚。画像の名前（variant）と、そのシーンのファイル（デモのプロジェクトの根（Samples/Demo）からの相対パス）。</summary>
public sealed record VisualShot(string Name, string Scene)
{
    /// <summary>同じ起動のまま、シーンの差をエディタの編集として送って続けて撮る画像（時刻や物を動かしたあとの追従を見る）。</summary>
    public IReadOnlyList<VisualStep> Steps { get; init; } = [];

    /// <summary>
    /// 値があれば、エディタの経路でなく、ヘッドレスのリファレンス・パストレーサ（Runtime.exe --scene --path-tracer all）で、
    /// この spp まで描いた画像にする。応答の検査の基準（difference_ratio の references）に使う。
    /// </summary>
    public int? PathTracerSpp { get; init; }

    /// <summary>この画像だけ、capture の render_pipeline_asset の代わりに渡すファイル（デモのプロジェクトの根（Samples/Demo）からの相対パス）。無ければ null。</summary>
    public string? RenderPipelineAsset { get; init; }

    /// <summary>
    /// 値があれば、エディタの経路でなく、ヘッドレスのラスタライズ（Runtime.exe --scene --render-scale）で描いた画像にする。
    /// Game View は Render Scale を当てないので、ネイティブ（1）とアップスケールを同じ経路で撮るために使う。
    /// </summary>
    public double? RenderScale { get; init; }

    /// <summary>Runtime に --upscaler で渡す方式（taau、fsr、dlss、xess）。<see cref="RenderScale"/> と一緒に書く。無ければ null。</summary>
    public string? Upscaler { get; init; }

    /// <summary>
    /// true なら、<see cref="VisualShot.Scene"/> はファイルでなく Runtime.exe の組み込みのシーンの名前で、
    /// エディタの経路でなく、ヘッドレス（Runtime.exe --scene 名前）で描いた画像にする。
    /// シーンのシリアライズとエディタの経路を通さずに、RHI と RenderGraph を直接確かめるために使う。
    /// </summary>
    public bool IsBuiltinScene { get; init; }

    /// <summary>
    /// 値があれば、シーンを送ったあとに再生を始め、このコマ数だけ進めたフレームを撮る（物理で動いたあとの絵）。
    /// 1 コマは 1/60 秒に固定される。エディタの経路だけで使える。無ければ、停止中のシーンを撮る。
    /// </summary>
    public int? PlayFrames { get; init; }
}

/// <summary>続けて撮る 1 枚。<paramref name="SettleStats"/> は、差を送ってから撮るまでに待つ Stats の数（0 なら、すぐ撮る）。</summary>
public sealed record VisualStep(string Name, string Scene, int SettleStats);

/// <summary>
/// エディタのパネルを撮る 1 枚。<paramref name="Panel"/> はパネルの ID（Hierarchy、Project、Inspector、Console）か、ツールバーの MainToolbar。
/// <paramref name="Element"/> は、切り出す部品の AutomationId（null なら、パネルの全体）。
/// <paramref name="Expand"/> は開く行、<paramref name="Select"/> は選ぶもの（null なら選ばない）。書き方はパネルごとに違う。
/// </summary>
public sealed record EditorShot(string Name, string Scene, string Panel, string? Element, IReadOnlyList<string> Expand, string? Select)
{
    /// <summary>Console に出すログ。項目に書いた順。Console のほかのパネルでは空。</summary>
    public IReadOnlyList<LogEntry> ConsoleLines { get; init; } = [];
}

/// <summary>
/// ビジュアルテストの項目（Tests/Scenes/visual/&lt;機能&gt;/&lt;項目&gt;.json）のうち、撮り手が使う部分。
/// 判定に使う部分（regions、responses）は Runtime.exe --visual-item が読む。
/// kind が editor の項目は、エディタのパネルを撮る（<see cref="EditorShots"/>）。ランタイムの項目のキーは書けない。
/// </summary>
public sealed class VisualItem
{
    private const int DefaultWidth = 640;
    private const int DefaultHeight = 360;

    private VisualItem(
        IReadOnlyList<VisualShot> shots,
        int width,
        int height,
        IReadOnlyList<string> assetRoots,
        string? renderPipelineAsset)
    {
        Shots = shots;
        Width = width;
        Height = height;
        AssetRoots = assetRoots;
        RenderPipelineAsset = renderPipelineAsset;
    }

    /// <summary>撮る画像。項目に書いた順。エディタの項目では空。</summary>
    public IReadOnlyList<VisualShot> Shots { get; }

    /// <summary>エディタの項目（kind が editor）が開くプロジェクトのフォルダ（リポジトリからの相対パス）。ほかの項目では null。</summary>
    public string? EditorProject { get; private init; }

    /// <summary>エディタの項目が撮る画像。項目に書いた順。ほかの項目では空。</summary>
    public IReadOnlyList<EditorShot> EditorShots { get; private init; } = [];

    public int Width { get; }

    public int Height { get; }

    /// <summary>Runtime に --asset-root で渡すフォルダ（デモのプロジェクトの根（Samples/Demo）からの相対パス）。</summary>
    public IReadOnlyList<string> AssetRoots { get; }

    /// <summary>Runtime に --render-pipeline-asset で渡すファイル（デモのプロジェクトの根（Samples/Demo）からの相対パス）。無ければ null。</summary>
    public string? RenderPipelineAsset { get; }

    /// <summary>項目の JSON を読む。エディタの経路で撮れない書き方は、黙って捨てずに InvalidDataException にする。</summary>
    public static VisualItem Parse(string json)
    {
        JsonDocument document;
        try
        {
            document = JsonDocument.Parse(json);
        }
        catch (JsonException error)
        {
            throw new InvalidDataException($"JSON として読めない: {error.Message}", error);
        }
        using (document)
        {
            var root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object)
            {
                throw new InvalidDataException("項目はオブジェクトで書く");
            }
            if (root.TryGetProperty("kind", out var kind))
            {
                return ParseEditor(root, kind);
            }
            // 共通のシーンは、上書きとの組でしか意味が無い。画像ごとのシーンに移す。
            if (root.TryGetProperty("scene", out _))
            {
                throw new InvalidDataException("共通の scene は使えない。variants のそれぞれに scene を書く");
            }
            // 起動の引数は、エディタの経路では渡せない。
            if (root.TryGetProperty("args", out var arguments)
                && (arguments.ValueKind != JsonValueKind.Array || arguments.GetArrayLength() != 0))
            {
                throw new InvalidDataException("args は使えない。capture に書く");
            }
            var assetRoots = new List<string>();
            string? renderPipelineAsset = null;
            if (root.TryGetProperty("capture", out var capture))
            {
                if (capture.ValueKind != JsonValueKind.Object)
                {
                    throw new InvalidDataException("capture はオブジェクトで書く");
                }
                foreach (var property in capture.EnumerateObject())
                {
                    switch (property.Name)
                    {
                        case "asset_roots":
                            if (property.Value.ValueKind != JsonValueKind.Array)
                            {
                                throw new InvalidDataException("capture.asset_roots は配列で書く");
                            }
                            foreach (var folder in property.Value.EnumerateArray())
                            {
                                assetRoots.Add(ReadRepositoryPath(folder, "capture.asset_roots"));
                            }
                            break;
                        case "render_pipeline_asset":
                            renderPipelineAsset = ReadRepositoryPath(property.Value, "capture.render_pipeline_asset");
                            break;
                        default:
                            throw new InvalidDataException($"capture の知らないキー: {property.Name}");
                    }
                }
            }
            if (!root.TryGetProperty("variants", out var variants)
                || variants.ValueKind != JsonValueKind.Array
                || variants.GetArrayLength() == 0)
            {
                throw new InvalidDataException("variants が無いか、空になっている");
            }
            var shots = new List<VisualShot>();
            foreach (var variant in variants.EnumerateArray())
            {
                if (variant.ValueKind != JsonValueKind.Object)
                {
                    throw new InvalidDataException("variants の要素はオブジェクトで書く");
                }
                // メモリの上の上書きは、エディタの保存と読み込みを通らない。
                if (variant.TryGetProperty("overrides", out _))
                {
                    throw new InvalidDataException("overrides は使えない。上書きを当てたシーンを scene に書く");
                }
                var name = ReadString(variant, "name", "variants の name");
                // 画像のファイル名（<name>.png）になる。
                if (name.Length == 0 || name.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0)
                {
                    throw new InvalidDataException($"variants の name がファイル名にできない: {name}");
                }
                if (shots.Any(shot => shot.Name == name))
                {
                    throw new InvalidDataException($"variants の name が重なっている: {name}");
                }
                var isBuiltinScene = variant.TryGetProperty("builtin_scene", out var builtinScene);
                if (isBuiltinScene)
                {
                    // 名前は Runtime.exe の引数にそのまま渡る。パスやオプションに読める文字を通さない。
                    var builtinName = builtinScene.ValueKind == JsonValueKind.String ? builtinScene.GetString()! : "";
                    if (builtinName.Length == 0 || !builtinName.All(letter => char.IsAsciiLetterOrDigit(letter) || letter == '_'))
                    {
                        throw new InvalidDataException($"variants の {name} の builtin_scene は、英数字と _ の名前で書く: {builtinName}");
                    }
                    // 組み込みのシーンは、起動ごとに決まった 1 枚を描く。ファイルのシーン向けの指定は効かない。
                    var conflict = new[] { "scene", "steps", "path_tracer_spp", "render_scale", "upscaler", "render_pipeline_asset", "play_frames" }
                        .FirstOrDefault(key => variant.TryGetProperty(key, out _));
                    if (conflict is not null)
                    {
                        throw new InvalidDataException($"variants の {name} は、builtin_scene と {conflict} を一緒に持てない");
                    }
                }
                if (!variant.TryGetProperty("scene", out var scene) && !isBuiltinScene)
                {
                    throw new InvalidDataException($"variants の {name} に scene が無い");
                }
                var steps = new List<VisualStep>();
                if (variant.TryGetProperty("steps", out var stepsJson))
                {
                    if (stepsJson.ValueKind != JsonValueKind.Array)
                    {
                        throw new InvalidDataException($"variants の {name} の steps は配列で書く");
                    }
                    foreach (var step in stepsJson.EnumerateArray())
                    {
                        if (step.ValueKind != JsonValueKind.Object)
                        {
                            throw new InvalidDataException($"variants の {name} の steps の要素はオブジェクトで書く");
                        }
                        var stepName = ReadString(step, "name", $"variants の {name} の steps の name");
                        if (stepName.IndexOfAny(['/', '\\', '.']) >= 0)
                        {
                            throw new InvalidDataException($"steps の name がファイル名にできない: {stepName}");
                        }
                        if (!step.TryGetProperty("scene", out var stepScene))
                        {
                            throw new InvalidDataException($"steps の {stepName} に scene が無い");
                        }
                        var settle = 0;
                        if (step.TryGetProperty("settle_stats", out var settleJson)
                            && (!settleJson.TryGetInt32(out settle) || settle < 0))
                        {
                            throw new InvalidDataException($"steps の {stepName} の settle_stats は 0 以上の整数で書く");
                        }
                        steps.Add(new VisualStep(stepName, ReadRepositoryPath(stepScene, $"steps の {stepName} の scene"), settle));
                    }
                }
                int? pathTracerSpp = null;
                if (variant.TryGetProperty("path_tracer_spp", out var sppJson))
                {
                    if (sppJson.ValueKind != JsonValueKind.Number || !sppJson.TryGetInt32(out var spp) || spp <= 0)
                    {
                        throw new InvalidDataException($"variants の {name} の path_tracer_spp は正の整数で書く");
                    }
                    // パストレーサは起動ごとに 1 枚を描く。続けて撮る画像は持てない。
                    if (steps.Count > 0)
                    {
                        throw new InvalidDataException($"variants の {name} は、path_tracer_spp と steps を一緒に持てない");
                    }
                    pathTracerSpp = spp;
                }
                double? renderScale = null;
                if (variant.TryGetProperty("render_scale", out var scaleJson))
                {
                    // 範囲は Runtime の --render-scale と同じ。
                    if (scaleJson.ValueKind != JsonValueKind.Number || scaleJson.GetDouble() is not (> 0.0 and <= 1.0))
                    {
                        throw new InvalidDataException($"variants の {name} の render_scale は、0 より大きく 1 以下の数で書く");
                    }
                    // ヘッドレスは起動ごとに 1 枚を描く。パストレーサとは別の経路。
                    if (steps.Count > 0 || pathTracerSpp is not null)
                    {
                        throw new InvalidDataException($"variants の {name} は、render_scale と steps、path_tracer_spp を一緒に持てない");
                    }
                    renderScale = scaleJson.GetDouble();
                }
                int? playFrames = null;
                if (variant.TryGetProperty("play_frames", out var playJson))
                {
                    if (playJson.ValueKind != JsonValueKind.Number || !playJson.TryGetInt32(out var frames) || frames <= 0)
                    {
                        throw new InvalidDataException($"variants の {name} の play_frames は正の整数で書く");
                    }
                    // 再生は、エディタの経路の 1 枚目だけを進める。続けて撮る画像は停止中のシーンの差を送るので、混ぜられない。
                    // ヘッドレスの経路は再生しない。
                    if (steps.Count > 0 || pathTracerSpp is not null || renderScale is not null)
                    {
                        throw new InvalidDataException($"variants の {name} は、play_frames と steps、path_tracer_spp、render_scale を一緒に持てない");
                    }
                    playFrames = frames;
                }
                string? upscaler = null;
                if (variant.TryGetProperty("upscaler", out var upscalerJson))
                {
                    upscaler = upscalerJson.ValueKind == JsonValueKind.String ? upscalerJson.GetString() : null;
                    if (upscaler is not ("taau" or "fsr" or "dlss" or "xess"))
                    {
                        throw new InvalidDataException($"variants の {name} の upscaler は、taau、fsr、dlss、xess のどれかで書く");
                    }
                    if (renderScale is null)
                    {
                        throw new InvalidDataException($"variants の {name} の upscaler は、render_scale と一緒に書く");
                    }
                }
                shots.Add(new VisualShot(
                    name,
                    isBuiltinScene ? builtinScene.GetString()! : ReadRepositoryPath(scene, $"variants の {name} の scene"))
                {
                    IsBuiltinScene = isBuiltinScene,
                    Steps = steps.Count > 0 ? steps : Array.Empty<VisualStep>(),
                    PathTracerSpp = pathTracerSpp,
                    RenderScale = renderScale,
                    PlayFrames = playFrames,
                    Upscaler = upscaler,
                    RenderPipelineAsset = variant.TryGetProperty("render_pipeline_asset", out var variantPipeline)
                        ? ReadRepositoryPath(variantPipeline, $"variants の {name} の render_pipeline_asset")
                        : null,
                });
            }
            return new VisualItem(
                shots,
                ReadSize(root, "width", DefaultWidth),
                ReadSize(root, "height", DefaultHeight),
                assetRoots,
                renderPipelineAsset);
        }
    }

    // エディタの項目は、パネルを撮る。ランタイムの項目のキー（regions、responses、capture、steps など）は効かないので、断る。
    private static VisualItem ParseEditor(JsonElement root, JsonElement kind)
    {
        if (kind.ValueKind != JsonValueKind.String || kind.GetString() != "editor")
        {
            throw new InvalidDataException($"kind は editor だけを受ける: {kind.GetRawText()}");
        }
        RejectUnknownKeys(root, "項目", ["kind", "project", "width", "height", "variants", "run_only_when_filtered"]);
        var project = ReadRepositoryPath(root.TryGetProperty("project", out var projectJson) ? projectJson : default, "project");
        // パネルの大きさは、項目ごとに違う。ランタイムの項目の既定値（640x360）を当てると、誤った配置の画像になる。
        foreach (var key in new[] { "width", "height" })
        {
            if (!root.TryGetProperty(key, out _))
            {
                throw new InvalidDataException($"editor の項目に {key} が無い");
            }
        }
        if (!root.TryGetProperty("variants", out var variants)
            || variants.ValueKind != JsonValueKind.Array
            || variants.GetArrayLength() == 0)
        {
            throw new InvalidDataException("variants が無いか、空になっている");
        }
        var shots = new List<EditorShot>();
        foreach (var variant in variants.EnumerateArray())
        {
            if (variant.ValueKind != JsonValueKind.Object)
            {
                throw new InvalidDataException("variants の要素はオブジェクトで書く");
            }
            RejectUnknownKeys(variant, "variants", ["name", "scene", "panel", "element", "expand", "select", "console_lines"]);
            var name = ReadString(variant, "name", "variants の name");
            // 画像のファイル名（<name>.png）になる。
            if (name.Length == 0 || name.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0)
            {
                throw new InvalidDataException($"variants の name がファイル名にできない: {name}");
            }
            if (shots.Any(shot => shot.Name == name))
            {
                throw new InvalidDataException($"variants の name が重なっている: {name}");
            }
            if (!variant.TryGetProperty("scene", out var scene))
            {
                throw new InvalidDataException($"variants の {name} に scene が無い");
            }
            var panel = ReadString(variant, "panel", $"variants の {name} の panel");
            if (panel is not ("Hierarchy" or "Project" or "Inspector" or "Console" or "MainToolbar" or "Animator"))
            {
                throw new InvalidDataException($"variants の {name} の panel は、Hierarchy、Project、Inspector、Console、MainToolbar、Animator のどれかで書く: {panel}");
            }
            // Console とツールバーには、開く行も、選ぶものも無い。使わない指定を、黙って捨てない。
            // Animator には、開く行が無い。select は、出す Controller のパス。
            string[] unusedKeys = panel is "Console" or "MainToolbar" ? ["expand", "select"] : panel == "Animator" ? ["expand"] : [];
            if (unusedKeys.FirstOrDefault(key => variant.TryGetProperty(key, out _)) is { } unused)
            {
                throw new InvalidDataException($"variants の {name} の {unused} は、{panel} では使えない");
            }
            var expand = new List<string>();
            if (variant.TryGetProperty("expand", out var expandJson))
            {
                if (expandJson.ValueKind != JsonValueKind.Array
                    || expandJson.EnumerateArray().Any(entry => entry.ValueKind != JsonValueKind.String))
                {
                    throw new InvalidDataException($"variants の {name} の expand は、文字列の配列で書く");
                }
                expand.AddRange(expandJson.EnumerateArray().Select(entry => entry.GetString()!));
            }
            shots.Add(new EditorShot(
                name,
                ReadRepositoryPath(scene, $"variants の {name} の scene"),
                panel,
                variant.TryGetProperty("element", out _) ? ReadString(variant, "element", $"variants の {name} の element") : null,
                expand,
                variant.TryGetProperty("select", out _) ? ReadString(variant, "select", $"variants の {name} の select") : null)
            {
                ConsoleLines = ReadConsoleLines(variant, name, panel),
            });
        }
        return new VisualItem([], ReadSize(root, "width", 0), ReadSize(root, "height", 0), [], null)
        {
            EditorProject = project,
            EditorShots = shots,
        };
    }

    private static IReadOnlyList<LogEntry> ReadConsoleLines(JsonElement variant, string name, string panel)
    {
        var what = $"variants の {name} の console_lines";
        if (!variant.TryGetProperty("console_lines", out var lines))
        {
            return panel == "Console" ? throw new InvalidDataException($"{what} が無い") : [];
        }
        if (panel != "Console")
        {
            throw new InvalidDataException($"{what} は、{panel} では使えない");
        }
        if (lines.ValueKind != JsonValueKind.Array || lines.GetArrayLength() == 0)
        {
            throw new InvalidDataException($"{what} は、空でない配列で書く");
        }
        var entries = new List<LogEntry>();
        foreach (var line in lines.EnumerateArray())
        {
            if (line.ValueKind != JsonValueKind.Object)
            {
                throw new InvalidDataException($"{what} の要素はオブジェクトで書く");
            }
            RejectUnknownKeys(line, "console_lines", ["level", "time", "message"]);
            var level = ReadString(line, "level", $"{what} の level") switch
            {
                "Info" => LogLevel.Info,
                "Warning" => LogLevel.Warning,
                "Error" => LogLevel.Error,
                var other => throw new InvalidDataException($"{what} の level は、Info、Warning、Error のどれかで書く: {other}"),
            };
            var timeText = ReadString(line, "time", $"{what} の time");
            if (!TimeOnly.TryParseExact(timeText, "HH:mm:ss", CultureInfo.InvariantCulture, DateTimeStyles.None, out var time))
            {
                throw new InvalidDataException($"{what} の time は、HH:mm:ss で書く: {timeText}");
            }
            var message = ReadString(line, "message", $"{what} の message");
            if (message.Length == 0)
            {
                throw new InvalidDataException($"{what} の message が空");
            }
            // Console はローカル時刻で出す。ローカル時刻で作り、画像が PC のタイムゾーンで変わらないようにする。
            var local = new DateTime(new DateOnly(2026, 1, 1), time, DateTimeKind.Local);
            entries.Add(new LogEntry(level, new DateTimeOffset(local), "General", message));
        }
        return entries;
    }

    private static void RejectUnknownKeys(JsonElement parent, string what, string[] known)
    {
        foreach (var property in parent.EnumerateObject())
        {
            if (!known.Contains(property.Name))
            {
                throw new InvalidDataException($"editor の {what} の知らないキー: {property.Name}");
            }
        }
    }

    private static string ReadString(JsonElement parent, string key, string what)
    {
        if (!parent.TryGetProperty(key, out var value) || value.ValueKind != JsonValueKind.String)
        {
            throw new InvalidDataException($"{what} が無いか、文字列でない");
        }
        return value.GetString()!;
    }

    // リポジトリの外のパスは、ランタイムが黙って無視する。ここで断る。
    private static string ReadRepositoryPath(JsonElement value, string what)
    {
        var path = value.ValueKind == JsonValueKind.String ? value.GetString()! : "";
        if (path.Length == 0
            || Path.IsPathRooted(path)
            || path.Contains(':')
            || path.Split('/', '\\').Contains(".."))
        {
            throw new InvalidDataException($"{what} は、リポジトリからの相対パスで書く: {path}");
        }
        return path;
    }

    private static int ReadSize(JsonElement root, string key, int fallback)
    {
        if (!root.TryGetProperty(key, out var value))
        {
            return fallback;
        }
        if (value.ValueKind != JsonValueKind.Number || !value.TryGetInt32(out var size) || size <= 0)
        {
            throw new InvalidDataException($"{key} は正の整数で書く");
        }
        return size;
    }
}
