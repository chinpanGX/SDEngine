using System.Text;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>Avatar Mask のファイル（YAML）が読めない。</summary>
public sealed class AvatarMaskException : Exception
{
    public AvatarMaskException(string message, int line = 0)
        : base(line > 0 ? $"{line} 行目: {message}" : message)
    {
        Line = line;
    }

    /// <summary>1 始まり。ファイルの行に結び付かないときは 0。</summary>
    public int Line { get; }
}

/// <summary>
/// Avatar Mask（<c>.mask</c>）の YAML の読み書き。形は Unity が書くものと同じ。
/// ランタイム側の LoadAvatarMask（Asset）が同じファイルを読む。足りない桁と、読めない値の決まりは、C++ と同じにする
/// （違うと、エディタの表示と Runtime の動きが違うため）。
/// </summary>
public static class AvatarMaskSerializer
{
    public const string TopKey = "AvatarMask";

    public const int ClassId = 319;

    /// <summary>Animator Controller からの参照と <c>.meta</c> が指す、ファイルの中の番号。</summary>
    public const long MainFileId = 31900000;

    private const string NameKey = "m_Name";
    private const string MaskKey = "m_Mask";
    private const string ElementsKey = "m_Elements";

    // 部位 1 つの桁の数。下の桁のバイトから並ぶ 32 ビットの数。
    private const int PartDigits = 8;
    private const string PartOn = "01000000";
    private const string PartOff = "00000000";
    private const char MaskEnd = 'u';

    private static readonly string[] KnownKeys = [NameKey, MaskKey];

    public static string Write(AvatarMaskDocument document)
    {
        // 値を持たない外枠の項目。読んだファイルにあれば、その値（Extras）を書き戻す。
        KeyValuePair<string, YamlNode>[] body =
        [
            new("m_ObjectHideFlags", YamlNode.Scalar("0")),
            new("m_CorrespondingSourceObject", NoObject()),
            new("m_PrefabInstance", NoObject()),
            new("m_PrefabAsset", NoObject()),
            // 名前の編集はファイルを動かすだけなので、書くたびにファイル名に合わせる。
            new(NameKey, YamlNode.Scalar(document.Name)),
            new(MaskKey, YamlNode.Scalar(WriteMask(document.Data.Parts, document.SourceMask))),
            new(ElementsKey, YamlNode.Seq(true)),
        ];
        var kept = document.Extras.Select(entry => entry.Key).ToHashSet();
        return SettingsAssetYaml.Write(ClassId, TopKey, [.. body.Where(entry => !kept.Contains(entry.Key))],
            [.. document.Extras.Select(KeepElementLines)], document.KeyOrder, MainFileId);
    }

    /// <exception cref="AvatarMaskException">ファイルの形が違う、値が読めないとき。</exception>
    public static AvatarMaskDocument ReadFile(string path)
    {
        return Read(File.ReadAllText(path), path);
    }

    /// <exception cref="AvatarMaskException">ファイルの形が違う、値が読めないとき。</exception>
    public static AvatarMaskDocument Read(string yaml, string? path = null)
    {
        var source = SettingsAssetYaml.Read(yaml, TopKey, Error);
        var mask = SettingsAssetYaml.ReadText(source.Body, MaskKey, source.Line, Error);
        var document = new AvatarMaskDocument(path, new AvatarMaskData { Parts = ReadMask(mask, source.Line) })
        {
            SourceMask = mask,
        };
        SettingsAssetYaml.KeepKeys(source.Body, KnownKeys, document.Extras, document.KeyOrder);
        return document;
    }

    // 値が 1 つずつの辞書は、そのままだと 1 行で書かれる。Unity は骨の一覧を、項目ごとの行で書く。
    private static KeyValuePair<string, YamlNode> KeepElementLines(KeyValuePair<string, YamlNode> entry)
    {
        if (entry.Key != ElementsKey || entry.Value.Kind != YamlNodeKind.Seq)
        {
            return entry;
        }
        var elements = YamlNode.Seq(false);
        foreach (var item in entry.Value.Items)
        {
            var element = item;
            if (item.Kind == YamlNodeKind.Map)
            {
                element = YamlNode.Map(false);
                element.Entries.AddRange(item.Entries);
            }
            elements.Items.Add(element);
        }
        return new(entry.Key, elements);
    }

    private static List<bool> ReadMask(string? mask, int line)
    {
        var digits = DigitsOf(mask);
        if (digits.Length % PartDigits != 0 || !digits.All(char.IsAsciiHexDigit))
        {
            throw new AvatarMaskException($"{MaskKey} が {PartDigits} 桁ごとの 16 進でない: {mask}", line);
        }
        // 足りない部位は動かす。
        return [.. Enumerable.Range(0, AvatarMaskData.PartCount)
            .Select(part => (part + 1) * PartDigits > digits.Length || IsOn(digits, part))];
    }

    // 変わっていない部位は、読んだ桁のまま書く（0 と 1 以外の数を、1 に変えないため）。
    private static string WriteMask(IReadOnlyList<bool> parts, string? source)
    {
        var digits = DigitsOf(source);
        var text = new StringBuilder();
        for (var part = 0; part < AvatarMaskData.PartCount; part++)
        {
            var isKept = (part + 1) * PartDigits <= digits.Length && IsOn(digits, part) == parts[part];
            text.Append(isKept ? digits.AsSpan(part * PartDigits, PartDigits) : parts[part] ? PartOn : PartOff);
        }
        const int known = AvatarMaskData.PartCount * PartDigits;
        if (digits.Length > known)
        {
            text.Append(digits.AsSpan(known));
        }
        if (source is null || source.EndsWith(MaskEnd))
        {
            text.Append(MaskEnd);
        }
        return text.ToString();
    }

    private static string DigitsOf(string? mask)
    {
        return mask is null ? string.Empty : mask.EndsWith(MaskEnd) ? mask[..^1] : mask;
    }

    private static bool IsOn(string digits, int part)
    {
        return digits.AsSpan(part * PartDigits, PartDigits).ContainsAnyExcept('0');
    }

    private static Exception Error(string message, int line)
    {
        return new AvatarMaskException(message, line);
    }

    private static YamlNode NoObject()
    {
        var node = YamlNode.Map(true);
        node.Entries.Add(new("fileID", YamlNode.Scalar("0")));
        return node;
    }
}
