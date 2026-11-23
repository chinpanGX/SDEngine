using System.Globalization;

namespace SDEngine.Editor.Core.Connection;

/// <summary>
/// Editor.exe の引数のうち、ランタイムの起動に関わるもの（N-21-08、X-03）。
/// <c>--port &lt;番号&gt;</c>（待ち受けのポートを固定する。開発用）、<c>--no-spawn</c>（ランタイムを起動せず、自分でつなぎに来るのを待つ。開発用）、
/// <c>--runtime-exe &lt;パス&gt;</c>（Runtime.exe の場所。既定はエディタの隣）、
/// <c>--runtime-arg &lt;引数&gt;</c>（ランタイムの起動の引数に、そのまま足す。何度でも書ける。統合テストの <c>--null-render</c> など）。
/// </summary>
public sealed record RuntimeStartupOptions
{
    public const string PortArgument = "--port";
    public const string NoSpawnArgument = "--no-spawn";
    public const string RuntimeExeArgument = "--runtime-exe";
    public const string RuntimeArgArgument = "--runtime-arg";

    /// <summary>開発用の入口（<c>--no-spawn</c>）のトークン。ランタイムも、<c>--session</c> が無いときは同じ値を使う（X-03）。</summary>
    public const string DevelopmentSession = "dev";

    /// <summary>待ち受けのポート。null なら OS が割り当てる。</summary>
    public int? Port { get; init; }

    /// <summary>true ならエディタがランタイムを起動する。</summary>
    public bool Spawn { get; init; } = true;

    public string RuntimeExePath { get; init; } = Path.Combine(AppContext.BaseDirectory, "Runtime.exe");

    public IReadOnlyList<string> RuntimeArguments { get; init; } = [];

    /// <summary>ランタイムの <c>--editor-pid</c> に渡すプロセス ID。null なら、このエディタ自身。統合テストが、エディタ役の別のプロセスを渡すために使う（孤児の対策の確かめ）。</summary>
    public int? EditorPid { get; init; }

    /// <summary>Editor.exe の引数から作る。実行ファイル自身の名前は含めない。ほかの引数は無視する。</summary>
    /// <exception cref="ArgumentException">値が足りない、または正しくない。</exception>
    public static RuntimeStartupOptions FromArgs(IReadOnlyList<string> args)
    {
        var options = new RuntimeStartupOptions();
        List<string> runtimeArguments = [];
        for (var i = 0; i < args.Count; i++)
        {
            switch (args[i])
            {
                case PortArgument:
                    var portText = Value(args, ref i, PortArgument);
                    if (!int.TryParse(portText, NumberStyles.None, CultureInfo.InvariantCulture, out var port)
                        || port is < 1 or > 65535)
                    {
                        throw new ArgumentException($"{PortArgument} の値が 1〜65535 の数でない: {portText}", nameof(args));
                    }
                    options = options with { Port = port };
                    break;
                case NoSpawnArgument:
                    options = options with { Spawn = false };
                    break;
                case RuntimeExeArgument:
                    options = options with { RuntimeExePath = Value(args, ref i, RuntimeExeArgument) };
                    break;
                case RuntimeArgArgument:
                    runtimeArguments.Add(Value(args, ref i, RuntimeArgArgument));
                    break;
            }
        }
        return options with { RuntimeArguments = runtimeArguments };
    }

    // 引数 args[i] の次を値として返し、i を進める。--runtime-arg の値は "--" で始まってよいので、"--" の確認はしない。
    private static string Value(IReadOnlyList<string> args, ref int i, string name)
    {
        if (i + 1 >= args.Count || string.IsNullOrWhiteSpace(args[i + 1]))
        {
            throw new ArgumentException($"{name} の次に値が必要", nameof(args));
        }
        i++;
        return args[i];
    }
}
