using System.Text.RegularExpressions;

namespace SDEngine.Editor.Mcp;

/// <summary>命令と MCP のツールの名前の対応。</summary>
public static partial class ToolNaming
{
    /// <summary>グループが null の命令（シーンの操作）に付ける頭。</summary>
    public const string SceneGroup = "scene";

    /// <summary><c>&lt;グループ&gt;_&lt;動詞&gt;</c>。動詞の <c>-</c> は <c>_</c> にする。</summary>
    public static string ToolName(CliCommand command) =>
        $"{command.Group ?? SceneGroup}_{command.Verb.Replace('-', '_')}";

    /// <summary>
    /// ツールの名前から命令を引く表を作る。名前の重なりと、MCP の名前に使えない文字は、
    /// 起動のときに気づけるよう例外にする。
    /// </summary>
    public static IReadOnlyDictionary<string, CliCommand> Index(IEnumerable<CliCommand> commands)
    {
        var index = new Dictionary<string, CliCommand>(StringComparer.Ordinal);
        foreach (var command in commands)
        {
            var name = ToolName(command);
            if (!ValidName().IsMatch(name))
            {
                throw new InvalidOperationException($"MCP のツールの名前に使えない文字があります: {name}");
            }

            if (!index.TryAdd(name, command))
            {
                throw new InvalidOperationException($"ツールの名前が重なっています: {name}");
            }
        }

        return index;
    }

    [GeneratedRegex("^[A-Za-z0-9_-]+$")]
    private static partial Regex ValidName();
}
