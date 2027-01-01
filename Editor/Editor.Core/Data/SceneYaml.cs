using System.Globalization;
using System.Text;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Scripts;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Data;

/// <summary>シーンのファイル（YAML）が読めない、または書けない。</summary>
public sealed class SceneYamlException : Exception
{
    public SceneYamlException(string message, int line = 0)
        : base(line > 0 ? $"{line} 行目: {message}" : message)
    {
        Line = line;
    }

    /// <summary>1 始まり。ファイルの行に結び付かないときは 0。</summary>
    public int Line { get; }
}

/// <summary>
/// シーンのファイルの読み書き。Unity と同じ YAML で、
/// オブジェクト 1 つを 1 ドキュメント（--- !u!クラス ID &amp;fileID）にする。
/// ランタイム側の Asset の ParseSceneYaml / EmitSceneYaml と、バイト列まで同じ形で書く。
/// </summary>
public static partial class SceneYaml
{
    private const int GameObjectClassId = 1;
    private const int TransformClassId = 4;
    private const int RenderSettingsClassId = 104;
    private const long RenderSettingsFileId = 2;
    private const int ScriptClassId = 114;

    // スクリプトのコンポーネントが、型を宣言する .h を指す鍵と、その fileID（Unity の MonoScript と同じ値）。
    private const string ScriptKey = "m_Script";
    internal const long ScriptFileId = 11500000;
    private const string EntityInfoType = "EntityInfo";
    private const string TransformType = "Transform";
    private const string Header = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n";

    /// <summary>本体が YAML のアセットの種類。ほかは、インポートしたアセット。</summary>
    internal static readonly string[] YamlAssetTypes = ["Material", "VolumeProfile", "RenderPipelineAsset", "AnimatorController", "AudioMixer", "AudioMixerGroup"];

    [GeneratedRegex(@"^--- !u!(\d+) &(-?\d+)( stripped)?$")]
    private static partial Regex DocumentHeader();

    // ---- 書く ----

    /// <param name="scripts">
    /// スクリプトのコンポーネントの型から、型を宣言する <c>.h</c> の GUID を引く表。ファイルに書くときに渡す。
    /// null のとき（ランタイムへ送る文字列など）と、表に無い型は、型の名前（<c>m_TypeName</c>）で書く。
    /// </param>
    /// <exception cref="SceneYamlException">型情報が足りない、書けない値があるとき。</exception>
    public static string Write(SceneDocument scene, SchemaDocument schema, ScriptTypeMap? scripts = null)
    {
        var builder = new StringBuilder(Header);
        var entityInfoSchema = schema.FindComponent(EntityInfoType)
            ?? throw new SceneYamlException("型情報に EntityInfo が無い");
        var transformSchema = schema.FindComponent(TransformType)
            ?? throw new SceneYamlException("型情報に Transform が無い");

        // RenderSettings は GameObject より前に置く。既定値のままなら書かない（C++ の WriteSceneYaml と同じ）。
        if (scene.Environment != EnvironmentSettings.Default)
        {
            var environment = scene.Environment;
            builder.Append(CultureInfo.InvariantCulture, $"--- !u!{RenderSettingsClassId} &{RenderSettingsFileId}\n");
            builder.Append("RenderSettings:\n  serializedVersion: 1\n");
            builder.Append(CultureInfo.InvariantCulture, $"  m_Sun: {{fileID: {environment.SunFileId}}}\n");
            builder.Append("  m_AmbientIntensity: ").Append(FloatText.Shortest(environment.AmbientIntensity)).Append('\n');
            builder.Append("  m_ReflectionIntensity: ").Append(FloatText.Shortest(environment.ReflectionIntensity)).Append('\n');
        }

        HashSet<EntityId>? referenced = null;
        var writtenInstances = new HashSet<PrefabInstanceData>();
        foreach (var entity in scene.Entities())
        {
            if (entity.PrefabLink is { } link)
            {
                // インスタンスの中のエンティティは、根の位置で、PrefabInstance のドキュメント 1 つにまとめて書く。
                if (writtenInstances.Add(link.Instance))
                {
                    referenced ??= ReferencedEntities(scene);
                    WritePrefabInstance(
                        builder, [.. scene.Entities().Where(member => member.PrefabLink?.Instance == link.Instance)], referenced, schema, scripts);
                }
                continue;
            }
            var info = entity.FindComponent(EntityInfoType) ?? ComponentData.CreateDefault(schema, EntityInfoType);
            var transform = entity.FindComponent(TransformType) ?? ComponentData.CreateDefault(schema, TransformType);
            // C++ の WriteSceneYaml と同じ並び: Transform を先にして、ほかは型名の順（ランタイムは読んだ並びを持たないため）。
            var others = entity.Components
                .Where(component => component.TypeName is not (EntityInfoType or TransformType))
                .OrderBy(component => component.TypeName, StringComparer.Ordinal);
            ComponentData[] ordered = [transform, .. others];

            WriteGameObject(builder, entity, info, entityInfoSchema, ordered, schema);
            foreach (var component in ordered)
            {
                if (component.TypeName == TransformType)
                {
                    WriteTransform(builder, entity, component, transformSchema, schema);
                }
                else
                {
                    WriteComponent(builder, entity, component, schema, scripts);
                }
            }
        }
        return builder.ToString();
    }

