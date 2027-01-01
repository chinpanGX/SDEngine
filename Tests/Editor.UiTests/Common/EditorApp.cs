using System.Diagnostics;
using FlaUI.Core;
using FlaUI.Core.AutomationElements;
using FlaUI.UIA3;
using SDEngine.Editor.Core.Settings;

namespace SDEngine.Editor.UiTests;

/// <summary>
/// 本物の Editor.exe を `--settings-dir` 付きで起動し、閉じるまで待つ補助。
/// 設定のフォルダを替えるので、テストが利用者の本物の設定を壊さない。
/// </summary>
public sealed class EditorApp : IDisposable
{
    private static readonly TimeSpan LaunchTimeout = TimeSpan.FromSeconds(30);
    // スクリプトのビルドは窓が出る前に終わるまで待つので、ビルドの分だけ長くする。
    internal static readonly TimeSpan ProjectLaunchTimeout = TimeSpan.FromSeconds(120);
    private static readonly TimeSpan CloseTimeout = TimeSpan.FromSeconds(30);

    private readonly Process _process;
    private readonly UIA3Automation _automation;
    private readonly Application _application;
    private TempFolder? _ownedSettings;

    private EditorApp(Process process, UIA3Automation automation, Application application, Window mainWindow)
    {
        _process = process;
        _automation = automation;
        _application = application;
        MainWindow = mainWindow;
    }

    public Window MainWindow { get; }

    /// <summary>Editor.exe のプロセス ID（フロートの窓など、メインウィンドウの外の窓を探すため）。</summary>
    public int ProcessId => _process.Id;

    /// <summary>
    /// 自動化 ID が <paramref name="automationId"/> の要素を、メインウィンドウと、同じプロセスの最上位の窓（フロートの窓、ポップアップ）から、
    /// 今あるものだけ探す。待たない。無ければ null。
    /// </summary>
    public AutomationElement? FindElementAnywhere(string automationId)
    {
        var found = MainWindow.FindFirstDescendant(cf => cf.ByAutomationId(automationId));
        if (found is not null)
        {
            return found;
        }
        foreach (var window in _automation.GetDesktop().FindAllChildren(cf => cf.ByProcessId(_process.Id)))
        {
            found = window.FindFirstDescendant(cf => cf.ByAutomationId(automationId));
            if (found is not null)
            {
                return found;
            }
        }
        return null;
    }

    /// <summary>
    /// Editor.exe を起動し、メインウィンドウが出るまで待つ。ランタイムは起動しない（<c>--no-spawn</c>。GPU の窓を出さないため）。
    /// </summary>
    public static EditorApp Launch(string settingsDir)
    {
        return LaunchWithArguments(["--settings-dir", settingsDir, "--no-spawn"]);
    }

    /// <summary>
    /// シーンのファイルを読み、そのエンティティを選んだ状態で Editor.exe を起動する（<c>--test-scene</c>、<c>--select</c>）。
    /// 設定のフォルダは使い捨てのものを作り、閉じるときに消す。ランタイムは起動しない。
    /// </summary>
    /// <param name="testScene">シーンのファイル。相対パスはリポジトリの直下から。</param>
    /// <param name="select">選ぶエンティティの名前（複数は <c>,</c> で区切る）。null なら何も選ばない。</param>
    /// <param name="selectAsset">選んだ状態で起動するアセット（<c>--select-asset</c>）。相対パスはリポジトリの直下から。Inspector に Material が出る。</param>
    public static EditorApp Launch(string testScene, string? select = null, string? selectAsset = null)
    {
        var settings = TempFolder.Create();
        try
        {
            var scenePath = Path.IsPathRooted(testScene) ? testScene : Path.Combine(BuildOutput.RepositoryRoot, testScene);
            string[] arguments = ["--settings-dir", settings.Path, "--no-spawn", "--test-scene", scenePath];
            if (select is not null)
            {
                arguments = [.. arguments, "--select", select];
            }
            if (selectAsset is not null)
            {
                var assetPath = Path.IsPathRooted(selectAsset) ? selectAsset : Path.Combine(BuildOutput.RepositoryRoot, selectAsset);
                arguments = [.. arguments, "--select-asset", assetPath];
            }
            var app = LaunchWithArguments(arguments);
            app._ownedSettings = settings;
            return app;
        }
        catch
        {
            TryDelete(settings);
            throw;
        }
    }

