using System.Buffers.Binary;
using System.Collections.Immutable;
using System.Globalization;
using System.Numerics;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>物理の設定のファイル（YAML）が読めない。</summary>
public sealed class PhysicsManagerAssetException : Exception
{
    public PhysicsManagerAssetException(string message, int line = 0)
        : base(line > 0 ? $"{line} 行目: {message}" : message)
    {
        Line = line;
    }

    /// <summary>1 始まり。ファイルの行に結び付かないときは 0。</summary>
    public int Line { get; }
}

/// <summary>
/// 物理の設定（<c>PhysicsManager.asset</c>）の YAML の読み書き。外枠は Unity の DynamicsManager.asset と同じ。
/// ランタイム側の LoadPhysicsManager（Asset）が同じファイルを読む。無い項目、範囲の外、読めない値の決まりは、C++ と同じにする
/// （違うと、エディタの表示と Runtime の動きが違うため）。
/// </summary>
public static class PhysicsManagerAssetSerializer
{
    public const string FileName = "PhysicsManager.asset";

    public const string TopKey = "PhysicsManager";

    private const int ClassId = 55;
    private const int HexDigitsPerLayer = 8;

    private static readonly string[] KnownKeys =
        ["m_ObjectHideFlags", "m_Gravity", "m_LayerCollisionMatrix", "m_FixedTimestep", "m_LayerNames"];

    public static string Write(PhysicsManagerAssetDocument document)
    {
        var settings = document.Settings;
        var gravity = YamlNode.Map(true);
        gravity.Entries.Add(new("x", Scalar(settings.Gravity.X)));
        gravity.Entries.Add(new("y", Scalar(settings.Gravity.Y)));
        gravity.Entries.Add(new("z", Scalar(settings.Gravity.Z)));
        var names = YamlNode.Seq(false);
        names.Items.AddRange(settings.LayerNames.Select(name => YamlNode.Scalar(name)));
        return SettingsAssetYaml.Write(ClassId, TopKey,
            [
                new("m_ObjectHideFlags", YamlNode.Scalar("0")),
                new("m_Gravity", gravity),
                new("m_LayerCollisionMatrix", YamlNode.Scalar(WriteMatrix(settings.LayerCollisionMatrix))),
                new("m_FixedTimestep", Scalar(settings.FixedTimestep)),
                new("m_LayerNames", names),
            ],
            document.Extras, document.KeyOrder);
    }

    /// <exception cref="PhysicsManagerAssetException">ファイルの形が違う、値が読めないとき。</exception>
    public static PhysicsManagerAssetDocument ReadFile(string path)
    {
        return Read(File.ReadAllText(path), path);
    }

    /// <exception cref="PhysicsManagerAssetException">ファイルの形が違う、値が読めないとき。</exception>
    public static PhysicsManagerAssetDocument Read(string yaml, string? path = null)
    {
        var source = SettingsAssetYaml.Read(yaml, TopKey, (message, line) => new PhysicsManagerAssetException(message, line));
        var body = source.Body;
        var defaults = PhysicsManagerSettings.Default;
        var document = new PhysicsManagerAssetDocument(path, new PhysicsManagerSettings
        {
            Gravity = ReadGravity(body, defaults.Gravity, source.Line),
            FixedTimestep = Math.Clamp(
                ReadFloat(body, "m_FixedTimestep", defaults.FixedTimestep, source.Line),
                PhysicsManagerSettings.MinFixedTimestep, PhysicsManagerSettings.MaxFixedTimestep),
            LayerCollisionMatrix = ReadMatrix(body, defaults.LayerCollisionMatrix, source.Line),
            LayerNames = ReadLayerNames(body, defaults.LayerNames, source.Line),
        });
        SettingsAssetYaml.KeepKeys(body, KnownKeys, document.Extras, document.KeyOrder);
        return document;
    }

    /// <summary>物理の設定のファイルなら読む。別の種類の <c>.asset</c> なら null。</summary>
    /// <exception cref="PhysicsManagerAssetException">物理の設定のファイルだが、値が読めないとき。</exception>
    public static PhysicsManagerAssetDocument? TryReadFile(string path)
    {
        var yaml = File.ReadAllText(path);
        return SettingsAssetYaml.HasTopKey(yaml, TopKey) ? Read(yaml, path) : null;
    }

