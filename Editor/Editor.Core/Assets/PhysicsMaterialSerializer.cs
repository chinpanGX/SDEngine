using System.Globalization;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>Physics Material のファイル（YAML）が読めない。</summary>
public sealed class PhysicsMaterialException : Exception
{
    public PhysicsMaterialException(string message, int line = 0)
        : base(line > 0 ? $"{line} 行目: {message}" : message)
    {
        Line = line;
    }

    /// <summary>1 始まり。ファイルの行に結び付かないときは 0。</summary>
    public int Line { get; }
}

/// <summary>
/// Physics Material（<c>.physicMaterial</c>）の YAML の読み書き。形は Unity が書くものと同じ。
/// ランタイム側の LoadPhysicsMaterial（Asset）が同じファイルを読む。無い項目、範囲の外、読めない値の決まりは、C++ と同じにする
/// （違うと、エディタの表示と Runtime の動きが違うため）。
/// </summary>
public static class PhysicsMaterialSerializer
{
    public const string TopKey = "PhysicsMaterial";

    public const int ClassId = 134;

    /// <summary>Collider からの参照と <c>.meta</c> が指す、ファイルの中の番号。</summary>
    public const long MainFileId = 13400000;

    private const string NameKey = "m_Name";
    private const int MaxCombine = 3;

    private static readonly string[] KnownKeys =
        [NameKey, "m_DynamicFriction", "m_StaticFriction", "m_Bounciness", "m_FrictionCombine", "m_BounceCombine"];

    public static string Write(PhysicsMaterialDocument document)
    {
        var data = document.Data;
        // 値を持たない外枠の項目。読んだファイルにあれば、その値（Extras）を書き戻す。
        KeyValuePair<string, YamlNode>[] frame =
        [
            new("m_ObjectHideFlags", YamlNode.Scalar("0")),
            new("m_CorrespondingSourceObject", NoObject()),
            new("m_PrefabInstance", NoObject()),
            new("m_PrefabAsset", NoObject()),
            // 名前の編集はファイルを動かすだけなので、書くたびにファイル名に合わせる。
            new(NameKey, YamlNode.Scalar(document.Name)),
            new("serializedVersion", YamlNode.Scalar("2")),
        ];
        var kept = document.Extras.Select(entry => entry.Key).ToHashSet();
        return SettingsAssetYaml.Write(ClassId, TopKey,
            [
                .. frame.Where(entry => !kept.Contains(entry.Key)),
                new("m_DynamicFriction", Scalar(data.DynamicFriction)),
                new("m_StaticFriction", Scalar(data.StaticFriction)),
                new("m_Bounciness", Scalar(data.Bounciness)),
                new("m_FrictionCombine", Scalar(data.FrictionCombine)),
                new("m_BounceCombine", Scalar(data.BounceCombine)),
            ],
            document.Extras, document.KeyOrder, MainFileId);
    }

    /// <exception cref="PhysicsMaterialException">ファイルの形が違う、値が読めないとき。</exception>
    public static PhysicsMaterialDocument ReadFile(string path)
    {
        return Read(File.ReadAllText(path), path);
    }

    /// <summary>範囲の外の値は収める。収めても、未保存の印は付けない（次の保存で、収めた値を書く）。</summary>
    /// <exception cref="PhysicsMaterialException">ファイルの形が違う、値が読めないとき。</exception>
    public static PhysicsMaterialDocument Read(string yaml, string? path = null)
    {
        // 古い Unity の PhysicMaterial は、ここで断る。混ぜ方の番号の意味が違う見込みのため。
        var source = SettingsAssetYaml.Read(yaml, TopKey, Error);
        var body = source.Body;
        var defaults = PhysicsMaterialData.Default;
        var document = new PhysicsMaterialDocument(path, new PhysicsMaterialData
        {
            DynamicFriction = SettingsAssetYaml.ReadFloat(body, "m_DynamicFriction", defaults.DynamicFriction, source.Line, Error),
            StaticFriction = SettingsAssetYaml.ReadFloat(body, "m_StaticFriction", defaults.StaticFriction, source.Line, Error),
            Bounciness = SettingsAssetYaml.ReadFloat(body, "m_Bounciness", defaults.Bounciness, source.Line, Error),
            FrictionCombine = ReadCombine(body, "m_FrictionCombine", defaults.FrictionCombine, source.Line),
            BounceCombine = ReadCombine(body, "m_BounceCombine", defaults.BounceCombine, source.Line),
        }.Clamp());
        SettingsAssetYaml.KeepKeys(body, KnownKeys, document.Extras, document.KeyOrder);
        return document;
    }

    private static Exception Error(string message, int line)
    {
        return new PhysicsMaterialException(message, line);
    }

    private static int ReadCombine(YamlNode map, string key, int fallback, int line)
    {
        if (SettingsAssetYaml.ReadText(map, key, line, Error) is not { } text)
        {
            return fallback;
        }
        return !text.StartsWith('+') && int.TryParse(text, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var value)
            && value is >= 0 and <= MaxCombine
            ? value
            : throw new PhysicsMaterialException($"{key} が 0〜{MaxCombine} の整数でない: {text}", line);
    }

    private static YamlNode NoObject()
    {
        var node = YamlNode.Map(true);
        node.Entries.Add(new("fileID", YamlNode.Scalar("0")));
        return node;
    }

    private static YamlNode Scalar(float value)
    {
        return YamlNode.Scalar(value.ToString("R", CultureInfo.InvariantCulture));
    }

    private static YamlNode Scalar(int value)
    {
        return YamlNode.Scalar(value.ToString(CultureInfo.InvariantCulture));
    }
}