    /// <summary>
    /// Render Pipeline Asset のファイル（<c>--select-asset</c>）を Inspector に出した状態で Editor.exe を起動する。
    /// 設定のフォルダは使い捨てのものを作り、閉じるときに消す。ランタイムは起動しない。
    /// </summary>
    public static EditorApp LaunchWithAsset(string assetPath)
    {
        var settings = TempFolder.Create();
        try
        {
            var app = LaunchWithArguments(["--settings-dir", settings.Path, "--no-spawn", "--select-asset", assetPath]);
            app._ownedSettings = settings;
            return app;
        }
        catch
        {
            TryDelete(settings);
            throw;
        }
    }

    /// <summary>Inspector パネルの要素を読む窓口。コンポーネントが出るまで待つ。</summary>
    public InspectorElements Inspector()
    {
        return InspectorElements.Open(MainWindow);
    }

    /// <summary>
    /// Editor.exe を、実際の Runtime.exe を GPU と Debug Layer を有効にして描く形で起動する（Render Graph 情報の送信を実際の出力で確かめる）。
    /// </summary>
    public static EditorApp LaunchWithGpuRuntime(string settingsDir)
    {
        return LaunchWithArguments(["--settings-dir", settingsDir, "--runtime-arg", "--debug-layer"]);
    }

    /// <summary>
    /// <see cref="LaunchWithGpuRuntime"/> に、ドッキングの操作の入口（<c>--test-dock-hook</c>）を付ける。マウスを使わずに、フロートなどを起こすため。
    /// </summary>
    public static EditorApp LaunchWithGpuRuntimeAndDockHook(string settingsDir)
    {
        return LaunchWithArguments(["--settings-dir", settingsDir, "--runtime-arg", "--debug-layer", "--test-dock-hook"]);
    }

    /// <summary>
    /// <see cref="LaunchWithGpuRuntimeAndScene"/> に、Project の一覧からのドロップの入口（<c>--test-drop-hook</c>）を付ける。マウスを使わずに、
    /// Hierarchy と Inspector へのドロップを起こすため。
    /// </summary>
    public static EditorApp LaunchWithGpuRuntimeAndDropHook(string testScene, string? select = null)
    {
        var settings = TempFolder.Create();
        try
        {
            var scenePath = Path.IsPathRooted(testScene) ? testScene : Path.Combine(BuildOutput.RepositoryRoot, testScene);
            string[] arguments = ["--settings-dir", settings.Path, "--test-scene", scenePath, "--runtime-arg", "--debug-layer", "--test-drop-hook"];
            var app = LaunchWithArguments(select is null ? arguments : [.. arguments, "--select", select]);
            app._ownedSettings = settings;
            return app;
        }
        catch
        {
            TryDelete(settings);
            throw;
        }
    }

    /// <summary>
    /// ドロップの入口へ「落とし先の自動化ID アセットのパス [fileID 種類]」を書く。<c>--test-drop-hook</c> で起動したときだけ使える。
    /// 返すのは、ドロップが返した効果（<c>None</c> は落とせない表示）。
    /// </summary>
    public string DropCommand(string command)
    {
        var box = FindElementAnywhere("TestDropHook")?.AsTextBox() ?? throw new InvalidOperationException("ドロップの入口が無い（--test-drop-hook で起動していない）");
        // 同じ文字列だと TextChanged が起きないので、先に空にする（空は TestDropHook で何もしない）。
        box.Text = "";
        box.Text = command;
        Thread.Sleep(300);
        return FindElementAnywhere("TestDropHook")?.HelpText ?? "";
    }

    /// <summary>ドッキングの入口へ「操作 パネルの ID」（<c>float Scene</c>、<c>dock Scene</c>）を書く。<c>--test-dock-hook</c> で起動したときだけ使える。</summary>
    public void DockCommand(string command)
    {
        var box = FindElementAnywhere("TestDockHook")?.AsTextBox() ?? throw new InvalidOperationException("ドッキングの入口が無い（--test-dock-hook で起動していない）");
        box.Text = command;
        Thread.Sleep(200);
    }

