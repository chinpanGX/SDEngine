using System.Text.RegularExpressions;

namespace SDEngine.Editor.Core.Scripts;

/// <summary>cl.exe と link.exe の出力から、エラーの行を取り出す。警告は返さない。</summary>
public static partial class CompilerOutputParser
{
    public static IReadOnlyList<ScriptBuildError> Parse(string output)
    {
        var errors = new List<ScriptBuildError>();
        foreach (var raw in output.Split('\n'))
        {
            var line = raw.TrimEnd('\r');
            var located = LocatedError().Match(line);
            if (located.Success)
            {
                errors.Add(new ScriptBuildError(located.Groups["file"].Value,
                    int.Parse(located.Groups["line"].Value, System.Globalization.CultureInfo.InvariantCulture),
                    located.Groups["message"].Value));
                continue;
            }

            var other = UnlocatedError().Match(line);
            if (other.Success)
            {
                // "LINK" と "cl" はツールの名前で、ファイルではない。
                var file = other.Groups["file"].Value;
                var isTool = file is "LINK" or "cl" || file.StartsWith("cl ", StringComparison.Ordinal);
                errors.Add(new ScriptBuildError(isTool ? "" : file, 0, other.Groups["message"].Value));
            }
        }

        return errors;
    }

    // 例: C:\p\Bad.cpp(3,17): error C2440: ...（列は /diagnostics の設定で付くことがある）
    [GeneratedRegex(@"^(?<file>.+?)\((?<line>\d+)(?:,\d+)?\)\s*:\s*(?<message>(?:fatal )?error \w+\s*:.*)$")]
    private static partial Regex LocatedError();

    // 例: Health.obj : error LNK2019: ...、LINK : fatal error LNK1181: ...
    [GeneratedRegex(@"^(?<file>.+?)\s+:\s+(?<message>(?:fatal )?error \w+\s*:.*)$")]
    private static partial Regex UnlocatedError();
}
