using System.Text.Json;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.GameView;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.UiTests.SceneView;
using SDEngine.Tests.VisualCapture;

// 使い方: VisualCapture <項目の JSON> <画像を書くフォルダ>
// path_tracer_spp を持つ画像は、単体の Runtime.exe（--scene --path-tracer）で描かせる（応答の検査の基準）。
// render_scale を持つ画像は、単体の Runtime.exe（--scene --render-scale）で描かせる（Game View は Render Scale を当てない）。
// それ以外の画像ごとに、シーンのファイルをエディタと同じ読み込みで読み、本物の Runtime.exe（editor モード）に送り、
// Game View の絵を CaptureFrame で <フォルダ>/<画像の名前>.png に書かせる。判定はしない（Runtime.exe --visual-item が行う）。
// エディタの項目（kind が editor）は、ランタイムを起こさず、パネルの画面を WPF で作って撮る（EditorPanelCapture）。
// 終了コード: 0 = 全部撮れた、1 = 撮れなかった、2 = 引数か項目が誤り。

const int ExitOk = 0;
const int ExitFail = 1;
const int ExitBadArguments = 2;
// 同期のあと、Stats の何回分を待ってから撮るか。時間方向にためる描画（TAA、露出）が落ち着くのを待つ。
const int SettleStatsCount = 3;
// Stats の 1 回分（0.1 秒）として描くフレームの数。時間で待つと、描くフレームの数が毎回変わり、TAA のジッタの位相や
// GI のキャッシュの進み方が変わって、同じ絵にならない。フレームの数で待つ。
const int FramesPerSettleStats = 6;
// render_scale の画像を描くフレームの数。TAAU の履歴がたまるのを待つ。
const int HeadlessFrameCount = 32;
var wait = TimeSpan.FromSeconds(60);

if (args.Length != 2)
{
    Console.Error.WriteLine("使い方: VisualCapture <項目の JSON> <画像を書くフォルダ>");
    return ExitBadArguments;
}
var root = FindRepositoryRoot();
// 項目の JSON の scene、asset_roots、render_pipeline_asset は、デモのプロジェクトの根からのパス。
var projectRoot = Path.GetFullPath(Path.Combine(root, SDEngine.Editor.Core.Settings.EditorProject.DemoProjectFolder));
VisualItem item;
try
{
    item = VisualItem.Parse(File.ReadAllText(args[0]));
}
catch (Exception error) when (error is InvalidDataException or IOException)
{
    Console.Error.WriteLine($"VisualCapture: {args[0]}: {error.Message}");
    return ExitBadArguments;
}
var output = Path.GetFullPath(args[1]);
Directory.CreateDirectory(output);
if (item.EditorProject is not null)
{
    try
    {
        // テスト用のプロジェクトは、スクリプトを持たない。組み込みの型情報だけを読む。
        var editorSchema = SchemaDocument.Load(Path.Combine(root, "Editor", "Editor.Core", "Protocol", "schema.json"), null);
        EditorPanelCapture.Capture(root, editorSchema, item, output);
    }
    catch (Exception error) when (error is TimeoutException or InvalidOperationException or IOException)
    {
        Console.Error.WriteLine($"VisualCapture: 撮れなかった: {error.Message}");
        return ExitFail;
    }
    // ランタイムを起こさないので、Debug Layer のメッセージは無い。
    WriteCaptureReport(0);
    return ExitOk;
}
// 出力のフォルダの名前が構成（Build/visualcapture/<構成>/）。同じ構成の Runtime.exe を起こす。
var configuration = new DirectoryInfo(AppContext.BaseDirectory.TrimEnd(Path.DirectorySeparatorChar)).Name;
var runtimeExe = Path.Combine(root, "Build", "bin", configuration, "Runtime.exe");
if (!File.Exists(runtimeExe))
{
    Console.Error.WriteLine($"VisualCapture: Runtime.exe が無い: {runtimeExe}");
    return ExitBadArguments;
}
// シーンはスクリプトの型（Time Of Day）を持つ。エディタと同じに、プロジェクトのスクリプトの型情報も合わせて読む。
// 合わせないと、ランタイムだけが型を知っていて、同期の digest が合わない。
var schema = SchemaDocument.Load(Path.Combine(root, "Editor", "Editor.Core", "Protocol", "schema.json"), projectRoot);