    private static void WriteGameObject(
        StringBuilder builder, EntityData entity, ComponentData info, ComponentSchema infoSchema,
        ComponentData[] components, SchemaDocument schema)
    {
        var staticOn = new EntityInfoView(info).IsStatic;
        builder.Append(CultureInfo.InvariantCulture, $"--- !u!{GameObjectClassId} &{entity.Id.LowBits()}\n");
        builder.Append("GameObject:\n");
        builder.Append(CultureInfo.InvariantCulture, $"  serializedVersion: {infoSchema.SerializedVersion}\n");
        builder.Append($"  m_EntityGuid: {entity.Id}\n");
        AppendFields(builder, infoSchema, info, schema, skip: "staticEditorFlags");
        AppendExtras(builder, info);
        builder.Append("  m_StaticEditorFlags: ").Append(staticOn ? "4294967295" : "0").Append('\n');
        builder.Append("  m_Component:\n");
        foreach (var component in components)
        {
            builder.Append(CultureInfo.InvariantCulture, $"  - component: {{fileID: {ComponentFileId(entity.Id, component.TypeName)}}}\n");
        }
    }

    private static void WriteTransform(
        StringBuilder builder, EntityData entity, ComponentData transform,
        ComponentSchema transformSchema, SchemaDocument schema)
    {
        AppendDocumentStart(builder, entity, TransformType, TransformClassId, "Transform");
        builder.Append(CultureInfo.InvariantCulture, $"  serializedVersion: {transformSchema.SerializedVersion}\n");
        builder.Append(CultureInfo.InvariantCulture, $"  m_GameObject: {{fileID: {entity.Id.LowBits()}}}\n");
        AppendFields(builder, transformSchema, transform, schema, skip: null);
        AppendExtras(builder, transform);
        if (entity.Children.Count == 0)
        {
            builder.Append("  m_Children: []\n");
        }
        else
        {
            builder.Append("  m_Children:\n");
            foreach (var child in entity.Children)
            {
                builder.Append(CultureInfo.InvariantCulture, $"  - {{fileID: {ComponentFileId(child, TransformType)}}}\n");
            }
        }
        var father = entity.Parent is { } parent ? ComponentFileId(parent, TransformType) : 0;
        builder.Append(CultureInfo.InvariantCulture, $"  m_Father: {{fileID: {father}}}\n");
    }

    private static void WriteComponent(
        StringBuilder builder, EntityData entity, ComponentData component, SchemaDocument schema, ScriptTypeMap? scripts)
    {
        var known = schema.FindComponent(component.TypeName);
        var classId = known?.ClassId ?? component.Extras?.ClassId
            ?? throw new SceneYamlException($"型情報に無く、ファイルから読んだものでもないコンポーネント: {component.TypeName}");
        var topKey = classId == ScriptClassId ? "MonoBehaviour" : component.TypeName;
        AppendDocumentStart(builder, entity, component.TypeName, classId, topKey);
        var version = known?.SerializedVersion ?? component.Extras?.SerializedVersion;
        if (version is { } value)
        {
            builder.Append(CultureInfo.InvariantCulture, $"  serializedVersion: {value}\n");
        }
        builder.Append(CultureInfo.InvariantCulture, $"  m_GameObject: {{fileID: {entity.Id.LowBits()}}}\n");
        if (classId == ScriptClassId)
        {
            // 組み込みの型は、同じ名前の .h がプロジェクトにあっても、型の名前で書く。
            if ((known is null || schema.IsScript(component.TypeName)) && scripts?.FindGuid(component.TypeName) is { } script)
            {
                builder.Append(CultureInfo.InvariantCulture, $"  {ScriptKey}: {{fileID: {ScriptFileId}, guid: {script}, type: 3}}\n");
            }
            else if (component.Extras?.Items.Any(item => item.Key == ScriptKey) != true)
            {
                builder.Append("  m_TypeName: ").Append(YamlTree.Quote(component.TypeName)).Append('\n');
            }
            // 残りは、読んだときに .h を引けなかった m_Script。読んだままの項目として持っていて、AppendExtras が書く。
        }
        if (known is not null)
        {
            AppendFields(builder, known, component, schema, skip: null);
        }
        AppendExtras(builder, component);
    }