    /// <summary>
    /// シーンのファイルを読んで、そのエンティティを選び、実際の Runtime.exe を GPU と Debug Layer を有効にして描く形で起動する（
    /// Inspector で入力し、Scene View の子ウィンドウをクリックする UI 自動化のため）。設定のフォルダは使い捨てで、閉じるときに消す。
    /// </summary>
    public static EditorApp LaunchWithGpuRuntimeAndScene(string testScene, string select)
    {
        var settings = TempFolder.Create();
        try
        {
            var scenePath = Path.IsPathRooted(testScene) ? testScene : Path.Combine(BuildOutput.RepositoryRoot, testScene);
            var app = LaunchWithArguments(
                ["--settings-dir", settings.Path, "--test-scene", scenePath, "--select", select, "--runtime-arg", "--debug-layer"]);
            app._ownedSettings = settings;
            return app;
        }
        catch
        {
            TryDelete(settings);
            throw;
        }
    }

    /// <summary>
    /// Editor.exe を、実際の Runtime.exe を <c>--null-render</c> で起動する形で起動する。
    /// ランタイムは、<c>RuntimeReady</c> を送る前に <paramref name="initDelayMs"/> ミリ秒待つ。Connecting の表示を、読む側が取りこぼさないため。
    /// </summary>
    public static EditorApp LaunchWithNullRenderRuntime(string settingsDir, int initDelayMs = 1500)
    {
        return LaunchWithArguments(
        [
            "--settings-dir", settingsDir,
            "--runtime-arg", "--null-render",
            "--runtime-arg", "--init-delay-ms", "--runtime-arg", initDelayMs.ToString(System.Globalization.CultureInfo.InvariantCulture),
        ]);
    }

    /// <summary><c>--project</c> で <paramref name="projectRoot"/> を開く。ランタイムを起動しないときは、<c>--no-spawn</c> を渡す。</summary>
    public static EditorApp LaunchProject(string settingsDir, string projectRoot, params string[] arguments)
    {
        return LaunchWithArguments(["--settings-dir", settingsDir, "--project", projectRoot, .. arguments], ProjectLaunchTimeout);
    }

    /// <summary>
    /// リポジトリのシーンと、それがパスで指すファイル（Profile など）を、一時のプロジェクトの同じ相対パスに写して開く。
    /// エディタは、シーンの中のパスをプロジェクトの根から引く。<c>Tests/</c> の下を指すシーンは、既定のプロジェクトでは引けない。
    /// 一時のプロジェクトと設定のフォルダは、閉じるときに消す。ランタイムは起動しない。
    /// </summary>
    /// <param name="testScene">シーンのファイル。リポジトリの直下からの相対パス。</param>
    /// <param name="select">選ぶエンティティの名前。</param>
    /// <param name="referencedFiles">シーンと一緒に写すファイル。リポジトリの直下からの相対パス。</param>
    public static EditorApp LaunchSceneInTempProject(string testScene, string select, params string[] referencedFiles)
    {
        var temp = TempFolder.Create();
        try
        {
            var project = Path.Combine(temp.Path, "project");
            Directory.CreateDirectory(Path.Combine(project, "Assets"));
            foreach (var file in (string[])[testScene, .. referencedFiles])
            {
                var target = Path.Combine(project, file);
                Directory.CreateDirectory(Path.GetDirectoryName(target)!);
                File.Copy(Path.Combine(BuildOutput.RepositoryRoot, file), target);
            }
            var settings = Directory.CreateDirectory(Path.Combine(temp.Path, "settings")).FullName;
            var app = LaunchProject(
                settings, project,
                "--no-spawn", "--test-scene", Path.Combine(project, testScene), "--select", select);
            app._ownedSettings = temp;
            return app;
        }
        catch
        {
            TryDelete(temp);
            throw;
        }
    }

    /// <summary><c>--project</c> を付けずに起動する。開発のツリーの既定のプロジェクトが開く。</summary>
    public static EditorApp LaunchDefaultProject(string settingsDir, params string[] arguments)
    {
        return LaunchWithArguments(["--settings-dir", settingsDir, .. arguments], ProjectLaunchTimeout);
    }