    private static YamlNode Scalar(float value)
    {
        return YamlNode.Scalar(value.ToString("R", CultureInfo.InvariantCulture));
    }

    // Unity と同じく、レイヤーごとに小さい桁のバイトから書き、末尾に u を付ける。
    private static string WriteMatrix(ImmutableArray<uint> matrix)
    {
        return string.Concat(matrix.Select(mask =>
            BinaryPrimitives.ReverseEndianness(mask).ToString("x8", CultureInfo.InvariantCulture))) + "u";
    }

    private static ImmutableArray<uint> ReadMatrix(YamlNode body, ImmutableArray<uint> fallback, int line)
    {
        const string Key = "m_LayerCollisionMatrix";
        if (ReadText(body, Key, line) is not { } text)
        {
            return fallback;
        }
        // 古い Unity が書いたファイルには、末尾の u が無い。
        var digits = text.EndsWith('u') ? text[..^1] : text;
        if (digits.Length != PhysicsManagerSettings.LayerCount * HexDigitsPerLayer)
        {
            throw new PhysicsManagerAssetException($"{Key} の長さが違う: {digits.Length} 文字", line);
        }
        return
        [
            .. digits.Chunk(HexDigitsPerLayer).Select(chunk =>
                uint.TryParse(chunk, NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out var mask)
                    ? BinaryPrimitives.ReverseEndianness(mask)
                    : throw new PhysicsManagerAssetException($"{Key} が 16 進でない: {new string(chunk)}", line)),
        ];
    }

    private static ImmutableArray<string> ReadLayerNames(YamlNode body, ImmutableArray<string> fallback, int line)
    {
        const string Key = "m_LayerNames";
        if (IsMissing(body.Get(Key)))
        {
            return fallback;
        }
        var list = body.Get(Key)!;
        if (list.Kind != YamlNodeKind.Seq || list.Items.Any(item => item.Kind != YamlNodeKind.Scalar))
        {
            throw new PhysicsManagerAssetException($"{Key} が名前の並びでない", line);
        }
        return
        [
            .. list.Items.Select(item => item.Text)
                .Concat(Enumerable.Repeat(string.Empty, PhysicsManagerSettings.LayerCount))
                .Take(PhysicsManagerSettings.LayerCount),
        ];
    }

    private static Vector3 ReadGravity(YamlNode body, Vector3 fallback, int line)
    {
        const string Key = "m_Gravity";
        var node = body.Get(Key);
        if (IsMissing(node))
        {
            return fallback;
        }
        if (node!.Kind != YamlNodeKind.Map)
        {
            throw new PhysicsManagerAssetException($"{Key} が辞書でない", line);
        }
        return new Vector3(
            ReadFloat(node, "x", fallback.X, line), ReadFloat(node, "y", fallback.Y, line), ReadFloat(node, "z", fallback.Z, line));
    }

    // 空白と先頭の + は、C++ の std::from_chars が受けないので、ここでも受けない。
    private static float ReadFloat(YamlNode map, string key, float fallback, int line)
    {
        if (ReadText(map, key, line) is not { } text)
        {
            return fallback;
        }
        const NumberStyles Style = NumberStyles.AllowLeadingSign | NumberStyles.AllowDecimalPoint | NumberStyles.AllowExponent;
        return !text.StartsWith('+') && float.TryParse(text, Style, CultureInfo.InvariantCulture, out var value) && float.IsFinite(value)
            ? value
            : throw new PhysicsManagerAssetException($"{key} が有限の数でない: {text}", line);
    }

    // 項目が無いときと、値が空のときは null。
    private static string? ReadText(YamlNode map, string key, int line)
    {
        var node = map.Get(key);
        if (IsMissing(node))
        {
            return null;
        }
        return node!.Kind == YamlNodeKind.Scalar
            ? node.Text
            : throw new PhysicsManagerAssetException($"{key} が 1 つの値でない", line);
    }

    private static bool IsMissing(YamlNode? node)
    {
        return node is null or { Kind: YamlNodeKind.Scalar, Text.Length: 0 };
    }
}
