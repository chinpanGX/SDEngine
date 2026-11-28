using System.Globalization;
using System.Text;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Assets;

/// <summary>Volume Profile のファイル（YAML）が読めない、または書けない。</summary>
public sealed class VolumeProfileException : Exception
{
    public VolumeProfileException(string message, int line = 0)
        : base(line > 0 ? $"{line} 行目: {message}" : message)
    {
        Line = line;
    }

    // 行の番号がすでに付いたメッセージ（YAML の分割が出した例外）を、そのまま包む。
    private VolumeProfileException(SceneYamlException inner)
        : base(inner.Message, inner)
    {
        Line = inner.Line;
    }

    /// <summary>1 始まり。ファイルの行に結び付かないときは 0。</summary>
    public int Line { get; }

    internal static VolumeProfileException From(SceneYamlException inner)
    {
        return new VolumeProfileException(inner);
    }
}

/// <summary>
/// `.volumeprofile` の YAML の読み書き（D-ENG-15、D-ENG-59、D-ENG-61、D-ENG-62）。形は 13_Volume §3.1、02_規約 §3.4、実装計画 FR-VOL-02。
/// Unity と同じ外枠（<c>%YAML 1.1</c>、<c>%TAG !u! tag:unity3d.com,2011:</c>、1 オブジェクト 1 ドキュメントの <c>--- !u!クラス ID &amp;fileID</c>）で、
/// Profile のドキュメント（114、<c>&amp;11400000</c>、<c>components</c> にオーバーライドの <c>{fileID}</c> の並び）と、
/// オーバーライド 1 つにつき 1 ドキュメント（fileID は型名の UTF-8 の hash64）。
/// ランタイム側の LoadVolumeProfile（RenderPipeline）が同じファイルを読む。
/// </summary>
public static class VolumeProfileSerializer
{
    private const string Header = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n";
    private const string ProfileTypeName = "VolumeProfile";
    private const long ProfileFileId = 11400000;
    private const int ProfileSerializedVersion = 1;
    private const int ScriptClassId = 114;
    private const string OverrideStateKey = "m_OverrideState";
    private const string ValueKey = "m_Value";
    private const string ActiveKey = "m_Active";

    // ---- 書く ----

    /// <exception cref="VolumeProfileException">型情報と合わない値、書けない値があるとき。</exception>
    public static string Write(VolumeProfileDocument document)
    {
        var builder = new StringBuilder(Header);

        var profile = new List<KeyValuePair<string, YamlNode>>
        {
            new("serializedVersion", YamlNode.Scalar(Number(ProfileSerializedVersion))),
            new("m_TypeName", YamlNode.Scalar(ProfileTypeName, quoted: true)),
        };
        profile.AddRange(document.Extras);
        var components = YamlNode.Seq(false);
        foreach (var component in document.Components)
        {
            components.Items.Add(FileIdNode(FileIdOf(component)));
        }
        profile.Add(new("components", components));
        AppendDocument(builder, ScriptClassId, ProfileFileId, "MonoBehaviour", profile);

        foreach (var component in document.Components)
        {
            if (component.Opaque is { } opaque)
            {
                AppendDocument(builder, opaque.ClassId, opaque.FileId, opaque.TopKey, OpaqueEntries(component, opaque));
            }
            else
            {
                var schema = document.Schema.FindVolumeOverride(component.TypeName)
                    ?? throw new VolumeProfileException($"型情報に無いオーバーライド: {component.TypeName}");
                var topKey = schema.ClassId == ScriptClassId ? "MonoBehaviour" : component.TypeName;
                AppendDocument(builder, schema.ClassId, FileIdOf(component), topKey, KnownEntries(document.Schema, schema, component));
            }
        }
        return builder.ToString();
    }

    /// <summary>オーバーライドの fileID。型名の UTF-8 の hash64 を、符号付きの 64 bit 整数にしたもの（D-ENG-59、D-ENG-61 (5)）。</summary>
    public static long FileIdOf(string typeName)
    {
        return unchecked((long)Hash64.Compute(typeName));
    }

    private static long FileIdOf(VolumeComponentData component)
    {
        return component.Opaque?.FileId ?? FileIdOf(component.TypeName);
    }