    private static void AppendDocumentStart(StringBuilder builder, EntityData entity, string typeName, int classId, string topKey)
    {
        builder.Append(CultureInfo.InvariantCulture, $"--- !u!{classId} &{ComponentFileId(entity.Id, typeName)}\n");
        builder.Append(topKey).Append(":\n");
    }

    private static void AppendFields(
        StringBuilder builder, ComponentSchema component, ComponentData data, SchemaDocument schema, string? skip)
    {
        foreach (var field in component.Fields)
        {
            if (field.Name == skip)
            {
                continue;
            }
            var value = data.Values.TryGetValue(field.Name, out var current) ? current : field.DefaultValue;
            if (field.Meta.OmitDefault && JsonNode.DeepEquals(value, field.DefaultValue))
            {
                continue;
            }
            if (field.FieldType == "list")
            {
                AppendList(builder, schema, component.TypeName, field, value);
                continue;
            }
            builder.Append("  ").Append(YamlName(field.Name)).Append(": ")
                .Append(FormatValue(schema, component.TypeName, field, value)).Append('\n');
        }
    }

    /// <summary>並びのフィールド。空は <c>[]</c>、そうでなければ鍵と同じ位置に <c>- 値</c> の行を並べる（Unity の配列と同じ）。</summary>
    private static void AppendList(
        StringBuilder builder, SchemaDocument schema, string typeName, FieldSchema field, JsonNode? value)
    {
        if (value is not JsonArray items || field.Element is null)
        {
            throw new SceneYamlException($"{typeName}.{field.Name}: 要素の型が分かる配列でない");
        }
        builder.Append("  ").Append(YamlName(field.Name));
        if (items.Count == 0)
        {
            builder.Append(": []\n");
            return;
        }
        builder.Append(":\n");
        foreach (var item in items)
        {
            builder.Append("  - ").Append(FormatValue(schema, typeName, field.Element, item)).Append('\n');
        }
    }

    private static void AppendExtras(StringBuilder builder, ComponentData data)
    {
        if (data.Extras is { Items.Count: > 0 } extras)
        {
            YamlTree.EmitEntries(builder, extras.Items, 2);
        }
    }

    /// <summary>コンポーネントの fileID。エンティティの GUID の 16 バイトに型名の UTF-8 をつないだものの hash64。</summary>
    public static long ComponentFileId(EntityId entity, string typeName)
    {
        byte[] bytes = [.. entity.ToBytes(), .. Encoding.UTF8.GetBytes(typeName)];
        return unchecked((long)Hash64.Compute(bytes));
    }

    /// <summary>型情報のフィールド名を、YAML の項目の名前にする（spotAngle → m_SpotAngle）。</summary>
    public static string YamlName(string fieldName)
    {
        return "m_" + char.ToUpperInvariant(fieldName[0]) + fieldName[1..];
    }

    internal static string FormatValue(SchemaDocument schema, string typeName, FieldSchema field, JsonNode? value)
    {
        string Fail(string reason)
        {
            throw new SceneYamlException($"{typeName}.{field.Name}: {reason}");
        }

        switch (field.FieldType)
        {
            case "bool":
                return value is JsonValue flag && flag.TryGetValue<bool>(out var on) ? (on ? "1" : "0") : Fail("bool でない");
            case "int":
                return SchemaValueCheck.TryGetNumber(value, out var integer) && integer == Math.Floor(integer)
                    ? ((long)integer).ToString(CultureInfo.InvariantCulture)
                    : Fail("整数でない");
            case "layerMask":
                // ビットの集合は、符号なしの整数 1 つで書く（C++ の ComponentYaml と同じ）。
                return SchemaValueCheck.TryGetNumber(value, out var bits) && bits == Math.Floor(bits) && bits >= 0 && bits <= uint.MaxValue
                    ? ((long)bits).ToString(CultureInfo.InvariantCulture)
                    : Fail("0 から 4294967295 の整数でない");
            case "float":
                return SchemaValueCheck.TryGetNumber(value, out var number) && double.IsFinite(number)
                    ? FloatText.Shortest((float)number)
                    : Fail("数でない");
            case "vec2":
                return FormatFloats(value, ["x", "y"]) ?? Fail("数 2 つの配列でない");
            case "vec3":
                return FormatFloats(value, ["x", "y", "z"]) ?? Fail("数 3 つの配列でない");
            case "vec4" or "quat":
                return FormatFloats(value, ["x", "y", "z", "w"]) ?? Fail("数 4 つの配列でない");
            case "color":
                return FormatFloats(value, ["r", "g", "b", "a"]) ?? Fail("数 4 つの配列でない");
            case "string":
                return value is JsonValue text && text.TryGetValue<string>(out var content)
                    ? YamlTree.Quote(content)
                    : Fail("文字列でない");
            case "enum":
                var info = field.EnumName is null ? null : schema.FindEnum(field.EnumName);
                var entry = value is JsonValue name && name.TryGetValue<string>(out var enumName)
                    ? info?.Values.FirstOrDefault(candidate => candidate.Name == enumName)
                    : null;
                return entry is null ? Fail("enum の名前が型情報に無い") : entry.Value.ToString(CultureInfo.InvariantCulture);
            case "ref":
                return FormatReference(field, value) ?? Fail("参照の形が違う");
            case "curve" or "gradient":
                try
                {
                    return field.FieldType == "curve" ? SceneYamlValues.FormatCurve(value) : SceneYamlValues.FormatGradient(value);
                }
                catch (InvalidDataException exception)
                {
                    return Fail(exception.Message);
                }
            case "struct":
                return SceneYamlValues.FormatStruct(schema, typeName, field, value);
            default:
                return Fail($"書けないフィールドの型: {field.FieldType}");
        }
    }

