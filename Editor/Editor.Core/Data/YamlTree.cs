using System.Globalization;
using System.Text;
using VYaml.Parser;

namespace SDEngine.Editor.Core.Data;

internal enum YamlNodeKind
{
    Scalar,
    Map,
    Seq,
}

/// <summary>
/// シーンのファイルの 1 つのドキュメントの本文を持つ木。型の意味は知らない。
/// 未知のコンポーネントと、型情報から無くなったフィールドを、そのまま保持して書き戻すために使う。
/// </summary>
internal sealed class YamlNode
{
    private YamlNode(YamlNodeKind kind)
    {
        Kind = kind;
    }

    public YamlNodeKind Kind { get; }

    /// <summary>Scalar の文字列。引用符は含まない。</summary>
    public string Text { get; private init; } = string.Empty;

    public bool Quoted { get; private init; }

    /// <summary>
    /// 読んだファイルで、値が何も書かれていなかった Scalar か（"key: " の形）。Unity は空の文字列をこの形で書く。
    /// 書くときにこの形を残すかは、<see cref="YamlTree.EmitEntries"/> の引数で選ぶ。
    /// </summary>
    public bool IsBareEmpty { get; private init; }

    /// <summary>Map と Seq を 1 行（{...}、[...]）で書くか。</summary>
    public bool Flow { get; private init; }

    public List<KeyValuePair<string, YamlNode>> Entries { get; } = [];

    public List<YamlNode> Items { get; } = [];

    public static YamlNode Scalar(string text, bool quoted = false)
    {
        return new YamlNode(YamlNodeKind.Scalar) { Text = text, Quoted = quoted };
    }

    public static YamlNode BareEmpty()
    {
        return new YamlNode(YamlNodeKind.Scalar) { IsBareEmpty = true };
    }

    public static YamlNode Map(bool flow)
    {
        return new YamlNode(YamlNodeKind.Map) { Flow = flow };
    }

    public static YamlNode Seq(bool flow)
    {
        return new YamlNode(YamlNodeKind.Seq) { Flow = flow };
    }

    public YamlNode? Get(string key)
    {
        foreach (var (name, value) in this.Entries)
        {
            if (name == key)
            {
                return value;
            }
        }
        return null;
    }

    /// <summary>Scalar か、無ければ null。</summary>
    public string? GetText(string key)
    {
        return this.Get(key) is { Kind: YamlNodeKind.Scalar } node ? node.Text : null;
    }
}

internal static class YamlTree
{
    /// <summary>引用符が要らない、読み違えようのない文字だけの文字列か。</summary>
    private static bool IsPlainSafe(string text)
    {
        if (text.Length == 0 || text is "true" or "false" or "null" or "~" or "yes" or "no" or "on" or "off")
        {
            return false;
        }
        return text.All(IsPlainChar);
    }

    private static bool IsPlainChar(char c)
    {
        return c is (>= 'a' and <= 'z') or (>= 'A' and <= 'Z') or (>= '0' and <= '9') or '_' or '.' or '-' or '+' or '/';
    }

    /// <summary>空白 1 つで区切った 2 つ以上の語か。語は、英数字で始まり、引用符の要らない文字だけ。</summary>
    private static bool IsPlainWords(string text)
    {
        var words = text.Split(' ');
        return words.Length > 1 && words.All(word => word.Length > 0 && char.IsAsciiLetterOrDigit(word[0]) && word.All(IsPlainChar));
    }

    public static string Quote(string value)
    {
        var builder = new StringBuilder("\"");
        foreach (var c in value)
        {
            switch (c)
            {
                case '"':
                    builder.Append("\\\"");
                    break;
                case '\\':
                    builder.Append("\\\\");
                    break;
                case '\n':
                    builder.Append("\\n");
                    break;
                case '\r':
                    builder.Append("\\r");
                    break;
                case '\t':
                    builder.Append("\\t");
                    break;
                default:
                    if (c < 0x20)
                    {
                        builder.Append("\\x").Append(((int)c).ToString("X2", CultureInfo.InvariantCulture));
                    }
                    else
                    {
                        builder.Append(c);
                    }
                    break;
            }
        }
        return builder.Append('"').ToString();
    }

    private static string ScalarText(YamlNode node)
    {
        return node.Quoted || !IsPlainSafe(node.Text) ? Quote(node.Text) : node.Text;
    }

    private static string FlowText(YamlNode node)
    {
        switch (node.Kind)
        {
            case YamlNodeKind.Scalar:
                return ScalarText(node);
            case YamlNodeKind.Map:
                return "{" + string.Join(", ", node.Entries.Select(entry => $"{entry.Key}: {FlowText(entry.Value)}")) + "}";
            default:
                return "[" + string.Join(", ", node.Items.Select(FlowText)) + "]";
        }
    }

    private static bool IsInline(YamlNode node)
    {
        return node.Kind == YamlNodeKind.Scalar || node.Flow
            || (node.Kind == YamlNodeKind.Map && node.Entries.Count == 0)
            || (node.Kind == YamlNodeKind.Seq && node.Items.Count == 0);
    }

