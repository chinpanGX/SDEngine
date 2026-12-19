using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.Text;
using System.Text.Json.Nodes;

namespace SDEngine.Editor.Cli;

/// <summary>Runtime.exe を起こした結果。</summary>
/// <param name="ExitCode">終了コード。時間内に終わらずに止めたときは null。</param>
/// <param name="LastLine">標準出力の最後の行（無ければ空）。</param>
/// <param name="LastErrorLine">標準エラーの最後の行（無ければ空）。Runtime.exe は、警告とエラーのログをここに書く。</param>
public readonly record struct RuntimeRunResult(int? ExitCode, string LastLine, string LastErrorLine = "");

/// <summary>Runtime.exe を起こして終わるまで待つところ。テストが差し替える。</summary>
public interface IRuntimeLauncher
{
    RuntimeRunResult Run(string executable, IReadOnlyList<string> arguments, string workingDirectory, TimeSpan timeout);
}

/// <summary>シーンの描画（<c>render</c>）。同じフォルダの Runtime.exe をヘッドレスの撮影で起こし、PNG に描かせる。</summary>
public static class RenderVerbs
{
    private static readonly TimeSpan s_timeout = TimeSpan.FromMinutes(10);

    /// <summary>Runtime.exe を起こすところ。</summary>
    public static IRuntimeLauncher Launcher { get; set; } = new ProcessLauncher();

    /// <summary>Runtime.exe のあるフォルダ。既定は Editor.Cli.exe と同じフォルダ。</summary>
    public static string RuntimeDirectory { get; set; } = AppContext.BaseDirectory;

    /// <summary>
    /// <c>render &lt;scene&gt; --out &lt;png&gt; [--resolution &lt;幅&gt;x&lt;高さ&gt;] [--frames &lt;N&gt;]</c>:
    /// シーンを PNG に描き、<c>{"path","width","height"}</c> を返す。描くカメラはランタイムが決める。
    /// </summary>
    public static JsonNode Render(CliContext context, CliArguments arguments)
    {
        var scene = context.Resolve(arguments.Positionals[0]);
        var png = context.Resolve(arguments.Get("out") ?? throw new CliUsageException("render には --out <png> が要る"));
        var (width, height) = ParseResolution(arguments.Get("resolution") ?? "1280x720");
        var frames = ParsePositive(arguments.Get("frames") ?? "1")
            ?? throw new CliUsageException($"--frames は 1 以上の整数: {arguments.Get("frames")}");
        if (!File.Exists(scene))
        {
            throw new CliException($"ファイルが無い: {scene}");
        }
        var executable = Path.Combine(RuntimeDirectory, "Runtime.exe");
        if (!File.Exists(executable))
        {
            throw new CliException($"Runtime.exe が無い: {executable}");
        }
        Directory.CreateDirectory(Path.GetDirectoryName(png)!);
        // 前の実行の PNG を、今回できたものと取り違えない。
        File.Delete(png);

        var run = Launcher.Run(
            executable,
            [
                "--scene", scene,
                "--project-dir", context.ProjectRoot,
                "--resolution", $"{Invariant(width)}x{Invariant(height)}",
                "--frames", Invariant(frames),
                "--capture", png,
            ],
            context.ProjectRoot,
            s_timeout);
        var detail = $"終了コード {(run.ExitCode is { } code ? Invariant(code) : "なし")}、標準出力の最後の行: {run.LastLine}";
        if (run.ExitCode is null)
        {
            throw new CliException($"Runtime.exe が {Invariant((int)s_timeout.TotalMinutes)} 分で終わらないので止めた（{detail}）");
        }
        if (run.ExitCode != 0)
        {
            throw new CliException($"Runtime.exe が失敗した（{detail}）");
        }
        if (!File.Exists(png))
        {
            throw new CliException($"Runtime.exe が PNG を作らなかった: {png}（{detail}）");
        }
        return new JsonObject { ["path"] = png, ["width"] = width, ["height"] = height };
    }

    private static (int Width, int Height) ParseResolution(string text)
    {
        var parts = text.Split('x');
        return parts.Length == 2 && ParsePositive(parts[0]) is { } width && ParsePositive(parts[1]) is { } height
            ? (width, height)
            : throw new CliUsageException($"--resolution は <幅>x<高さ>: {text}");
    }

    private static int? ParsePositive(string text)
    {
        return int.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out var value) && value > 0 ? value : null;
    }

    private static string Invariant(int value) => value.ToString(CultureInfo.InvariantCulture);

    private sealed class ProcessLauncher : IRuntimeLauncher
    {
        public RuntimeRunResult Run(string executable, IReadOnlyList<string> arguments, string workingDirectory, TimeSpan timeout)
        {
            var start = new ProcessStartInfo(executable)
            {
                WorkingDirectory = workingDirectory,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
                UseShellExecute = false,
                CreateNoWindow = true,
                StandardOutputEncoding = Encoding.UTF8,
                StandardErrorEncoding = Encoding.UTF8,
            };
            foreach (var argument in arguments)
            {
                start.ArgumentList.Add(argument);
            }
            Process? process;
            try
            {
                process = Process.Start(start);
            }
            catch (Win32Exception e)
            {
                throw new CliException($"Runtime.exe を起こせない: {executable} {e.Message}");
            }
            if (process is null)
            {
                throw new CliException($"Runtime.exe を起こせない: {executable}");
            }
            using (process)
            {
                // パイプが詰まって Runtime.exe が止まらないように、両方を読み続ける。
                var output = process.StandardOutput.ReadToEndAsync();
                var error = process.StandardError.ReadToEndAsync();
                var exited = process.WaitForExit(timeout);
                if (!exited)
                {
                    process.Kill(entireProcessTree: true);
                    process.WaitForExit();
                }
                return new RuntimeRunResult(exited ? process.ExitCode : null, LastLineOf(output.Result), LastLineOf(error.Result));
            }
        }

        private static string LastLineOf(string text)
        {
            return text.Split('\n', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries).LastOrDefault() ?? "";
        }
    }
}