    private static string? FormatFloats(JsonNode? value, string[] keys)
    {
        if (value is not JsonArray array || array.Count != keys.Length)
        {
            return null;
        }
        var parts = new List<string>();
        for (var index = 0; index < keys.Length; index++)
        {
            if (!SchemaValueCheck.TryGetNumber(array[index], out var number) || !double.IsFinite(number))
            {
                return null;
            }
            parts.Add($"{keys[index]}: {FloatText.Shortest((float)number)}");
        }
        return "{" + string.Join(", ", parts) + "}";
    }

    private static string? FormatReference(FieldSchema field, JsonNode? value)
    {
        if (value is null)
        {
            return "{fileID: 0}";
        }
        if (value is not JsonObject reference || field.Reference is null)
        {
            return null;
        }
        if (field.Reference.Kind == ReferenceKind.Entity)
        {
            return reference["entity"] is JsonValue id && id.TryGetValue<string>(out var text) && EntityId.TryParse(text, out var entity)
                ? string.Create(CultureInfo.InvariantCulture, $"{{fileID: {entity.LowBits()}}}")
                : null;
        }
        if (reference["guid"] is not JsonValue guid || !guid.TryGetValue<string>(out var guidText)
            || !EntityId.TryParse(guidText, out _)
            || !SchemaValueCheck.TryGetNumber(reference["fileID"], out var fileId))
        {
            return null;
        }
        var type = YamlAssetTypes.Contains(field.Reference.AssetType) ? 2 : 3;
        return string.Create(CultureInfo.InvariantCulture, $"{{fileID: {(long)fileId}, guid: {guidText}, type: {type}}}");
    }

    // ---- 読む ----

    internal sealed record Document(int Line, int ClassId, long FileId, string TopKey, YamlNode Body, bool Stripped = false);

    /// <summary>
    /// 根から深さ優先の順（親が先、兄弟は m_Children の順）のエンティティを返す。親は EntityData.Parent に入る。
    /// SceneDocument.ReplaceAll にそのまま渡せる。RenderSettings（クラス ID 104）は、中身が決まるまで読まずに捨てる。
    /// </summary>
    /// <param name="prefabs">GUID から元の Prefab を引く。Prefab のインスタンスを、元の中身と上書きからエンティティにするのに要る。</param>
    /// <exception cref="SceneYamlException">
    /// ファイルの形が違う、型情報の現行の版と serializedVersion が違う、インスタンスの元の Prefab が引けないとき。
    /// </exception>
    public static IReadOnlyList<EntityData> Read(
        string yaml, SchemaDocument schema, Func<string, PrefabAsset?>? prefabs = null, ScriptTypeMap? scripts = null)
    {
        var documents = SplitDocuments(yaml);
        var entityInfoSchema = schema.FindComponent(EntityInfoType)
            ?? throw new SceneYamlException("型情報に EntityInfo が無い");

        // GameObject の fileID から GUID を引く表。エンティティ参照の値を読むのに要る。
        var guids = new Dictionary<long, EntityId>();
        foreach (var document in documents.Where(document => document is { ClassId: GameObjectClassId, Stripped: false }))
        {
            var guidText = document.Body.GetText("m_EntityGuid");
            if (!EntityId.TryParse(guidText, out var guid))
            {
                throw new SceneYamlException("GameObject の m_EntityGuid が GUID の形でない", document.Line);
            }
            if (!guids.TryAdd(document.FileId, guid))
            {
                throw new SceneYamlException($"fileID が重なっている: {document.FileId}", document.Line);
            }
        }

        // Prefab のインスタンスは、PrefabInstance のドキュメントの位置に、展開したエンティティを入れる。
        var transformOwner = new Dictionary<long, EntityId>();
        var instances = ExpandInstances(documents, schema, prefabs, guids, transformOwner);

        var entities = new Dictionary<EntityId, ReadEntity>();
        var order = new List<EntityId>();
        foreach (var document in documents)
        {
            if (instances.TryGetValue(document, out var members))
            {
                foreach (var member in members)
                {
                    if (!entities.TryAdd(member.Id, member))
                    {
                        throw new SceneYamlException($"同じ GUID のエンティティがある: {member.Id}", document.Line);
                    }
                    order.Add(member.Id);
                }
                continue;
            }
            if (document is not { ClassId: GameObjectClassId, Stripped: false })
            {
                continue;
            }
            var guid = guids[document.FileId];
            if (entities.ContainsKey(guid))
            {
                throw new SceneYamlException($"同じ GUID のエンティティがある: {guid}", document.Line);
            }
            entities[guid] = new ReadEntity(guid, ReadGameObject(document, entityInfoSchema, schema, guids));
            order.Add(guid);
        }

        // stripped は、インスタンスの中身の別名で、中身を持たない（Transform のほかの stripped は読み飛ばす）。
        foreach (var document in documents.Where(document =>
            !document.Stripped && document.ClassId is not (GameObjectClassId or RenderSettingsClassId or PrefabInstanceClassId)))
        {
            var ownerFileId = ReadFileId(document, "m_GameObject");
            if (!guids.TryGetValue(ownerFileId, out var owner))
            {
                throw new SceneYamlException($"m_GameObject が指す GameObject が無い: {ownerFileId}", document.Line);
            }
            var entity = entities[owner];
            var component = ReadComponent(document, schema, guids, entity, transformOwner, owner, scripts);
            if (component is not null)
            {
                entity.ByFileId[document.FileId] = component;
                // インスタンスの中のエンティティに付くドキュメントは、インスタンスに足したコンポーネント。
                if (entity.Link is { } link)
                {
                    link.Instance.AddedComponents.Add(new AddedComponent(link.SourceFileId, component.TypeName));
                }
            }
        }

        return Assemble(entities, order, transformOwner, schema);
    }