    private static void AppendDocument(
        StringBuilder builder, int classId, long fileId, string topKey, IEnumerable<KeyValuePair<string, YamlNode>> entries)
    {
        builder.Append(CultureInfo.InvariantCulture, $"--- !u!{classId} &{fileId}\n");
        builder.Append(topKey).Append(":\n");
        YamlTree.EmitEntries(builder, entries, 2);
    }

    private static List<KeyValuePair<string, YamlNode>> OpaqueEntries(VolumeComponentData component, OpaqueBody opaque)
    {
        var entries = new List<KeyValuePair<string, YamlNode>> { new("serializedVersion", YamlNode.Scalar(Number(opaque.SerializedVersion))) };
        if (opaque.ClassId == ScriptClassId)
        {
            entries.Add(new("m_TypeName", YamlNode.Scalar(component.TypeName, quoted: true)));
        }
        entries.AddRange(opaque.Entries);
        return entries;
    }

    private static List<KeyValuePair<string, YamlNode>> KnownEntries(
        SchemaDocument document, ComponentSchema schema, VolumeComponentData component)
    {
        var entries = new List<KeyValuePair<string, YamlNode>>
        {
            new("serializedVersion", YamlNode.Scalar(Number(schema.SerializedVersion))),
            new("m_TypeName", YamlNode.Scalar(component.TypeName, quoted: true)),
            new(ActiveKey, YamlNode.Scalar(component.Active ? "1" : "0")),
        };
        foreach (var field in schema.Fields)
        {
            var parameter = component.Parameters.TryGetValue(field.Name, out var current)
                ? current
                : VolumeProfileDocument.DefaultParameter(document, field);
            JsonNode? value;
            try
            {
                value = VolumeParameterValues.Normalize(document, field, parameter.Value);
            }
            catch (ArgumentException exception)
            {
                throw new VolumeProfileException($"{component.TypeName}.{exception.Message}");
            }
            var node = YamlNode.Map(false);
            node.Entries.Add(new(OverrideStateKey, YamlNode.Scalar(parameter.OverrideState ? "1" : "0")));
            node.Entries.Add(new(ValueKey, FormatValue(document, field, value)));
            entries.Add(new(SceneYaml.YamlName(field.Name), node));
        }
        entries.AddRange(component.Extras);
        return entries;
    }

    private static string Number(long value)
    {
        return value.ToString(CultureInfo.InvariantCulture);
    }

    private static YamlNode FileIdNode(long fileId)
    {
        var node = YamlNode.Map(true);
        node.Entries.Add(new("fileID", YamlNode.Scalar(Number(fileId))));
        return node;
    }

    private static YamlNode Floats(JsonNode? value, string[] keys)
    {
        var node = YamlNode.Map(true);
        var array = (JsonArray)value!;
        for (var index = 0; index < keys.Length; index++)
        {
            node.Entries.Add(new(keys[index], FloatScalar(array[index])));
        }
        return node;
    }

    private static YamlNode FloatScalar(JsonNode? value)
    {
        _ = SchemaValueCheck.TryGetNumber(value, out var number);
        return YamlNode.Scalar(FloatText.Shortest((float)number));
    }

    // value は Normalize が検証した正規の形。
    private static YamlNode FormatValue(SchemaDocument schema, FieldSchema field, JsonNode? value)
    {
        switch (field.FieldType)
        {
            case "float":
                return FloatScalar(value);
            case "bool":
                return YamlNode.Scalar(value!.GetValue<bool>() ? "1" : "0");
            case "vec2":
                return Floats(value, ["x", "y"]);
            case "vec4":
                return Floats(value, ["x", "y", "z", "w"]);
            case "color":
                return Floats(value, ["r", "g", "b", "a"]);
            case "enum":
                // enum は整数（宣言の順に 0 から振った値）で書く（D-ENG-61 (1)、D-ENG-62 (1)）。
                var name = value!.GetValue<string>();
                return YamlNode.Scalar(Number(schema.FindEnum(field.EnumName!)!.Values.First(entry => entry.Name == name).Value));
            case "ref":
                return FormatReference(field, value);
            case "curve":
                return FormatCurve(value!.AsObject());
            default:
                throw new VolumeProfileException($"{field.Name}: 書けないフィールドの型: {field.FieldType}");
        }
    }

