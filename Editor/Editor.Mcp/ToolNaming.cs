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

    /// <summary>
    /// 命令の引数の名前から、ツールの入力の項目の名前を作る。CLI の使い方は、選べる値を <c>a|b</c>、
    /// 省ける部分を <c>[ ]</c> で書くが、AI の側は英数字と <c>_ . -</c> だけの名前しか受け付けず、
    /// 1 つでも合わないとツールごと断る。合う名前はそのまま返す。合わない名前は表で読み替え、
    /// 表に無ければ起動のときに気づけるよう例外にする。
    /// </summary>
    public static string PropertyName(string argumentName)
    {
        if (ValidPropertyName().IsMatch(argumentName))
        {
            return argumentName;
        }

        return s_propertyNames.TryGetValue(argumentName, out var name)
            ? name
            : throw new InvalidOperationException(
                $"MCP の項目の名前に使えない文字があります。ToolNaming の表に読み替えを足してください: {argumentName}");
    }

    // 選べる値を並べた書き方からは、意味の分かる名前を機械的に作れないので、書き方ごとに名前を決める。
    private static readonly Dictionary<string, string> s_propertyNames = new(StringComparer.Ordinal)
    {
        ["scene|volume|material|component|system"] = "kind",
        ["parent-id|root"] = "parent",
        ["type.field[.index]"] = "field",
        ["true|false"] = "value",
    };

    [GeneratedRegex("^[A-Za-z0-9_-]+$")]
    private static partial Regex ValidName();

    [GeneratedRegex("^[a-zA-Z0-9_.-]{1,64}$")]
    private static partial Regex ValidPropertyName();
}
