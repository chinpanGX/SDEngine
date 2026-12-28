using System.Globalization;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>書き出すシーンの一覧のファイル（YAML）が読めない。</summary>
public sealed class EditorBuildSettingsException : Exception
{
    public EditorBuildSettingsException(string message, int line = 0)
        : base(line > 0 ? $"{line} 行目: {message}" : message)
    {
        Line = line;
    }

    /// <summary>1 始まり。ファイルの行に結び付かないときは 0。</summary>
    public int Line { get; }
}

/// <summary>
/// 書き出すシーンの一覧（<c>EditorBuildSettings.asset</c>）の YAML の読み書き。Unity の ProjectSettings/EditorBuildSettings.asset と
/// 同じ形。ランタイム側の LoadBuildSceneList（Asset）が同じファイルを読む。値の読み方の決まりを変えるときは、番号がずれないように、両方を変える。
/// </summary>
public static class EditorBuildSettingsSerializer
{
    public const string FileName = "EditorBuildSettings.asset";

    public const string AssetPath = RenderPipelineAssetLocator.SettingsFolder + "/" + FileName;

    private const string TopKey = "EditorBuildSettings";

    private const int ClassId = 1045;

    private static readonly string[] KnownKeys = ["m_ObjectHideFlags", "serializedVersion", "m_Scenes"];

    public static string Write(EditorBuildSettingsDocument document)
    {
        var scenes = YamlNode.Seq(false);
        foreach (var scene in document.Scenes)
        {
            var node = YamlNode.Map(false);
            node.Entries.Add(new("enabled", YamlNode.Scalar(scene.Enabled ? "1" : "0")));
            node.Entries.Add(new("path", YamlNode.Scalar(scene.Path)));
            node.Entries.Add(new("guid", YamlNode.Scalar(scene.Guid.ToString())));
            scenes.Items.Add(node);
        }
        var entries = new List<KeyValuePair<string, YamlNode>>
        {
            new("m_ObjectHideFlags", YamlNode.Scalar("0")),
            new("serializedVersion", YamlNode.Scalar("2")),
            new("m_Scenes", scenes),
        };
        return SettingsAssetYaml.Write(ClassId, TopKey, entries, document.Extras, document.KeyOrder);
    }

    /// <exception cref="EditorBuildSettingsException">ファイルの形が違う、値が読めないとき。</exception>
    public static EditorBuildSettingsDocument ReadFile(string path, AssetDatabase? database = null)
    {
        return Read(File.ReadAllText(path), path, database);
    }

    /// <exception cref="EditorBuildSettingsException">ファイルの形が違う、値が読めないとき。</exception>
    public static EditorBuildSettingsDocument Read(string yaml, string? path = null, AssetDatabase? database = null)
    {
        var source = SettingsAssetYaml.Read(yaml, TopKey, Error);
        var document = new EditorBuildSettingsDocument(path, ReadScenes(source.Body.Get("m_Scenes"), source.Line), database);
        SettingsAssetYaml.KeepKeys(source.Body, KnownKeys, document.Extras, document.KeyOrder);
        return document;
    }

    /// <summary>書き出すシーンの一覧のファイルなら読む。別の種類の <c>.asset</c> なら null。</summary>
    /// <exception cref="EditorBuildSettingsException">書き出すシーンの一覧のファイルだが、値が読めないとき。</exception>
    public static EditorBuildSettingsDocument? TryReadFile(string path, AssetDatabase? database = null)
    {
        var yaml = File.ReadAllText(path);
        return SettingsAssetYaml.HasTopKey(yaml, TopKey) ? Read(yaml, path, database) : null;
    }

    private static List<EditorBuildSettingsScene> ReadScenes(YamlNode? list, int line)
    {
        return list switch
        {
            null or { Kind: YamlNodeKind.Scalar, Text.Length: 0 } => [],
            { Kind: YamlNodeKind.Seq } => [.. list.Items.Select(item => ReadScene(item, line))],
            _ => throw Error("m_Scenes が並びでない", line),
        };
    }

    private static EditorBuildSettingsScene ReadScene(YamlNode item, int line)
    {
        if (item.Kind != YamlNodeKind.Map)
        {
            throw Error("m_Scenes の要素が辞書でない", line);
        }
        var enabled = SettingsAssetYaml.ReadText(item, "enabled", line, Error) ?? "0";
        var path = SettingsAssetYaml.ReadText(item, "path", line, Error) ?? string.Empty;
        var guid = SettingsAssetYaml.ReadText(item, "guid", line, Error);
        // 先頭の + は、C++ の std::from_chars が受けないので、ここでも受けない。
        if (enabled.StartsWith('+') || !int.TryParse(enabled, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var number))
        {
            throw Error($"enabled が整数でない: {enabled}", line);
        }
        return AssetGuid.TryParse(guid, out var parsed)
            ? new EditorBuildSettingsScene(number != 0, path, parsed)
            : throw Error($"guid の形が違う: {guid}", line);
    }

    private static EditorBuildSettingsException Error(string message, int line) => new(message, line);
}