    // GUID の参照は Unity と同じ {fileID, guid, type}（今の形。D-VOL-11）。パスの文字列は前の形で、読み込みのとき GUID に直す（PathReferenceMigration）が、直せなかったものはそのまま書く。
    private static YamlNode FormatReference(FieldSchema field, JsonNode? value)
    {
        if (value is JsonValue text && text.TryGetValue<string>(out var path))
        {
            return YamlNode.Scalar(path);
        }
        var node = YamlNode.Map(true);
        if (value is JsonObject reference)
        {
            var type = SceneYaml.YamlAssetTypes.Contains(field.Reference?.AssetType) ? 2 : 3;
            node.Entries.Add(new("fileID", YamlNode.Scalar(Number(reference["fileID"]!.GetValue<long>()))));
            node.Entries.Add(new("guid", YamlNode.Scalar(reference["guid"]!.GetValue<string>())));
            node.Entries.Add(new("type", YamlNode.Scalar(Number(type))));
        }
        else
        {
            node.Entries.Add(new("fileID", YamlNode.Scalar("0")));
        }
        return node;
    }

    // Unity の AnimationCurve の形（D-ENG-62 (8)）。weighted は持たない。
    private static YamlNode FormatCurve(JsonObject curve)
    {
        var keys = YamlNode.Seq(false);
        foreach (var key in curve["keys"]!.AsArray())
        {
            var item = YamlNode.Map(false);
            foreach (var name in CurveKeyFields)
            {
                item.Entries.Add(new(name, FloatScalar(key![name])));
            }
            keys.Items.Add(item);
        }
        var node = YamlNode.Map(false);
        node.Entries.Add(new("m_Curve", keys));
        node.Entries.Add(new("m_PreInfinity", YamlNode.Scalar(Number(curve["preInfinity"]!.GetValue<long>()))));
        node.Entries.Add(new("m_PostInfinity", YamlNode.Scalar(Number(curve["postInfinity"]!.GetValue<long>()))));
        return node;
    }

    private static readonly string[] CurveKeyFields = ["time", "value", "inSlope", "outSlope"];

    // ---- 読む ----

    /// <summary>ファイルを読む。パスは <see cref="VolumeProfileDocument.Path"/> に入る。</summary>
    /// <exception cref="FileNotFoundException">ファイルが無い。</exception>
    /// <exception cref="VolumeProfileException">ファイルの形が違う、型情報と合わない。</exception>
    public static VolumeProfileDocument Load(string path, SchemaDocument schema)
    {
        return Read(File.ReadAllText(path), schema, path);
    }

    /// <summary>
    /// YAML の文字列から、メモリ上の Profile を作る（未保存の印は付けない）。components の並びの順にコンポーネントを持つ。
    /// 型情報に無い型と、知らない項目は、そのまま持つ。
    /// </summary>
    /// <exception cref="VolumeProfileException">ファイルの形が違う、型情報の現行の版と serializedVersion が違うとき。</exception>
    public static VolumeProfileDocument Read(string yaml, SchemaDocument schema, string? path = null)
    {
        List<SceneYaml.Document> documents;
        try
        {
            documents = SceneYaml.SplitDocuments(yaml);
        }
        catch (SceneYamlException exception)
        {
            throw VolumeProfileException.From(exception);
        }

        var byFileId = new Dictionary<long, SceneYaml.Document>();
        foreach (var document in documents)
        {
            if (!byFileId.TryAdd(document.FileId, document))
            {
                throw new VolumeProfileException($"fileID が重なっている: {document.FileId}", document.Line);
            }
        }

        var profiles = documents.Where(IsProfile).ToList();
        if (profiles.Count != 1)
        {
            throw new VolumeProfileException($"{ProfileTypeName} のドキュメント（m_TypeName が {ProfileTypeName} の 114）が 1 つでない（{profiles.Count}）");
        }
        var profile = profiles[0];
        _ = ReadVersion(profile, ProfileSerializedVersion);

        var result = new VolumeProfileDocument(schema, path);
        foreach (var entry in profile.Body.Entries)
        {
            if (entry.Key is not ("serializedVersion" or "m_TypeName" or "components"))
            {
                result.Extras.Add(entry);
            }
        }

        foreach (var fileId in ReadComponentIds(profile))
        {
            if (!byFileId.TryGetValue(fileId, out var document))
            {
                throw new VolumeProfileException($"components が指す fileID のドキュメントが無い: {fileId}", profile.Line);
            }
            var component = ReadComponent(document, schema);
            if (result.Find(component.TypeName) is not null)
            {
                throw new VolumeProfileException($"同じ型のオーバーライドが 2 つある: {component.TypeName}", document.Line);
            }
            result.AddLoaded(component);
        }
        return result;
    }

