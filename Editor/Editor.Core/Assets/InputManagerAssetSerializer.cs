using System.Globalization;
using System.Text;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>入力の設定のファイル（YAML）が読めない。</summary>
public sealed class InputManagerAssetException : Exception
{
    public InputManagerAssetException(string message, int line = 0)
        : base(line > 0 ? $"{line} 行目: {message}" : message)
    {
        Line = line;
    }

    /// <summary>1 始まり。ファイルの行に結び付かないときは 0。</summary>
    public int Line { get; }
}

/// <summary>
/// 入力の設定（<c>InputManager.asset</c>）の YAML の読み書き。Unity の ProjectSettings/InputManager.asset と同じ外枠で、
/// 1 ドキュメント（<c>--- !u!13 &amp;1</c>、<c>InputManager:</c>、軸の並び <c>m_Axes</c>）。bool は 0/1。
/// ランタイム側の LoadInputManager（Asset）が同じファイルを読む。読み書きの往復で、ファイルは同じ文字列に戻る。
/// </summary>
public static class InputManagerAssetSerializer
{
    public const string FileName = "InputManager.asset";

    public const string TopKey = "InputManager";

    private const string Header = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n";
    private const int ClassId = 13;
    private const long FileId = 1;

    private static readonly string[] KnownKeys = ["m_ObjectHideFlags", "serializedVersion", "m_Axes"];

    public static string Write(InputManagerAssetDocument document)
    {
        var axes = YamlNode.Seq(false);
        foreach (var axis in document.Axes)
        {
            axes.Items.Add(WriteAxis(axis));
        }
        var entries = new List<KeyValuePair<string, YamlNode>>
        {
            new("m_ObjectHideFlags", Scalar("0")),
            new("serializedVersion", Scalar("2")),
            new("m_Axes", axes),
        };
        entries.AddRange(document.Extras);
        if (document.KeyOrder.Count > 0)
        {
            // 読んだファイルの並びを保つ。並びに無い項目は、そのあとに足す。
            var rank = document.KeyOrder.Select((key, index) => (key, index)).ToDictionary(pair => pair.key, pair => pair.index);
            entries = entries
                .Select((entry, index) => (entry, index))
                .OrderBy(pair => rank.TryGetValue(pair.entry.Key, out var r) ? r : int.MaxValue)
                .ThenBy(pair => pair.index)
                .Select(pair => pair.entry)
                .ToList();
        }

        var builder = new StringBuilder(Header);
        builder.Append(CultureInfo.InvariantCulture, $"--- !u!{ClassId} &{FileId}\n");
        builder.Append(TopKey).Append(":\n");
        YamlTree.EmitEntries(builder, entries, 2);
        return builder.ToString();
    }

    /// <exception cref="InputManagerAssetException">ファイルの形が違う、値が読めないとき。</exception>
    public static InputManagerAssetDocument ReadFile(string path)
    {
        return Read(File.ReadAllText(path), path);
    }

    /// <exception cref="InputManagerAssetException">ファイルの形が違う、値が読めないとき。</exception>
    public static InputManagerAssetDocument Read(string yaml, string? path = null)
    {
        List<SceneYaml.Document> documents;
        try
        {
            documents = SceneYaml.SplitDocuments(yaml);
        }
        catch (SceneYamlException exception)
        {
            throw new InputManagerAssetException(exception.Message, exception.Line);
        }
        var matches = documents.Where(d => d.TopKey == TopKey).ToList();
        if (matches.Count != 1)
        {
            throw new InputManagerAssetException($"{TopKey} のドキュメントが 1 つでない（{matches.Count}）");
        }
        var body = matches[0].Body;
        var line = matches[0].Line;
        var axes = body.Get("m_Axes") is { } list ? list.Items.Select(item => ReadAxis(item, line)).ToList() : [];
        var document = new InputManagerAssetDocument(path, axes);
        foreach (var entry in body.Entries)
        {
            document.KeyOrder.Add(entry.Key);
            if (!KnownKeys.Contains(entry.Key))
            {
                document.Extras.Add(entry);
            }
        }
        return document;
    }

