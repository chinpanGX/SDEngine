using System.Security.Cryptography;
using System.Text.RegularExpressions;
using SDEngine.Editor.Cli;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

/// <summary>Editor.Cli を呼んだ結果。</summary>
public readonly record struct CliResult(int ExitCode, string Output, string Error);

/// <summary>
/// Editor.Cli のテストの土台。一時のプロジェクトのフォルダ（<c>Assets/</c> を持つ）を作って消し、
/// <see cref="CliApp.Run"/> を標準出力と標準エラーを受け取って呼ぶ。
/// </summary>
public sealed partial class CliTestHost : IDisposable
{
    public CliTestHost()
    {
        Root = Path.Combine(Path.GetTempPath(), "sdengine-cli-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(Path.Combine(Root, "Assets"));
    }

    /// <summary>一時のプロジェクトのフォルダ。</summary>
    public string Root { get; }

    public void Dispose()
    {
        Directory.Delete(Root, recursive: true);
    }

    /// <summary>
    /// 引数のとおりに呼ぶ。引数があれば、最後に <c>--project</c> でこのプロジェクトを渡す
    /// （テストが今のフォルダに依らないため）。
    /// </summary>
    public CliResult Run(params string[] args)
    {
        var all = args.Length == 0 ? args : [.. args, "--project", Root];
        using var output = new StringWriter();
        using var error = new StringWriter();
        var code = CliApp.Run(all, output, error);
        return new CliResult(code, output.ToString(), error.ToString());
    }

    /// <summary>プロジェクトの中のパス（「/」区切りの相対パス）を絶対パスにする。</summary>
    public string PathOf(string relative) => Path.Combine(Root, relative);

    [GeneratedRegex(@"\b[0-9a-f]{32}\b")]
    private static partial Regex Guid32();

    [GeneratedRegex(@"(?<=&|fileID: )-?\d+")]
    private static partial Regex FileId();

    /// <summary>新しくできる ID（GUID、fileID）を、種類ごとに出てきた順の番号に置き換える。</summary>
    public static string NormalizeIds(string text)
    {
        return Number(Number(text, Guid32(), "guid"), FileId(), "id");

        static string Number(string text, Regex pattern, string prefix)
        {
            var numbers = new Dictionary<string, int>(StringComparer.Ordinal);
            return pattern.Replace(text, match =>
            {
                if (!numbers.TryGetValue(match.Value, out var number))
                {
                    number = numbers.Count;
                    numbers[match.Value] = number;
                }
                return $"<{prefix}{number}>";
            });
        }
    }

    /// <summary>2 つのファイルのバイト列が完全に一致する。</summary>
    public static void AssertSameBytes(string expectedPath, string actualPath)
    {
        Assert.True(File.ReadAllBytes(expectedPath).AsSpan().SequenceEqual(File.ReadAllBytes(actualPath)),
            $"バイト列が違う: {expectedPath} と {actualPath}");
    }

    /// <summary>ファイルの中身のハッシュ。前後で比べて、ファイルが変わっていないことを確かめる。</summary>
    public static string Hash(string path) => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path)));
}