    private static bool IsProfile(SceneYaml.Document document)
    {
        return document.ClassId == ScriptClassId && document.Body.GetText("m_TypeName") == ProfileTypeName;
    }

    private static List<long> ReadComponentIds(SceneYaml.Document profile)
    {
        var ids = new List<long>();
        if (profile.Body.Get("components") is not { } node)
        {
            return ids;
        }
        if (node.Kind != YamlNodeKind.Seq)
        {
            throw new VolumeProfileException("components が並びでない", profile.Line);
        }
        foreach (var item in node.Items)
        {
            if (!SceneYaml.TryFileId(item, out var id))
            {
                throw new VolumeProfileException("components の要素が {fileID: ...} の形でない", profile.Line);
            }
            ids.Add(id);
        }
        return ids;
    }

    private static int ReadVersion(SceneYaml.Document document, int? expected)
    {
        if (document.Body.GetText("serializedVersion") is not { } text
            || !int.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out var version))
        {
            throw new VolumeProfileException("serializedVersion が無い", document.Line);
        }
        if (expected is { } current && version != current)
        {
            throw new VolumeProfileException(
                $"serializedVersion が現行の版（{current}）と違う（{version}）。移行はまだ作っていない", document.Line);
        }
        return version;
    }

    private static VolumeComponentData ReadComponent(SceneYaml.Document document, SchemaDocument schema)
    {
        string typeName;
        if (document.ClassId == ScriptClassId)
        {
            typeName = document.Body.GetText("m_TypeName")
                ?? throw new VolumeProfileException("MonoBehaviour の m_TypeName が無い", document.Line);
        }
        else
        {
            typeName = document.TopKey;
        }
        var known = document.ClassId == ScriptClassId ? schema.FindVolumeOverride(typeName) : null;
        if (known is null || known.ClassId != document.ClassId)
        {
            return ReadOpaque(document, typeName);
        }

        _ = ReadVersion(document, known.SerializedVersion);
        var component = new VolumeComponentData(typeName, known: true);
        foreach (var field in known.Fields)
        {
            component.SetParameter(field.Name, VolumeProfileDocument.DefaultParameter(schema, field));
        }
        foreach (var entry in document.Body.Entries)
        {
            switch (entry.Key)
            {
                case "serializedVersion" or "m_TypeName":
                    break;
                case ActiveKey:
                    component.Active = ReadFlag(entry.Value, typeName, ActiveKey, document.Line);
                    break;
                default:
                    var field = known.Fields.FirstOrDefault(candidate => SceneYaml.YamlName(candidate.Name) == entry.Key);
                    if (field is null)
                    {
                        // 型情報から無くなった項目は、捨てずに持って書き戻す（21_通信と同期 3.4 節）。
                        component.Extras.Add(entry);
                    }
                    else
                    {
                        component.SetParameter(field.Name, ReadParameter(schema, field, entry.Value, typeName, entry.Key, document.Line));
                    }
                    break;
            }
        }
        return component;
    }

    private static VolumeComponentData ReadOpaque(SceneYaml.Document document, string typeName)
    {
        var version = ReadVersion(document, null);
        var entries = document.Body.Entries.Where(entry => entry.Key is not ("serializedVersion" or "m_TypeName")).ToList();
        return new VolumeComponentData(typeName, known: false)
        {
            Opaque = new OpaqueBody(document.ClassId, document.TopKey, version, document.FileId, entries),
        };
    }

    private static bool ReadFlag(YamlNode node, string typeName, string key, int line)
    {
        return node is { Kind: YamlNodeKind.Scalar, Text: "0" or "1" }
            ? node.Text == "1"
            : throw new VolumeProfileException($"{typeName}.{key}: 0 か 1 でない", line);
    }

    private static VolumeParameterData ReadParameter(
        SchemaDocument schema, FieldSchema field, YamlNode node, string typeName, string key, int line)
    {
        try
        {
            if (node is not { Kind: YamlNodeKind.Map, Entries.Count: 2 } || node.Get(OverrideStateKey) is not { } state || node.Get(ValueKey) is not { } value)
            {
                throw new InvalidDataException($"{{{OverrideStateKey}, {ValueKey}}} の辞書でない");
            }
            if (state is not { Kind: YamlNodeKind.Scalar, Text: "0" or "1" })
            {
                throw new FormatException($"{OverrideStateKey} は 0 か 1");
            }
            return new VolumeParameterData(state.Text == "1", ParseValue(schema, field, value));
        }
        catch (Exception exception) when (exception is FormatException or OverflowException or InvalidDataException)
        {
            throw new VolumeProfileException($"{typeName}.{key}: {exception.Message}", line);
        }
    }

    private static JsonNode? ParseValue(SchemaDocument schema, FieldSchema field, YamlNode node)
    {
        string Scalar()
        {
            return node.Kind == YamlNodeKind.Scalar ? node.Text : throw new InvalidDataException("1 つの値でない");
        }

        switch (field.FieldType)
        {
            case "float":
                return JsonValue.Create((double)SceneYaml.ParseFloat(Scalar()));
            case "bool":
                return Scalar() switch
                {
                    "0" => JsonValue.Create(false),
                    "1" => JsonValue.Create(true),
                    var other => throw new FormatException($"bool は 0 か 1（{other}）"),
                };
            case "vec2":
                return SceneYaml.ParseFloats(node, ["x", "y"]);
            case "vec4":
                return SceneYaml.ParseFloats(node, ["x", "y", "z", "w"]);
            case "color":
                return SceneYaml.ParseFloats(node, ["r", "g", "b", "a"]);
            case "enum":
                var number = int.Parse(Scalar(), NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture);
                var info = field.EnumName is null ? null : schema.FindEnum(field.EnumName);
                var entry = info?.Values.FirstOrDefault(candidate => candidate.Value == number)
                    ?? throw new InvalidDataException($"{field.EnumName} に無い値: {number}");
                return JsonValue.Create(entry.Name);
            case "ref":
                return ParseReference(node);
            case "curve":
                return ParseCurve(node);
            default:
                throw new InvalidDataException($"読めないフィールドの型: {field.FieldType}");
        }
    }

    // パスの文字列か、{fileID: 0}（無参照）か、{fileID, guid, type}。
    private static JsonNode? ParseReference(YamlNode node)
    {
        if (node.Kind == YamlNodeKind.Scalar)
        {
            return JsonValue.Create(node.Text);
        }
        if (!SceneYaml.TryFileId(node, out var fileId))
        {
            throw new InvalidDataException("パスの文字列か {fileID: ...} の形でない");
        }
        if (node.GetText("guid") is not { } guid)
        {
            return fileId == 0 ? null : throw new InvalidDataException("guid が無い");
        }
        return EntityId.TryParse(guid, out _)
            ? new JsonObject { ["guid"] = guid, ["fileID"] = fileId }
            : throw new InvalidDataException($"guid が 32 桁の 16 進数でない: {guid}");
    }

    private static JsonObject ParseCurve(YamlNode node)
    {
        if (node.Kind != YamlNodeKind.Map)
        {
            throw new InvalidDataException("カーブの辞書でない");
        }
        var keys = new JsonArray();
        var keyNodes = node.Get("m_Curve") ?? YamlNode.Seq(false);
        if (keyNodes.Kind != YamlNodeKind.Seq)
        {
            throw new InvalidDataException("m_Curve が並びでない");
        }
        foreach (var item in keyNodes.Items)
        {
            if (item.Kind != YamlNodeKind.Map || item.Entries.Count != CurveKeyFields.Length)
            {
                throw new InvalidDataException("m_Curve の要素が {time, value, inSlope, outSlope} の辞書でない");
            }
            var key = new JsonObject();
            foreach (var name in CurveKeyFields)
            {
                key[name] = JsonValue.Create((double)SceneYaml.ParseFloat(
                    item.GetText(name) ?? throw new InvalidDataException($"{name} が無い")));
            }
            keys.Add(key);
        }
        return new JsonObject
        {
            ["keys"] = keys,
            ["preInfinity"] = ParseInfinity(node, "m_PreInfinity"),
            ["postInfinity"] = ParseInfinity(node, "m_PostInfinity"),
        };
    }

    private static long ParseInfinity(YamlNode node, string key)
    {
        return node.GetText(key) is { } text
            ? long.Parse(text, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture)
            : VolumeParameterValues.DefaultInfinity;
    }
}