    /// <summary>RenderSettings（クラス ID 104）を読む。無ければ既定値。</summary>
    /// <exception cref="SceneYamlException">ファイルの形が違う。</exception>
    public static EnvironmentSettings ReadEnvironment(string yaml)
    {
        var document = SplitDocuments(yaml).FirstOrDefault(document => document.ClassId == RenderSettingsClassId);
        if (document is null)
        {
            return EnvironmentSettings.Default;
        }
        float Intensity(string key, float fallback)
        {
            return document.Body.GetText(key) is { } text
                && float.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out var value) ? value : fallback;
        }
        var sun = document.Body.Get("m_Sun") is null ? 0 : ReadFileId(document, "m_Sun");
        return new EnvironmentSettings(sun, Intensity("m_AmbientIntensity", 1f), Intensity("m_ReflectionIntensity", 1f)).Clamped();
    }

    private sealed class ReadEntity
    {
        public ReadEntity(EntityId id, ComponentData info)
        {
            Id = id;
            Info = info;
        }

        public EntityId Id { get; }
        public ComponentData Info { get; }
        public Dictionary<long, ComponentData> ByFileId { get; } = [];
        public long TransformFileId { get; set; }
        public long? Father { get; set; }
        public long[] Children { get; set; } = [];
        public PrefabLink? Link { get; set; }
    }

    internal static List<Document> SplitDocuments(string yaml)
    {
        var documents = new List<Document>();
        var lines = yaml.Split('\n');
        var body = new StringBuilder();
        Match? header = null;
        var headerLine = 0;

        void Flush()
        {
            if (header is null)
            {
                return;
            }
            YamlNode root;
            try
            {
                root = YamlTree.Parse(body.ToString());
            }
            catch (Exception exception) when (exception is not SceneYamlException)
            {
                throw new SceneYamlException($"ドキュメントが YAML として読めない: {exception.Message}", headerLine);
            }
            if (root is not { Kind: YamlNodeKind.Map, Entries.Count: 1 } || root.Entries[0].Value.Kind != YamlNodeKind.Map)
            {
                throw new SceneYamlException("ドキュメントは、最上位の鍵が 1 つの辞書でなければならない", headerLine);
            }
            documents.Add(new Document(
                headerLine, int.Parse(header.Groups[1].Value, CultureInfo.InvariantCulture),
                long.Parse(header.Groups[2].Value, CultureInfo.InvariantCulture), root.Entries[0].Key, root.Entries[0].Value, header.Groups[3].Success));
        }

        for (var index = 0; index < lines.Length; index++)
        {
            var line = lines[index].TrimEnd('\r');
            if (line.StartsWith("---", StringComparison.Ordinal))
            {
                Flush();
                header = DocumentHeader().Match(line);
                if (!header.Success
                    || !int.TryParse(header.Groups[1].Value, NumberStyles.None, CultureInfo.InvariantCulture, out _)
                    || !long.TryParse(header.Groups[2].Value, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out _))
                {
                    throw new SceneYamlException($"ドキュメントの区切りの形が違う（--- !u!<クラス ID> &<fileID>）: {line}", index + 1);
                }
                headerLine = index + 1;
                body.Clear();
            }
            else if (header is null)
            {
                if (line.Length > 0 && !line.StartsWith('%') && !line.StartsWith('#'))
                {
                    throw new SceneYamlException($"最初のドキュメントの前に、読めない行がある: {line}", index + 1);
                }
            }
            else
            {
                body.Append(line).Append('\n');
            }
        }
        Flush();
        return documents;
    }

    private static long ReadFileId(Document document, string key)
    {
        var node = document.Body.Get(key);
        return node is not null && TryFileId(node, out var id)
            ? id
            : throw new SceneYamlException($"{key} が {{fileID: ...}} の形でない", document.Line);
    }

    internal static bool TryFileId(YamlNode node, out long id)
    {
        id = 0;
        return node is { Kind: YamlNodeKind.Map } && node.GetText("fileID") is { } text
            && long.TryParse(text, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out id);
    }

    private static int ReadVersion(Document document, int? expected)
    {
        if (document.Body.GetText("serializedVersion") is not { } text
            || !int.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out var version))
        {
            throw new SceneYamlException("serializedVersion が無い", document.Line);
        }
        if (expected is { } current && version != current)
        {
            throw new SceneYamlException(
                $"serializedVersion が現行の版（{current}）と違う（{version}）。移行はまだ作っていない", document.Line);
        }
        return version;
    }

    private static ComponentData ReadGameObject(
        Document document, ComponentSchema infoSchema, SchemaDocument schema, Dictionary<long, EntityId> guids)
    {
        _ = ReadVersion(document, infoSchema.SerializedVersion);
        var info = ComponentData.CreateDefault(schema, EntityInfoType);
        var extras = new FileExtras();
        foreach (var (key, node) in document.Body.Entries)
        {
            switch (key)
            {
                case "serializedVersion" or "m_EntityGuid" or "m_Component":
                    break;
                case "m_StaticEditorFlags":
                    // 0 以外を入として読む。
                    new EntityInfoView(info).IsStatic = !(node.Kind == YamlNodeKind.Scalar && node.Text == "0");
                    break;
                default:
                    ReadField(key, node, infoSchema, info, extras, schema, guids, document.Line);
                    break;
            }
        }
        if (extras.Items.Count > 0)
        {
            info.Extras = extras;
        }
        return info;
    }

    /// <summary>
    /// <c>m_Script</c> の GUID から、型の名前を引く。表が無いか、表に無い GUID（<c>.h</c> を消したあとなど）のときは、
    /// ほかの型と重ならない仮の名前にする。このとき <c>m_Script</c> は、読んだままの項目として残り、書くときにそのまま出る。
    /// </summary>
    private static string ScriptTypeName(Document document, ScriptTypeMap? scripts, out bool resolved)
    {
        var text = document.Body.Get(ScriptKey)?.GetText("guid")
            ?? throw new SceneYamlException("MonoBehaviour の m_TypeName が無い（m_Script の guid も無い）", document.Line);
        var name = Assets.AssetGuid.TryParse(text, out var guid) ? scripts?.FindTypeName(guid) : null;
        resolved = name is not null;
        return name ?? $"Script({text})";
    }

    private static ComponentData? ReadComponent(
        Document document, SchemaDocument schema, Dictionary<long, EntityId> guids, ReadEntity entity,
        Dictionary<long, EntityId> transformOwner, EntityId owner, ScriptTypeMap? scripts)
    {
        string typeName;
        ComponentSchema? known;
        var scriptResolved = false;
        if (document.ClassId == TransformClassId)
        {
            typeName = TransformType;
            known = schema.FindComponent(TransformType);
        }
        else if (document.ClassId == ScriptClassId)
        {
            typeName = document.Body.GetText("m_TypeName") ?? ScriptTypeName(document, scripts, out scriptResolved);
            known = schema.FindComponent(typeName);
        }
        else
        {
            known = schema.Components.FirstOrDefault(
                component => component.ClassId == document.ClassId && component.TypeName is not (TransformType or EntityInfoType));
            typeName = known?.TypeName ?? document.TopKey;
        }

        var version = ReadVersion(document, known?.SerializedVersion);
        var extras = known is null ? new FileExtras { ClassId = document.ClassId, SerializedVersion = version } : new FileExtras();
        var data = known is null ? new ComponentData(typeName) : ComponentData.CreateDefault(schema, typeName);
        foreach (var (key, node) in document.Body.Entries)
        {
            switch (key)
            {
                case "serializedVersion" or "m_GameObject":
                    break;
                case "m_TypeName" when document.ClassId == ScriptClassId:
                    break;
                case ScriptKey when scriptResolved:
                    break;
                case "m_Father" when document.ClassId == TransformClassId:
                    entity.Father = TryFileId(node, out var father)
                        ? father
                        : throw new SceneYamlException("m_Father が {fileID: ...} の形でない", document.Line);
                    break;
                case "m_Children" when document.ClassId == TransformClassId:
                    entity.Children = [.. ReadFileIdList(node, document)];
                    break;
                default:
                    if (known is null)
                    {
                        extras.Items.Add(new(key, node));
                    }
                    else
                    {
                        ReadField(key, node, known, data, extras, schema, guids, document.Line);
                    }
                    break;
            }
        }
        if (document.ClassId == TransformClassId)
        {
            if (!transformOwner.TryAdd(document.FileId, owner))
            {
                throw new SceneYamlException($"fileID が重なっている: {document.FileId}", document.Line);
            }
            entity.TransformFileId = document.FileId;
        }
        if (extras.Items.Count > 0 || known is null)
        {
            data.Extras = extras;
        }
        return data;
    }

    private static IEnumerable<long> ReadFileIdList(YamlNode node, Document document)
    {
        if (node.Kind != YamlNodeKind.Seq)
        {
            throw new SceneYamlException("m_Children が並びでない", document.Line);
        }
        foreach (var item in node.Items)
        {
            if (!TryFileId(item, out var id))
            {
                throw new SceneYamlException("m_Children の要素が {fileID: ...} の形でない", document.Line);
            }
            yield return id;
        }
    }

    private static void ReadField(
        string key, YamlNode node, ComponentSchema component, ComponentData data, FileExtras extras,
        SchemaDocument schema, Dictionary<long, EntityId> guids, int line)
    {
        var field = component.Fields.FirstOrDefault(candidate => YamlName(candidate.Name) == key);
        if (field is null)
        {
            // 型情報から無くなったフィールドは、捨てずに持って書き戻す。
            extras.Items.Add(new(key, node));
            return;
        }
        try
        {
            data.Set(field.Name, ParseValue(schema, field, node, guids));
        }
        catch (Exception exception) when (exception is FormatException or OverflowException or InvalidDataException)
        {
            throw new SceneYamlException($"{component.TypeName}.{field.Name}: {exception.Message}", line);
        }
    }

    internal static JsonNode? ParseValue(SchemaDocument schema, FieldSchema field, YamlNode node, Dictionary<long, EntityId> guids)
    {
        string Scalar()
        {
            return node.Kind == YamlNodeKind.Scalar ? node.Text : throw new InvalidDataException("1 つの値でない");
        }

        switch (field.FieldType)
        {
            case "bool":
                return Scalar() switch
                {
                    "0" => JsonValue.Create(false),
                    "1" => JsonValue.Create(true),
                    var other => throw new FormatException($"bool は 0 か 1（{other}）"),
                };
            case "int":
                return JsonValue.Create(long.Parse(Scalar(), NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture));
            case "layerMask":
                return JsonValue.Create((long)uint.Parse(Scalar(), NumberStyles.None, CultureInfo.InvariantCulture));
            case "list":
                if (node.Kind != YamlNodeKind.Seq || field.Element is null)
                {
                    throw new InvalidDataException("並びでない");
                }
                return new JsonArray([.. node.Items.Select(item => ParseValue(schema, field.Element, item, guids))]);
            case "float":
                return JsonValue.Create((double)ParseFloat(Scalar()));
            case "vec2":
                return ParseFloats(node, ["x", "y"]);
            case "vec3":
                return ParseFloats(node, ["x", "y", "z"]);
            case "vec4" or "quat":
                return ParseFloats(node, ["x", "y", "z", "w"]);
            case "color":
                return ParseFloats(node, ["r", "g", "b", "a"]);
            case "string":
                return JsonValue.Create(Scalar());
            case "enum":
                var value = int.Parse(Scalar(), NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture);
                var info = field.EnumName is null ? null : schema.FindEnum(field.EnumName);
                var entry = info?.Values.FirstOrDefault(candidate => candidate.Value == value)
                    ?? throw new InvalidDataException($"{field.EnumName} に無い値: {value}");
                return JsonValue.Create(entry.Name);
            case "ref":
                return ParseReference(field, node, guids);
            case "curve":
                return SceneYamlValues.ParseCurve(node);
            case "gradient":
                return SceneYamlValues.ParseGradient(node);
            case "struct":
                return SceneYamlValues.ParseStruct(schema, field, node, guids);
            default:
                throw new InvalidDataException($"読めないフィールドの型: {field.FieldType}");
        }
    }

    internal static float ParseFloat(string text)
    {
        var value = float.Parse(text, NumberStyles.Float, CultureInfo.InvariantCulture);
        return float.IsFinite(value) ? value : throw new FormatException($"有限でない数: {text}");
    }

    internal static JsonArray ParseFloats(YamlNode node, string[] keys)
    {
        if (node.Kind != YamlNodeKind.Map || node.Entries.Count != keys.Length)
        {
            throw new InvalidDataException($"{{{string.Join(", ", keys)}}} の形でない");
        }
        return JsonVectors.Write([.. keys.Select(key => ParseFloat(
            node.GetText(key) ?? throw new InvalidDataException($"{key} が無い")))]);
    }

    private static JsonNode? ParseReference(FieldSchema field, YamlNode node, Dictionary<long, EntityId> guids)
    {
        if (!TryFileId(node, out var fileId))
        {
            throw new InvalidDataException("{fileID: ...} の形でない");
        }
        if (field.Reference?.Kind == ReferenceKind.Entity)
        {
            if (fileId == 0)
            {
                return null;
            }
            return guids.TryGetValue(fileId, out var entity)
                ? new JsonObject { ["entity"] = entity.ToString() }
                : throw new InvalidDataException($"参照先の GameObject が無い: {fileId}");
        }
        if (node.GetText("guid") is not { } guid)
        {
            // guid が無くて fileID が 0 でないものは壊れている。
            return fileId == 0 ? null : throw new InvalidDataException("guid が無い");
        }
        return new JsonObject { ["guid"] = guid, ["fileID"] = fileId };
    }

    private static List<EntityData> Assemble(
        Dictionary<EntityId, ReadEntity> entities, List<EntityId> order, Dictionary<long, EntityId> transformOwner,
        SchemaDocument schema)
    {
        var result = new List<EntityData>();

        void Add(ReadEntity entity, EntityId? parent)
        {
            // EntityInfo を先頭に、残りはファイルのドキュメントの順。Transform が無いときは、末尾に既定値を足す。
            var components = new List<ComponentData> { entity.Info };
            components.AddRange(entity.ByFileId.Values);
            if (entity.TransformFileId == 0)
            {
                components.Add(ComponentData.CreateDefault(schema, TransformType));
            }
            result.Add(new EntityData(entity.Id, parent, components) { PrefabLink = entity.Link });
            foreach (var childFileId in entity.Children)
            {
                if (!transformOwner.TryGetValue(childFileId, out var childId) || entities[childId].Father is not { } father
                    || !transformOwner.TryGetValue(father, out var fatherOwner) || fatherOwner != entity.Id)
                {
                    throw new SceneYamlException($"m_Children と m_Father が合わない: {childFileId}");
                }
                Add(entities[childId], entity.Id);
            }
        }

        foreach (var id in order)
        {
            var entity = entities[id];
            if (entity.Father is long father && father != 0)
            {
                continue;
            }
            Add(entity, null);
        }
        if (result.Count != entities.Count)
        {
            throw new SceneYamlException("m_Father と m_Children が合わない（親子が輪になっている、または親の m_Children に無い）");
        }
        return result;
    }
}