    /// <summary>
    /// 項目を、indent 個の空白の位置から書く。ブロックの並びは、Unity と同じく鍵と同じ位置に "- " を置く。
    /// 各行の終わりに LF を付ける。
    /// </summary>
    /// <param name="builder">書く先。</param>
    /// <param name="entries">書く項目。</param>
    /// <param name="indent">行の頭に置く空白の数。</param>
    /// <param name="keepBareEmpty">
    /// 真なら、<see cref="YamlNode.IsBareEmpty"/> の値を、読んだときと同じく何も書かずに出す。偽なら "" と書く。
    /// 真なら、空白を挟む語も、引用符なしで出す（Unity が書くファイルの形）。
    /// 1 行の形（{...}）の中の値は、どちらでも "" と書く。
    /// </param>
    public static void EmitEntries(
        StringBuilder builder, IEnumerable<KeyValuePair<string, YamlNode>> entries, int indent, bool keepBareEmpty = false)
    {
        var pad = new string(' ', indent);
        foreach (var (key, value) in entries)
        {
            if (IsInline(value))
            {
                builder.Append(pad).Append(key).Append(": ").Append(InlineText(value, keepBareEmpty)).Append('\n');
            }
            else if (value.Kind == YamlNodeKind.Map)
            {
                builder.Append(pad).Append(key).Append(":\n");
                EmitEntries(builder, value.Entries, indent + 2, keepBareEmpty);
            }
            else
            {
                builder.Append(pad).Append(key).Append(":\n");
                foreach (var item in value.Items)
                {
                    EmitSeqItem(builder, item, indent, keepBareEmpty);
                }
            }
        }
    }

    private static string InlineText(YamlNode node, bool keepBareEmpty)
    {
        if (node.Kind == YamlNodeKind.Scalar)
        {
            if (keepBareEmpty && node.IsBareEmpty)
            {
                return string.Empty;
            }
            // Unity は、空白を挟む語（項目の名前 Cutoff freq など）を引用符なしで書く。触っていない行を、保存で変えない。
            return keepBareEmpty && !node.Quoted && IsPlainWords(node.Text) ? node.Text : ScalarText(node);
        }
        return FlowText(node);
    }

    private static void EmitSeqItem(StringBuilder builder, YamlNode item, int indent, bool keepBareEmpty)
    {
        var pad = new string(' ', indent);
        if (IsInline(item))
        {
            builder.Append(pad).Append("- ").Append(InlineText(item, keepBareEmpty)).Append('\n');
            return;
        }
        if (item.Kind != YamlNodeKind.Map)
        {
            throw new NotSupportedException("並びの中の並びは書けない");
        }
        // 最初の項目は "- " と同じ行に置き、残りは 2 つ下げて揃える。
        var inner = new StringBuilder();
        EmitEntries(inner, item.Entries, indent + 2, keepBareEmpty);
        var text = inner.ToString();
        builder.Append(pad).Append("- ").Append(text.AsSpan(indent + 2));
    }

    /// <summary>VYaml でドキュメントの本文を木にする。誤りは YamlException。</summary>
    /// <param name="body">YAML の本文。</param>
    /// <param name="rejectRemainder">真なら、最初の要素のあとに余りがあるときに断る。偽なら、余りを読まない。</param>
    /// <exception cref="VYaml.YamlException">
    /// YAML として読めないとき。字句の誤りは <see cref="YamlTokenizerException"/>、構文の誤りは <see cref="YamlParserException"/>。
    /// </exception>
    /// <exception cref="InvalidDataException">本文が空のとき。<paramref name="rejectRemainder"/> が真で、余りがあるとき。</exception>
    public static YamlNode Parse(string body, bool rejectRemainder = false)
    {
        var parser = YamlParser.FromBytes(Encoding.UTF8.GetBytes(body));
        while (parser.Read())
        {
            if (parser.CurrentEventType is ParseEventType.MappingStart or ParseEventType.SequenceStart or ParseEventType.Scalar)
            {
                // ReadNode は、要素の次のイベントまで進めて返す。
                var node = ReadNode(ref parser);
                while (rejectRemainder && parser.CurrentEventType is not ParseEventType.StreamEnd)
                {
                    if (parser.CurrentEventType is not ParseEventType.DocumentEnd)
                    {
                        throw new InvalidDataException("要素のあとに余りがある");
                    }
                    if (!parser.Read())
                    {
                        break;
                    }
                }
                return node;
            }
        }
        throw new InvalidDataException("ドキュメントの本文が空");
    }

    private static YamlNode ReadNode(ref YamlParser parser)
    {
        switch (parser.CurrentEventType)
        {
            case ParseEventType.Scalar:
            {
                var isNull = parser.IsNullScalar();
                var text = (parser.TryGetScalarAsString(out var value) ? value : null) ?? string.Empty;
                parser.Read();
                return text.Length == 0 && isNull ? YamlNode.BareEmpty() : YamlNode.Scalar(text);
            }
            case ParseEventType.MappingStart:
            {
                parser.Read();
                var entries = new List<KeyValuePair<string, YamlNode>>();
                while (parser.CurrentEventType != ParseEventType.MappingEnd)
                {
                    var key = parser.GetScalarAsString() ?? string.Empty;
                    parser.Read();
                    entries.Add(new(key, ReadNode(ref parser)));
                }
                parser.Read();
                // 値がスカラーだけのマップは、Unity のベクトルや参照と同じく 1 行で書く。
                var map = YamlNode.Map(entries.Count > 0 && entries.All(entry => entry.Value.Kind == YamlNodeKind.Scalar));
                map.Entries.AddRange(entries);
                return map;
            }
            case ParseEventType.SequenceStart:
            {
                parser.Read();
                var items = new List<YamlNode>();
                while (parser.CurrentEventType != ParseEventType.SequenceEnd)
                {
                    items.Add(ReadNode(ref parser));
                }
                parser.Read();
                var seq = YamlNode.Seq(false);
                seq.Items.AddRange(items);
                return seq;
            }
            default:
                throw new InvalidDataException($"読めない YAML の要素: {parser.CurrentEventType}");
        }
    }
}
