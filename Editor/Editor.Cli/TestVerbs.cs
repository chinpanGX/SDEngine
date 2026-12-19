using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace SDEngine.Editor.Cli;

/// <summary>
/// スクリプトのテストの実行（<c>test edit</c>、<c>test play</c>）。スクリプトをビルドしてから、
/// 同じフォルダの Runtime.exe にテストを実行させ、<c>{"ok","build","tests"}</c> を返す。
/// テストの失敗とビルドの誤りは結果の JSON で返す（終了コードは 0）。
/// </summary>
public static class TestVerbs
{
    private static readonly TimeSpan s_timeout = TimeSpan.FromMinutes(10);

    /// <summary><c>test edit [--filter &lt;regex&gt;]</c>: EditMode のテストを実行する。</summary>
    public static JsonNode Edit(CliContext context, CliArguments arguments) => Run(context, arguments, "edit");

    /// <summary><c>test play [--filter &lt;regex&gt;]</c>: PlayMode のテストを実行する。</summary>
    public static JsonNode Play(CliContext context, CliArguments arguments) => Run(context, arguments, "play");

    private static JsonNode Run(CliContext context, CliArguments arguments, string mode)
    {
        // ビルドの前に調べる。ビルドは最後に同じ Runtime.exe で型情報を書くので、あとで調べると
        // 「Runtime.exe が無い」がビルドの誤り（終了コード 0）として返ってしまう。
        var executable = Path.Combine(RenderVerbs.RuntimeDirectory, "Runtime.exe");
        if (!File.Exists(executable))
        {
            throw new CliException($"Runtime.exe が無い: {executable}");
        }
        var build = ScriptVerbs.Build(context, arguments);
        if (!build["ok"]!.GetValue<bool>())
        {
            return new JsonObject { ["ok"] = false, ["build"] = build, ["tests"] = new JsonArray() };
        }

        // ファイルは先に作らない。あるかどうかで、Runtime.exe が結果を書いたかを見分けるため。
        var results = Path.Combine(Path.GetTempPath(), $"sdengine-test-{Guid.NewGuid():N}.json");
        try
        {
            List<string> runtimeArguments = ["--run-tests", mode, "--project-dir", context.ProjectRoot, "--test-results", results];
            if (arguments.Get("filter") is { } filter)
            {
                runtimeArguments.AddRange(["--test-filter", filter]);
            }
            var run = RenderVerbs.Launcher.Run(executable, runtimeArguments, context.ProjectRoot, s_timeout);
            var detail = $"終了コード {(run.ExitCode is { } code ? Invariant(code) : "なし")}、標準出力の最後の行: {run.LastLine}、標準エラーの最後の行: {run.LastErrorLine}";
            if (run.ExitCode is null)
            {
                throw new CliException($"Runtime.exe が {Invariant((int)s_timeout.TotalMinutes)} 分で終わらないので止めた（{detail}）");
            }
            if (!File.Exists(results))
            {
                throw new CliException($"Runtime.exe がテストの結果を書かずに終わった（{detail}）");
            }
            var tests = ReadTests(results)
                ?? throw new CliException($"Runtime.exe のテストの結果を読めない（{detail}）");
            // 1 はテストの失敗を表す。ほかは、結果を書いたあとに落ちたときなどで、結果を信用しない。
            if (run.ExitCode is not (0 or 1))
            {
                throw new CliException($"Runtime.exe がテストの結果を書いたあとに異常終了した（{detail}）");
            }
            // 終了コードからは決めない。合うテストが無いとき（0 件）は、全部合格と同じにする。
            var ok = tests.All(test => test!["passed"]!.GetValue<bool>());
            return new JsonObject { ["ok"] = ok, ["build"] = build, ["tests"] = tests };
        }
        finally
        {
            File.Delete(results);
        }
    }

    // 読めないときは null。呼ぶ側が、Runtime.exe の終了コードを付けて失敗にする。
    private static JsonArray? ReadTests(string path)
    {
        JsonNode? root;
        try
        {
            root = JsonNode.Parse(File.ReadAllText(path));
        }
        catch (JsonException)
        {
            return null;
        }
        if (root is not JsonObject document || document["tests"] is not JsonArray tests
            || !tests.All(test => test is JsonObject item && item["passed"] is JsonValue passed && passed.TryGetValue<bool>(out _)))
        {
            return null;
        }
        // 要素は Runtime.exe が書いたまま返す。親から外さないと、別の JSON に入れられない。
        document.Remove("tests");
        return tests;
    }

    private static string Invariant(int value) => value.ToString(CultureInfo.InvariantCulture);
}