    private static EditorApp LaunchWithArguments(string[] arguments, TimeSpan? windowTimeout = null)
    {
        string[] dataArguments = [.. RuntimeExe.DataArguments.SelectMany(argument => new[] { "--runtime-arg", argument })];
        return Attach(StartProcess([.. arguments, .. dataArguments]), windowTimeout ?? LaunchTimeout);
    }

    /// <summary>
    /// 起動した Editor.exe のメインウィンドウを待つ。Hub.exe など、ほかのプロセスが起動した Editor.exe にも使う。
    /// <paramref name="process"/> は、ここから <see cref="EditorApp"/> の持ち物になる。窓が出なければ、終わらせてから例外を投げる。
    /// </summary>
    internal static EditorApp Attach(Process process, TimeSpan windowTimeout)
    {
        UIA3Automation? automation = null;
        try
        {
            automation = new UIA3Automation();
            var application = Application.Attach(process.Id);
            var window = application.GetMainWindow(automation, windowTimeout)
                ?? throw new InvalidOperationException("メインウィンドウが出ない");
            return new EditorApp(process, automation, application, window);
        }
        catch
        {
            automation?.Dispose();
            KillIfRunning(process);
            process.Dispose();
            throw;
        }
    }

    /// <summary>
    /// 自動化 ID が <paramref name="automationId"/> の要素の文字を、短い間隔で読み、変わるたびに記録する。
    /// <paramref name="until"/> になったら、記録を返す。<paramref name="timeout"/> までに ならなければ、それまでの記録を付けて例外を投げる。
    /// UIA の文字の変更イベントは、登録のあとの変化しか届かず、先に Connected になっていた場合を見分けられないので、読み取りで観察する。
    /// </summary>
    public List<string> ObserveText(string automationId, string until, TimeSpan timeout)
    {
        var observed = new List<string>();
        var deadline = DateTime.UtcNow + timeout;
        while (DateTime.UtcNow < deadline)
        {
            var text = MainWindow.FindFirstDescendant(cf => cf.ByAutomationId(automationId))?.Name;
            if (text is not null && (observed.Count == 0 || observed[^1] != text))
            {
                observed.Add(text);
            }
            if (text == until)
            {
                return observed;
            }
            Thread.Sleep(10);
        }
        throw new TimeoutException($"{timeout.TotalSeconds} 秒以内に '{until}' にならなかった。読んだ文字: [{string.Join(", ", observed)}]");
    }

    /// <summary>
    /// 自動化 ID が <paramref name="automationId"/> の要素を、メインウィンドウと、同じプロセスのポップアップの窓（WPF の Popup は別の窓）から探す。
    /// <paramref name="timeout"/> までに見つからなければ null。
    /// </summary>
    public AutomationElement? WaitForElementAnywhere(string automationId, TimeSpan timeout)
    {
        var deadline = DateTime.UtcNow + timeout;
        while (DateTime.UtcNow < deadline)
        {
            var found = MainWindow.FindFirstDescendant(cf => cf.ByAutomationId(automationId));
            if (found is null)
            {
                foreach (var window in _automation.GetDesktop().FindAllChildren(cf => cf.ByProcessId(_process.Id)))
                {
                    found = window.FindFirstDescendant(cf => cf.ByAutomationId(automationId));
                    if (found is not null)
                    {
                        break;
                    }
                }
            }
            if (found is not null)
            {
                return found;
            }
            Thread.Sleep(50);
        }
        return null;
    }

    /// <summary>
    /// 通常の手順で閉じる（ウィンドウの Close。終了時にレイアウトが保存される）。終了するまで待つ。
    /// 未保存の変更があって、終了時の確認が出たときは、Don't Save で答える（保存を確かめるテストは、自分で答える）。
    /// </summary>
    public void CloseNormally()
    {
        CloseWindowWhenEnabled();
        var deadline = DateTime.UtcNow + CloseTimeout;
        while (!_process.WaitForExit(200))
        {
            if (DateTime.UtcNow >= deadline)
            {
                throw new TimeoutException($"Editor.exe が {CloseTimeout.TotalSeconds} 秒以内に終わらない");
            }
            if (FindInAnyWindow("Unsaved.DontSave") is { } discard && discard.Patterns.Invoke.IsSupported)
            {
                discard.Patterns.Invoke.Pattern.Invoke();
            }
        }
        if (_process.ExitCode != 0)
        {
            throw new InvalidOperationException($"Editor.exe の終了コードが {_process.ExitCode}");
        }
    }