var debugLayerMessages = 0;
try
{
    foreach (var shot in item.Shots)
    {
        debugLayerMessages = Math.Max(
            debugLayerMessages,
            shot.PathTracerSpp is { } spp ? CapturePathTraced(shot, spp)
            : shot.RenderScale is { } scale ? CaptureScaled(shot, scale)
            // 組み込みのシーンは、エディタの経路（シーンのファイルの読み込み）に載らない。
            : shot.IsBuiltinScene ? CaptureHeadless(shot, [], "--scene（組み込み）")
            : await CaptureAsync(shot));
    }
}
catch (Exception error) when (error is TimeoutException or InvalidOperationException or IOException)
{
    Console.Error.WriteLine($"VisualCapture: 撮れなかった: {error.Message}");
    return ExitFail;
}
WriteCaptureReport(debugLayerMessages);
return ExitOk;

// 全部撮れた印。Runtime.exe --visual-item は、このファイルが無い項目を判定しない。
void WriteCaptureReport(int messageCount) =>
    File.WriteAllText(
        Path.Combine(output, "capture.json"),
        JsonSerializer.Serialize(new Dictionary<string, int> { ["debug_layer_messages"] = messageCount }) + "\n");

// 基準の画像を、ヘッドレスのリファレンス・パストレーサで描く（エディタの経路には、パストレーサで描く命令が無い）。
// --path-tracer-display で、Game View の既定の表示（物理カメラの露出、トーンマップなし、sRGB）に合わせる。
int CapturePathTraced(VisualShot shot, int spp) =>
    CaptureHeadless(
        shot,
        ["--path-tracer", "all", "--spp", spp.ToString(System.Globalization.CultureInfo.InvariantCulture), "--path-tracer-display"],
        $"--path-tracer（{spp} spp）");

// ネイティブとアップスケールの画像を、ヘッドレスのラスタライズで描く（エディタの経路は Render Scale を当てない）。
int CaptureScaled(VisualShot shot, double scale) =>
    CaptureHeadless(
        shot,
        [
            "--frames", HeadlessFrameCount.ToString(System.Globalization.CultureInfo.InvariantCulture),
            "--render-scale", scale.ToString(System.Globalization.CultureInfo.InvariantCulture),
            .. shot.Upscaler is { } upscaler ? new[] { "--upscaler", upscaler } : [],
        ],
        $"--render-scale {scale.ToString(System.Globalization.CultureInfo.InvariantCulture)}");

// 単体の Runtime.exe（--scene）を起こして 1 枚を描かせ、Debug Layer のメッセージの数を返す。
int CaptureHeadless(VisualShot shot, string[] mode, string what)
{
    var start = new System.Diagnostics.ProcessStartInfo(runtimeExe)
    {
        WorkingDirectory = root,
        RedirectStandardOutput = true,
        UseShellExecute = false,
        StandardOutputEncoding = System.Text.Encoding.UTF8,
    };
    string[] arguments =
    [
        "--scene", shot.IsBuiltinScene ? shot.Scene : Path.Combine(projectRoot, shot.Scene),
        .. mode,
        "--resolution", $"{item.Width}x{item.Height}",
        "--capture", Path.Combine(output, shot.Name + ".png"),
        "--debug-layer", "--gpu-validation",
        // ヘッドレスは相対パスをリポジトリの根から引くので、絶対パスで渡す。
        .. (shot.RenderPipelineAsset ?? item.RenderPipelineAsset) is { } pipeline
            ? new[] { "--render-pipeline-asset", Path.Combine(projectRoot, pipeline) }
            : [],
    ];
    foreach (var argument in arguments)
    {
        start.ArgumentList.Add(argument);
    }
    using var process = System.Diagnostics.Process.Start(start)
        ?? throw new InvalidOperationException($"{shot.Name}: Runtime.exe を起こせない");
    Console.WriteLine($"VisualCapture: Runtime.exe {what} を起こした: {runtimeExe}（{shot.Name}: {shot.Scene}）");
    var read = process.StandardOutput.ReadToEndAsync();
    if (!process.WaitForExit(TimeSpan.FromMinutes(10)))
    {
        process.Kill();
        throw new TimeoutException($"{shot.Name}: Runtime.exe {what} が終わらない");
    }
    var lines = read.Result.Split('\n', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries);
    // 描けなかった理由（シーンやアセットが読めないなど）を、結果のログに残す。
    foreach (var line in lines.Where(line => line.StartsWith("[WARN]", StringComparison.Ordinal) || line.StartsWith("[ERROR]", StringComparison.Ordinal)).Take(10))
    {
        Console.WriteLine($"VisualCapture: {shot.Name}: ランタイムのログ: {line}");
    }
    if (process.ExitCode != 0)
    {
        throw new InvalidOperationException($"{shot.Name}: Runtime.exe {what} が失敗した: 終了コード {process.ExitCode}");
    }
    // ヘッドレスは、最後に「Debug Layer: エラー N、警告 M」を出す。行が無ければ、数えられなかったので失敗にする。
    var counts = lines
        .Select(line => System.Text.RegularExpressions.Regex.Match(line, @"Debug Layer: エラー (\d+)、警告 (\d+)"))
        .LastOrDefault(match => match.Success)
        ?? throw new InvalidOperationException($"{shot.Name}: Debug Layer のメッセージの数が出力に無い");
    return int.Parse(counts.Groups[1].Value, System.Globalization.CultureInfo.InvariantCulture)
        + int.Parse(counts.Groups[2].Value, System.Globalization.CultureInfo.InvariantCulture);
}