    /// <summary>入力の設定のファイルなら読む。別の種類の <c>.asset</c> なら null。</summary>
    /// <exception cref="InputManagerAssetException">入力の設定のファイルだが、値が読めないとき。</exception>
    public static InputManagerAssetDocument? TryReadFile(string path)
    {
        var yaml = File.ReadAllText(path);
        return yaml.Contains("\n" + TopKey + ":", StringComparison.Ordinal) ? Read(yaml, path) : null;
    }

    private static YamlNode WriteAxis(InputAxis axis)
    {
        var node = YamlNode.Map(false);
        node.Entries.Add(new("serializedVersion", Scalar("3")));
        node.Entries.Add(new("m_Name", Scalar(axis.Name)));
        node.Entries.Add(new("descriptiveName", Scalar(axis.DescriptiveName)));
        node.Entries.Add(new("descriptiveNegativeName", Scalar(axis.DescriptiveNegativeName)));
        node.Entries.Add(new("negativeButton", Scalar(axis.NegativeButton)));
        node.Entries.Add(new("positiveButton", Scalar(axis.PositiveButton)));
        node.Entries.Add(new("altNegativeButton", Scalar(axis.AltNegativeButton)));
        node.Entries.Add(new("altPositiveButton", Scalar(axis.AltPositiveButton)));
        node.Entries.Add(new("gravity", Scalar(Float(axis.Gravity))));
        node.Entries.Add(new("dead", Scalar(Float(axis.Dead))));
        node.Entries.Add(new("sensitivity", Scalar(Float(axis.Sensitivity))));
        node.Entries.Add(new("snap", Scalar(axis.Snap ? "1" : "0")));
        node.Entries.Add(new("invert", Scalar(axis.Invert ? "1" : "0")));
        node.Entries.Add(new("type", Scalar(Int(axis.Type))));
        node.Entries.Add(new("axis", Scalar(Int(axis.Axis))));
        node.Entries.Add(new("joyNum", Scalar(Int(axis.JoyNum))));
        return node;
    }

    private static InputAxis ReadAxis(YamlNode item, int line)
    {
        if (item.Kind != YamlNodeKind.Map)
        {
            throw new InputManagerAssetException("m_Axes の要素が辞書でない", line);
        }
        return new InputAxis
        {
            Name = item.GetText("m_Name") ?? string.Empty,
            DescriptiveName = item.GetText("descriptiveName") ?? string.Empty,
            DescriptiveNegativeName = item.GetText("descriptiveNegativeName") ?? string.Empty,
            NegativeButton = item.GetText("negativeButton") ?? string.Empty,
            PositiveButton = item.GetText("positiveButton") ?? string.Empty,
            AltNegativeButton = item.GetText("altNegativeButton") ?? string.Empty,
            AltPositiveButton = item.GetText("altPositiveButton") ?? string.Empty,
            Gravity = ReadFloat(item, "gravity", line),
            Dead = ReadFloat(item, "dead", line),
            Sensitivity = ReadFloat(item, "sensitivity", line),
            Snap = ReadInt(item, "snap", line) != 0,
            Invert = ReadInt(item, "invert", line) != 0,
            Type = ReadInt(item, "type", line),
            Axis = ReadInt(item, "axis", line),
            JoyNum = ReadInt(item, "joyNum", line),
        };
    }

    private static YamlNode Scalar(string text)
    {
        return YamlNode.Scalar(text);
    }

    private static string Int(int value)
    {
        return value.ToString(CultureInfo.InvariantCulture);
    }

    private static string Float(float value)
    {
        return value.ToString("R", CultureInfo.InvariantCulture);
    }

    private static int ReadInt(YamlNode item, string key, int line)
    {
        if (item.GetText(key) is not { Length: > 0 } text)
        {
            return 0;
        }
        return int.TryParse(text, NumberStyles.Integer, CultureInfo.InvariantCulture, out var value)
            ? value
            : throw new InputManagerAssetException($"{key} が整数でない: {text}", line);
    }

    private static float ReadFloat(YamlNode item, string key, int line)
    {
        if (item.GetText(key) is not { Length: > 0 } text)
        {
            return 0f;
        }
        return float.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out var value)
            ? value
            : throw new InputManagerAssetException($"{key} が数でない: {text}", line);
    }
}