/// <summary>
/// C++ の std::to_chars(float)（引数なし）と同じ、読み戻すと同じ値になる最短の 10 進表記。
/// 固定小数と指数の表記のうち短いほう（同じ長さなら固定小数）を選ぶ。
/// </summary>
public static class FloatText
{
    public static string Shortest(float value)
    {
        if (value == 0)
        {
            return float.IsNegative(value) ? "-0" : "0";
        }

        // .NET の "R" は最短の桁を返す。表記の違い（E 表記になる桁）を吸収するため、桁と指数に分けて組み直す。
        var text = value.ToString("R", CultureInfo.InvariantCulture);
        var negative = text.StartsWith('-');
        if (negative)
        {
            text = text[1..];
        }
        var exponent = 0;
        var exponentAt = text.IndexOf('E');
        if (exponentAt >= 0)
        {
            exponent = int.Parse(text[(exponentAt + 1)..], NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture);
            text = text[..exponentAt];
        }
        var point = text.IndexOf('.');
        var digits = text.Replace(".", string.Empty);
        // 10 進の指数（先頭の桁の位）。
        var exp10 = (point < 0 ? text.Length : point) - 1 + exponent;
        var leading = digits.Length - digits.TrimStart('0').Length;
        digits = digits[leading..].TrimEnd('0');
        exp10 -= leading;

        var scientific = digits[0] + (digits.Length > 1 ? "." + digits[1..] : string.Empty)
            + "e" + (exp10 < 0 ? "-" : "+") + Math.Abs(exp10).ToString("00", CultureInfo.InvariantCulture);
        string fixedText;
        if (exp10 >= digits.Length - 1)
        {
            fixedText = digits + new string('0', exp10 - (digits.Length - 1));
        }
        else if (exp10 >= 0)
        {
            fixedText = digits[..(exp10 + 1)] + "." + digits[(exp10 + 1)..];
        }
        else
        {
            fixedText = "0." + new string('0', -exp10 - 1) + digits;
        }
        var chosen = scientific.Length < fixedText.Length ? scientific : fixedText;
        return negative ? "-" + chosen : chosen;
    }
}
