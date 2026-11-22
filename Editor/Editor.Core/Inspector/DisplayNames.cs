using System.Text;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// コンポーネントの型名とフィールド名から表示名を作る（D-EDT-17 の (5)、D-CNV-06）。
/// 規則は Unity の ObjectNames.NicifyVariableName と同じ: 先頭の <c>m_</c>、<c>_</c>、大文字の前の <c>k</c> を取り、
/// 大文字の前に空白を入れ（略語の続きは 1 語にする。HDRColor は「HDR Color」）、先頭を大文字にする。
/// 名前の途中の <c>_</c> は空白にする。型情報には表示名を足さない。
/// </summary>
public static class DisplayNames
{
    public static string Nicify(string name)
    {
        var text = StripPrefix(name);
        if (text.Length == 0)
        {
            return text;
        }

        var builder = new StringBuilder(text.Length + 4);
        for (var index = 0; index < text.Length; index++)
        {
            var current = text[index];
            if (current == '_')
            {
                AppendSpace(builder);
                continue;
            }
            if (char.IsUpper(current) && index > 0 && NeedsSpaceBefore(text, index))
            {
                AppendSpace(builder);
            }
            builder.Append(builder.Length == 0 ? char.ToUpperInvariant(current) : current);
        }
        return builder.ToString();
    }

    private static string StripPrefix(string name)
    {
        if (name.StartsWith("m_", StringComparison.Ordinal))
        {
            return name[2..];
        }
        if (name.StartsWith('_'))
        {
            return name[1..];
        }
        // 大文字の前の k（定数の接頭辞）。"keyword" のように、次が大文字でなければ取らない。
        if (name.Length > 1 && name[0] == 'k' && char.IsUpper(name[1]))
        {
            return name[1..];
        }
        return name;
    }

    // 小文字や数字のあとの大文字、または、大文字の並びの最後の大文字で次が小文字（HDRColor の C）の前に空白を入れる。
    private static bool NeedsSpaceBefore(string text, int index)
    {
        var previous = text[index - 1];
        if (previous == '_')
        {
            return false;
        }
        if (!char.IsUpper(previous))
        {
            return true;
        }
        return index + 1 < text.Length && char.IsLower(text[index + 1]);
    }

    private static void AppendSpace(StringBuilder builder)
    {
        if (builder.Length > 0 && builder[^1] != ' ')
        {
            builder.Append(' ');
        }
    }
}
