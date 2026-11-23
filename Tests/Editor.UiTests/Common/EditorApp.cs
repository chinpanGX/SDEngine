using System.Diagnostics;
using FlaUI.Core;
using FlaUI.Core.AutomationElements;
using FlaUI.UIA3;
using SDEngine.Editor.Core.Settings;

namespace SDEngine.Editor.UiTests;

/// <summary>
/// 本物の Editor.exe を `--settings-dir` 付きで起動し、閉じるまで待つ補助（D-EDT-16）。
/// 設定のフォルダを替えるので、テストが利用者の本物の設定を壊さない。
/// </summary>
public sealed class EditorApp : IDisposable
{
    private static readonly TimeSpan LaunchTimeout = TimeSpan.FromSeconds(30);
    private static readonly TimeSpan CloseTimeout = TimeSpan.FromSeconds(30);

    private readonly Process _process;
    private readonly UIA3Automation _automation;
    private readonly Application _application;

    private EditorApp(Process process, UIA3Automation automation, Application application, Window mainWindow)
    {
        _process = process;
        _automation = automation;
        _application = application;
        MainWindow = mainWindow;
    }

    public Window MainWindow { get; }

    /// <summary>Editor.exe を起動し、メインウィンドウが出るまで待つ。</summary>
    public static EditorApp Launch(string settingsDir)
    {
        var process = StartProcess(["--settings-dir", settingsDir]);
        UIA3Automation? automation = null;
        try
        {
            automation = new UIA3Automation();
            var application = Application.Attach(process.Id);
            var window = application.GetMainWindow(automation, LaunchTimeout)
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
    /// 通常の手順で閉じる（ウィンドウの Close。終了時にレイアウトが保存される）。終了するまで待つ。
    /// </summary>
    public void CloseNormally()
    {
        MainWindow.Close();
        if (!_process.WaitForExit(CloseTimeout))
        {
            throw new TimeoutException($"Editor.exe が {CloseTimeout.TotalSeconds} 秒以内に終わらない");
        }
        if (_process.ExitCode != 0)
        {
            throw new InvalidOperationException($"Editor.exe の終了コードが {_process.ExitCode}");
        }
    }

    internal static int RunUntilExit(string workingDirectory, params string[] args)
    {
        using var process = StartProcess(args, workingDirectory);
        try
        {
            if (!process.WaitForExit(LaunchTimeout))
            {
                throw new TimeoutException($"Editor.exe が {LaunchTimeout.TotalSeconds} 秒以内に終わらない");
            }
            return process.ExitCode;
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

    private static Process StartProcess(string[] args, string? workingDirectory = null)
    {
        var exe = EditorExePath();
        var startInfo = new ProcessStartInfo(exe)
        {
            UseShellExecute = false,
            WorkingDirectory = workingDirectory ?? Path.GetDirectoryName(exe)!,
        };
        foreach (var arg in args)
        {
            startInfo.ArgumentList.Add(arg);
        }
        // 利用者のマウス・キーボード・フォーカスを奪わない（D-PH-31）。すべての起動の道で付ける。
        startInfo.ArgumentList.Add(EditorLaunchOptions.NoActivateArgument);
        return Process.Start(startInfo) ?? throw new InvalidOperationException($"起動できない: {exe}");
    }

    // テストの dll は Build/uitests/<構成>/ にある。Editor.exe は同じ構成の Build/bin/<構成>/ に出る。
    private static string EditorExePath()
    {
        var configuration = new DirectoryInfo(AppContext.BaseDirectory.TrimEnd(Path.DirectorySeparatorChar)).Name;
        for (var directory = new DirectoryInfo(AppContext.BaseDirectory); directory != null; directory = directory.Parent)
        {
            if (File.Exists(Path.Combine(directory.FullName, "SDEngine.slnx")))
            {
                return Path.Combine(directory.FullName, "Build", "bin", configuration, "Editor.exe");
            }
        }
        throw new InvalidOperationException("リポジトリの直下（SDEngine.slnx）が見つからない");
    }
}