// 画像ごとに Runtime を起こし直す。前の画像の露出や履歴を持ち越さないため。
async Task<int> CaptureAsync(VisualShot shot)
{
    // シーンは Profile とスクリプトのコンポーネントの型（.h）を GUID で指す。.meta のあるものだけを表に載せる
    // （全体を走査すると、.meta の無いファイルに .meta を作る）。
    var database = new AssetDatabase(projectRoot);
    foreach (var profile in Directory.EnumerateFiles(Path.Combine(projectRoot, "Assets", "VisualTests"), "*.volumeprofile", SearchOption.AllDirectories))
    {
        database.Track(Path.GetRelativePath(projectRoot, profile));
    }
    const string HeaderMeta = ".h.meta";
    foreach (var meta in Directory.EnumerateFiles(Path.Combine(projectRoot, "Assets"), "*" + HeaderMeta, SearchOption.AllDirectories))
    {
        database.Track(Path.GetRelativePath(projectRoot, meta[..^".meta".Length]));
    }
    var serializer = new SceneSerializer(schema, database: database);
    var scene = new SceneDocument();
    serializer.Load(Path.Combine(projectRoot, shot.Scene), scene);
    using var parent = TestParentWindow.Create();
    using var manager = RuntimeConnectionManager.CreateForRealRuntime(
        runtimeExe,
        [
            // 撮影の依頼があるあいだだけ描かせる。依頼の前に描くフレームの数が、同期の待ち時間で変わらないようにする。
            "--debug-layer", "--gpu-validation", "--capture-lockstep",
            .. item.AssetRoots.SelectMany(folder => new[] { "--asset-root", folder }),
            .. (shot.RenderPipelineAsset ?? item.RenderPipelineAsset) is { } pipeline ? new[] { "--render-pipeline-asset", pipeline } : [],
        ]);
    // シーンの Volume が指す Profile は、エディタと同じく、全体送りのドキュメントとして運ぶ。
    var documents = new VolumeProfileSyncSource(new VolumeProfileStore(schema, projectRoot, database: database));
    using var session = new SyncSession(manager.Channel, scene, schema, documents, TimeProvider.System);
    manager.AttachSync(session);
    // steps の差（SetFields）を、編集の命令としてランタイムに送る。無いと、5 秒ごとの digest のずれで全体を送り直すまで届かない。
    using var edits = new EditCommandBuilder(scene, session);
    // 同期が失敗した理由（ランタイムが断った命令など）を、ログに残す。
    session.WarningRaised += message => Console.Error.WriteLine($"VisualCapture: 同期の警告: {message}");
    using var router = new RuntimeEventRouter(session);
    using var client = new RuntimeQueryClient(session);
    // エディタと同じく、Scene View と Game View の両方を付ける。撮るのは Game View（カメラはシーンのもの）。
    var sceneView = new SceneViewViewModel(new SelectionService(), session);
    sceneView.Attach(router, new NoFocus());
    sceneView.OnHostReady(parent.Handle.ToInt64(), item.Width, item.Height, 96);
    var gameView = new GameViewViewModel(session);
    // 枠の大きさはパネルの大きさから決まる。無いと ViewAttach を送らない。
    gameView.OnPanelSizeChanged(item.Width, item.Height);
    gameView.OnHostReady(parent.Handle.ToInt64(), item.Width, item.Height, 96);
    Console.WriteLine($"VisualCapture: Runtime.exe --editor を起こした: {runtimeExe}（{shot.Name}: {shot.Scene}）");
    var synced = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
    session.ConnectSyncApplied += () => synced.TrySetResult();
    manager.Start();
    await manager.WaitForStateAsync(ConnectionState.Connected, wait);
    await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, ready => ready.ViewId == GameViewViewModel.GameViewId, wait);
    // シーンがランタイムに入る前に撮ると、空のシーン（No Main Camera）が写る。
    await synced.Task.WaitAsync(wait);
    if (shot.PlayFrames is { } playFrames)
    {
        // 停止中の SyncSession は、定期的に digest を確かめ、ずれると全体を送り直す。物理が Transform を書くとずれて、
        // 動いた物が初めの位置に戻る。エディタでは PlaybackViewModel が伝えるので、ここでも同じように伝える。
        session.IsPlaying = true;
        session.Send(Envelope.Create(
            EnvelopeKind.Command,
            SetPlayState.MessageType,
            new SetPlayState { State = SDEngine.Editor.Core.Playback.PlaybackViewModel.Playing, StepFrame = false }));
        // 撮影の依頼が無いあいだはフレームが進まないので、撮るフレームまでに進む回数は、いつも playFrames 回になる。
        await CaptureAfterFramesAsync(shot.Name, playFrames - 1);
    }
    else
    {
        await SettleAndCaptureAsync(shot.Name, SettleStatsCount);
    }
    foreach (var step in shot.Steps)
    {
        // 起こし直さずに、シーンの差だけを Inspector の編集と同じ命令で送る。ランタイムが持つ履歴（GI のキャッシュ）を残したまま、
        // 動かしたあとの絵を撮る。
        var target = new SceneDocument();
        serializer.Load(Path.Combine(projectRoot, step.Scene), target);
        foreach (var entity in target.Entities())
        {
            var current = scene.Find(entity.Id)
                ?? throw new InvalidOperationException($"{step.Name}: {shot.Scene} に無いエンティティは、steps で足せない");
            foreach (var component in entity.Components)
            {
                var now = current.FindComponent(component.TypeName)
                    ?? throw new InvalidOperationException($"{step.Name}: {shot.Scene} に無いコンポーネントは、steps で足せない: {component.TypeName}");
                var fields = component.Values
                    .Where(pair => !JsonNode.DeepEquals(pair.Value, now.Get(pair.Key)))
                    .Select(pair => (pair.Key, pair.Value?.DeepClone()))
                    .ToList();
                if (fields.Count > 0)
                {
                    scene.SetFields(entity.Id, component.TypeName, fields);
                }
            }
        }
        await SettleAndCaptureAsync(step.Name, step.SettleStats);
    }

    Task SettleAndCaptureAsync(string name, int settleStats) => CaptureAfterFramesAsync(name, settleStats * FramesPerSettleStats);

    async Task CaptureAfterFramesAsync(string name, int settleFrames)
    {
        var result = await client.AskAsync<CaptureFrame, CaptureFrameResult>(
            CaptureFrame.MessageType,
            new CaptureFrame
            {
                ViewId = GameViewViewModel.GameViewId,
                Path = Path.Combine(output, name + ".png"),
                EditorOverlay = false,
                SettleFrames = settleFrames,
            },
            wait);
        if (!result.Written)
        {
            throw new InvalidOperationException($"{name}: CaptureFrame が失敗した: {result.Error}");
        }
    }

    // 撮ったあとの Stats を待つ。撮る前の Stats には、撮ったフレームのメッセージが入っていない。
    var statsAtCapture = client.Events<Stats>(Stats.MessageType).Count;
    await client.WaitForEventAsync<Stats>(Stats.MessageType, _ => client.Events<Stats>(Stats.MessageType).Count > statsAtCapture, wait);
    var last = client.Events<Stats>(Stats.MessageType)[^1];
    // 判定は、Debug Layer のエラーと警告のどちらも FAIL にする。
    if (last.DebugLayerErrorCount + last.DebugLayerWarningCount > 0)
    {
        PrintRuntimeLog(shot.Name);
    }
    return last.DebugLayerErrorCount + last.DebugLayerWarningCount;

    // ランタイムの警告とエラーのログを、結果のログに出す（--editor の標準出力は、ここに来ない）。同じ文は 1 回だけ、10 件まで。
    void PrintRuntimeLog(string name)
    {
        var lines = client.Events<LogBatch>(LogBatch.MessageType)
            .SelectMany(batch => batch.Entries)
            .Where(entry => entry.Level is not ("Info" or "Debug" or "Trace"))
            .Select(entry => $"[{entry.Level}] {entry.Category}: {entry.Message}")
            // Debug Layer のメッセージは、リソースのアドレスだけが違う同じ文がくり返される。
            .DistinctBy(line => System.Text.RegularExpressions.Regex.Replace(line, "0x[0-9A-Fa-f]+", "0x"))
            .Take(10);
        foreach (var line in lines)
        {
            Console.WriteLine($"VisualCapture: {name}: ランタイムのログ: {line}");
        }
    }
}

static string FindRepositoryRoot()
{
    for (var directory = new DirectoryInfo(AppContext.BaseDirectory); directory is not null; directory = directory.Parent)
    {
        if (File.Exists(Path.Combine(directory.FullName, "SDEngine.slnx")))
        {
            return directory.FullName;
        }
    }
    throw new InvalidOperationException("SDEngine.slnx が見つからない");
}

internal sealed class NoFocus : IEditorFocus
{
    public void ReleaseFocus()
    {
    }
}
