namespace SDEngine.Editor.Cli;

/// <summary>位置の引数と、<c>--名前 値</c> か <c>--名前</c>（値なし）のオプションに分けた引数。</summary>
public sealed class CliArguments
{
    /// <summary>どの操作でも使えるオプション（値を取るか）。</summary>
    public static readonly IReadOnlyDictionary<string, bool> CommonOptions = new Dictionary<string, bool>
    {
        ["project"] = true,
        ["out"] = true,
    };

    private readonly Dictionary<string, string?> _options;

    private CliArguments(List<string> positionals, Dictionary<string, string?> options)
    {
        Positionals = positionals;
        _options = options;
    }

    public IReadOnlyList<string> Positionals { get; }

    /// <summary>オプションを分ける。知らないオプションと値の欠けは <see cref="CliUsageException"/>。</summary>
    /// <param name="known">共通のオプションのほかに使えるもの（名前から、値を取るか）。</param>
    public static CliArguments Parse(IEnumerable<string> args, IReadOnlyDictionary<string, bool> known)
    {
        var positionals = new List<string>();
        var options = new Dictionary<string, string?>(StringComparer.Ordinal);
        using var e = args.GetEnumerator();
        while (e.MoveNext())
        {
            var arg = e.Current;
            if (!arg.StartsWith("--", StringComparison.Ordinal) || arg.Length == 2)
            {
                positionals.Add(arg);
                continue;
            }
            var name = arg[2..];
            if (!known.TryGetValue(name, out var takesValue) && !CommonOptions.TryGetValue(name, out takesValue))
            {
                throw new CliUsageException($"知らないオプション: {arg}");
            }
            if (!takesValue)
            {
                options[name] = null;
                continue;
            }
            if (!e.MoveNext())
            {
                throw new CliUsageException($"オプションに値が無い: {arg}");
            }
            options[name] = e.Current;
        }
        return new CliArguments(positionals, options);
    }

    public bool Has(string name) => _options.ContainsKey(name);

    public string? Get(string name) => _options.GetValueOrDefault(name);
}