    // メインウィンドウと、同じプロセスのほかの窓（確認の画面など）から、自動化 ID の要素を探す。待たない。
    private AutomationElement? FindInAnyWindow(string automationId)
    {
        try
        {
            foreach (var window in _automation.GetDesktop().FindAllChildren(cf => cf.ByProcessId(_process.Id)))
            {
                if (window.FindFirstDescendant(cf => cf.ByAutomationId(automationId)) is { } found)
                {
                    return found;
                }
            }
        }
        catch (Exception exception) when (exception is InvalidOperationException or System.Runtime.InteropServices.COMException)
        {
            // 閉じている途中で、窓が消えた。次の周で探す。
        }
        return null;
    }

    /// <summary>メインウィンドウに閉じる操作を送る（終了時の確認が出るときは、出るだけで、終わるのを待たない）。</summary>
    public void RequestClose()
    {
        CloseWindowWhenEnabled();
    }

    /// <summary>プロセスが <paramref name="timeout"/> 以内に終わったか。</summary>
    public bool WaitForExit(TimeSpan timeout)
    {
        return _process.WaitForExit(timeout);
    }

    /// <summary>
    /// メインウィンドウを閉じる。<c>GetMainWindow</c> はプロセスの先頭の窓を返すので、フローティングのパネルの窓が先に出ていると、
    /// それを返してしまい、無効な窓への Close が ElementNotEnabledException（COM 0x80040200）で失敗する揺れになる。
    /// そのため、閉じる直前に自動化 ID が MainWindow の窓を、上限つきで探し直し、見つかった窓だけに Close を送る。
    /// 上限までに見つからなければ、起動時の窓へはフォールバックせず、理由を示して失敗させる（フローティングの窓を閉じて終了を待ちぼうけにしないため）。
    /// </summary>
    private void CloseWindowWhenEnabled()
    {
        CloseWhenFound(
            () => _application.GetAllTopLevelWindows(_automation).FirstOrDefault(w => IsMainWindow(() => w.AutomationId)),
            PostClose,
            TimeSpan.FromSeconds(10),
            TimeSpan.FromMilliseconds(100));
    }

    // FlaUI の Window.Close は使わない。タイトルバーの閉じるボタンを UI Automation で押すので、窓を前面にしてから命令を送る。
    // Scene View のクリックの直後など、フォーカスが動いている間だと、エラーを返さずに、命令が窓へ届かないことがある。
    internal static void PostClose(Window window)
    {
        // WM_CLOSE は、確認の画面が出ていて無効な窓にも届く。無効な間は送らず、呼び出し元に繰り返させる。
        // UI Automation の IsEnabled は WPF 側の値なので、ShowDialog が無効にした窓でも true になる。Win32 の値を見る。
        var handle = window.Properties.NativeWindowHandle.Value;
        if (!SceneView.NativeWindows.IsEnabled(handle))
        {
            throw new FlaUI.Core.Exceptions.ElementNotEnabledException();
        }
        SceneView.NativeWindows.PostClose(handle);
    }

    /// <summary>
    /// 窓の自動化 ID が MainWindow か。フローティングなどの窓は AutomationId を読むと PropertyNotSupportedException を投げることがあるので、
    /// 読めない窓は「MainWindow ではない」として扱う。
    /// </summary>
    internal static bool IsMainWindow(Func<string?> readAutomationId)
    {
        try
        {
            return readAutomationId() == "MainWindow";
        }
        catch (FlaUI.Core.Exceptions.PropertyNotSupportedException)
        {
            return false;
        }
    }

