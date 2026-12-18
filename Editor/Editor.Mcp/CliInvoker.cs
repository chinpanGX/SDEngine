using System.Text.Json;
using SDEngine.Editor.Cli;

namespace SDEngine.Editor.Mcp;

/// <summary>Editor.Cli を 1 回呼んだ結果。終了コードは 0 が成功、1 が操作の失敗、2 が使い方の誤り。</summary>
public readonly record struct CliInvocation(int ExitCode, string Output, string Error);

/// <summary>
/// ツールの引数から Editor.Cli の引数の列を作り、Editor.Cli をプロセスの中で呼ぶ。
/// <paramref name="run"/> を渡さなければ <see cref="CliApp.Run"/> を呼ぶ。
/// </summary>
public sealed class CliInvoker(string projectRoot, Func<string[], TextWriter, TextWriter, int>? run = null)
{
    // Editor.Cli は static な状態を持ち、Console もプロセスに 1 つなので、サーバーが複数あっても 1 つずつ実行する。
    private static readonly SemaphoreSlim s_gate = new(1, 1);

    private readonly Func<string[], TextWriter, TextWriter, int> _run = run ?? CliApp.Run;

    /// <summary>
    /// <c>[グループ] 動詞 引数… [--オプション 値…] --project フォルダ</c> の順の列を作る。
    /// 作れないとき（必須の引数が無い、知らない名前、形の違う値）は null を返し、<paramref name="error"/> に理由を入れる。
    /// </summary>
    public string[]? BuildArguments(
        CliCommand command, CliCommandOption outOption, IDictionary<string, JsonElement>? arguments, out string error)
    {
        error = string.Empty;
        var values = arguments is null
            ? []
            : arguments.Where(p => p.Value.ValueKind != JsonValueKind.Null)
                .ToDictionary(p => p.Key, p => p.Value, StringComparer.Ordinal);
        List<string> args = command.Group is null ? [command.Verb] : [command.Group, command.Verb];

        string? skipped = null;
        foreach (var argument in command.Arguments)
        {
            if (!values.Remove(argument.Name, out var value))
            {
                if (argument.Required)
                {
                    error = $"引数 {argument.Name} がありません";
                    return null;
                }

                skipped ??= argument.Name;
                continue;
            }

            // 位置で渡すので、前の引数を飛ばすと、後ろの引数が前の引数として読まれてしまう。
            if (skipped is not null)
            {
                error = $"引数 {argument.Name} を渡すときは、引数 {skipped} も要ります";
                return null;
            }

            if (!argument.Variadic)
            {
                args.Add(Text(value));
            }
            else if (value.ValueKind == JsonValueKind.Array)
            {
                args.AddRange(value.EnumerateArray().Select(Text));
            }
            else
            {
                error = $"引数 {argument.Name} は配列で渡します";
                return null;
            }
        }

        foreach (var option in command.Options.Append(outOption))
        {
            if (!values.Remove(option.Name, out var value))
            {
                continue;
            }

            if (option.Value is not null)
            {
                args.Add("--" + option.Name);
                args.Add(Text(value));
            }
            else if (value.ValueKind is not (JsonValueKind.True or JsonValueKind.False))
            {
                error = $"オプション {option.Name} は true か false で渡します";
                return null;
            }
            else if (value.ValueKind == JsonValueKind.True)
            {
                args.Add("--" + option.Name);
            }
        }

        if (values.Count > 0)
        {
            error = $"知らない引数です: {string.Join(", ", values.Keys.Order(StringComparer.Ordinal))}";
            return null;
        }

        args.Add("--project");
        args.Add(projectRoot);
        return [.. args];
    }

    /// <summary>
    /// Editor.Cli を呼ぶ。同時に呼ばれても 1 つずつ実行する。実行のあいだ <see cref="Console.Out"/> を
    /// 標準エラーに向けるのは、標準出力が MCP の通信だけに使われ、ほかの文字が混ざると通信が壊れるため。
    /// </summary>
    public async Task<CliInvocation> RunAsync(string[] args, CancellationToken cancellationToken = default)
    {
        await s_gate.WaitAsync(cancellationToken).ConfigureAwait(false);
        try
        {
            // 通信を読むスレッドを、ファイルの読み書きのあいだ止めない。
            return await Task.Run(() => RunRedirected(args), CancellationToken.None).ConfigureAwait(false);
        }
        finally
        {
            s_gate.Release();
        }
    }

    private CliInvocation RunRedirected(string[] args)
    {
        using var output = new StringWriter();
        using var error = new StringWriter();
        var consoleOut = Console.Out;
        Console.SetOut(Console.Error);
        try
        {
            var code = _run(args, output, error);
            return new CliInvocation(code, output.ToString(), error.ToString());
        }
        finally
        {
            Console.SetOut(consoleOut);
        }
    }

    // 文字列でない値（数、配列）は JSON の文字のまま渡す。Editor.Cli の値は JSON の形で書くものが多いため。
    private static string Text(JsonElement value) =>
        value.ValueKind == JsonValueKind.String ? value.GetString()! : value.GetRawText();
}