    /// <summary>
    /// <paramref name="find"/> が窓を返すまで、<paramref name="timeout"/> の間、<paramref name="interval"/> おきに探し、返った窓に <paramref name="close"/> を送る。
    /// 窓が見つからない間と、<see cref="FlaUI.Core.Exceptions.ElementNotEnabledException"/>（窓がまだ有効でない）の間は、期限まで繰り返す。
    /// 期限までに見つからなければ <see cref="TimeoutException"/> を投げる。
    /// </summary>
    internal static void CloseWhenFound<TWindow>(Func<TWindow?> find, Action<TWindow> close, TimeSpan timeout, TimeSpan interval)
        where TWindow : class
    {
        var deadline = DateTime.UtcNow + timeout;
        while (true)
        {
            try
            {
                var window = find();
                if (window is not null)
                {
                    close(window);
                    return;
                }
            }
            catch (FlaUI.Core.Exceptions.ElementNotEnabledException) when (DateTime.UtcNow < deadline)
            {
                // まだ有効でない。繰り返す。
            }
            if (DateTime.UtcNow >= deadline)
            {
                throw new TimeoutException($"自動化 ID が MainWindow の窓が {timeout.TotalSeconds} 秒以内に見つからない（窓が閉じられない）");
            }
            Thread.Sleep(interval);
        }
    }

    internal static int RunUntilExit(string workingDirectory, params string[] args)
    {
        return RunUntilExit(EditorExePath(), workingDirectory, args).ExitCode;
    }

    /// <summary><paramref name="exe"/> の Editor.exe を起動し、窓を出さずに終わるまで待つ。終了コードと標準エラーを返す。</summary>
    internal static (int ExitCode, string StandardError) RunUntilExit(string exe, string workingDirectory, string[] args)
    {
        using var process = StartProcess(args, workingDirectory, exe, redirectStandardError: true);
        try
        {
            var standardError = process.StandardError.ReadToEndAsync();
            if (!process.WaitForExit(LaunchTimeout))
            {
                throw new TimeoutException($"Editor.exe が {LaunchTimeout.TotalSeconds} 秒以内に終わらない");
            }
            return (process.ExitCode, standardError.GetAwaiter().GetResult());
        }
        finally
        {
            KillIfRunning(process);
        }
    }

    public void Dispose()
    {
        KillIfRunning(_process);
        _automation.Dispose();
        _process.Dispose();
        if (_ownedSettings is not null)
        {
            TryDelete(_ownedSettings);
        }
    }

    // 使い捨ての設定のフォルダ。消せなくても、テストは落とさない（一時フォルダに残るだけ）。
    private static void TryDelete(TempFolder folder)
    {
        try
        {
            folder.Dispose();
        }
        catch (IOException)
        {
        }
        catch (UnauthorizedAccessException)
        {
        }
    }

    private static void KillIfRunning(Process process)
    {
        try
        {
            if (!process.HasExited)
            {
                process.Kill(entireProcessTree: true);
                process.WaitForExit(CloseTimeout);
            }
        }
        catch (InvalidOperationException)
        {
            // すでに終わっている
        }
    }

    private static Process StartProcess(string[] args, string? workingDirectory = null, string? exe = null, bool redirectStandardError = false)
    {
        exe ??= EditorExePath();
        var startInfo = new ProcessStartInfo(exe)
        {
            UseShellExecute = false,
            WorkingDirectory = workingDirectory ?? Path.GetDirectoryName(exe)!,
            RedirectStandardError = redirectStandardError,
            StandardErrorEncoding = redirectStandardError ? System.Text.Encoding.UTF8 : null,
        };
        foreach (var arg in args)
        {
            startInfo.ArgumentList.Add(arg);
        }
        // 利用者のマウス・キーボード・フォーカスを奪わない。すべての起動の道で付ける。
        startInfo.ArgumentList.Add(EditorLaunchOptions.NoActivateArgument);
        return Process.Start(startInfo) ?? throw new InvalidOperationException($"起動できない: {exe}");
    }

    // テストの dll は Build/uitests/<構成>/ にある。Editor.exe は同じ構成の Build/bin/<構成>/ に出る。
    internal static string EditorExePath() => BuildOutput.BinFile("Editor.exe");
}
