using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;

namespace SDEngine.Editor.Core.Protocol;

public enum EnvelopeKind
{
    Command,
    Query,
    Response,
    Event,
}

public enum EnvelopeError
{
    InvalidJson,
    NotAnObject,
    MissingField,
    UnknownKind,
    BadFieldType,
}

public sealed class EnvelopeException(EnvelopeError error) : ProtocolException($"メッセージを読めない: {error}")
{
    public EnvelopeError Error { get; } = error;
}

/// <summary>メッセージの本文の読み書きに使う設定。float は有効桁 9 桁で書く（N-21-01）。</summary>
public static class ProtocolJson
{
    public static JsonSerializerOptions Options { get; } = new() { Converters = { new Float9JsonConverter() } };

    private sealed class Float9JsonConverter : JsonConverter<float>
    {
        public override float Read(ref Utf8JsonReader reader, Type typeToConvert, JsonSerializerOptions options)
        {
            return reader.GetSingle();
        }

        public override void Write(Utf8JsonWriter writer, float value, JsonSerializerOptions options)
        {
            if (!float.IsFinite(value))
            {
                throw new ArgumentException("NaN と無限大はメッセージに書けない");
            }
            // 9 桁なら、float から文字列、文字列から float の往復がビット列まで一致する。
            writer.WriteRawValue(value.ToString("G9", CultureInfo.InvariantCulture));
        }
    }
}

/// <summary>
/// 1 フレームの JSON（21_通信と同期 3.4 節の「メッセージの形式」）。C++ の Envelope と同じ形。
/// epoch と seq はドキュメントの命令だけ、corr は問い合わせと応答だけ、ok と error は応答だけが持つ。
/// </summary>
public sealed record Envelope
{
    public required EnvelopeKind Kind { get; init; }

    public required string Type { get; init; }

    public JsonObject Body { get; init; } = [];

    public long? Epoch { get; init; }

    public long? Seq { get; init; }

    public long? Corr { get; init; }

    public bool? Ok { get; init; }

    public JsonObject? Error { get; init; }

    /// <summary>未知のフィールドは無視する。kind、type、body が無い、または形が違うものは不正。</summary>
    /// <exception cref="EnvelopeException">不正なとき。</exception>
    public static Envelope Parse(string json)
    {
        try
        {
            return ParseCore(json);
        }
        catch (ArgumentException)
        {
            // キーが重複した JSON は、JsonObject の読み出しで ArgumentException になる。
            throw new EnvelopeException(EnvelopeError.InvalidJson);
        }
    }

    private static Envelope ParseCore(string json)
    {
        JsonNode? node;
        try
        {
            node = JsonNode.Parse(json);
        }
        catch (JsonException)
        {
            throw new EnvelopeException(EnvelopeError.InvalidJson);
        }
        if (node is not JsonObject root)
        {
            throw new EnvelopeException(EnvelopeError.NotAnObject);
        }

        if (!root.TryGetPropertyValue("kind", out var kindNode) || !root.TryGetPropertyValue("type", out var typeNode)
            || !root.TryGetPropertyValue("body", out var bodyNode) || kindNode is null || typeNode is null || bodyNode is null)
        {
            throw new EnvelopeException(EnvelopeError.MissingField);
        }
        if (!TryGetString(kindNode, out var kindText) || !TryGetString(typeNode, out var type)
            || bodyNode is not JsonObject body || type.Length == 0)
        {
            throw new EnvelopeException(EnvelopeError.BadFieldType);
        }
        var kind = ParseKind(kindText) ?? throw new EnvelopeException(EnvelopeError.UnknownKind);

        bool? ok = null;
        if (root.TryGetPropertyValue("ok", out var okNode) && okNode is not null)
        {
            ok = okNode is JsonValue okValue && okValue.TryGetValue<bool>(out var okBool)
                ? okBool
                : throw new EnvelopeException(EnvelopeError.BadFieldType);
        }
        JsonObject? error = null;
        if (root.TryGetPropertyValue("error", out var errorNode) && errorNode is not null)
        {
            error = errorNode as JsonObject ?? throw new EnvelopeException(EnvelopeError.BadFieldType);
            // 親のノードから外す（別の JsonObject の子には直接入れられないため）。
            error = (JsonObject)error.DeepClone();
        }

        return new Envelope
        {
            Kind = kind,
            Type = type,
            Body = (JsonObject)body.DeepClone(),
            Epoch = ReadOptionalInteger(root, "epoch"),
            Seq = ReadOptionalInteger(root, "seq"),
            Corr = ReadOptionalInteger(root, "corr"),
            Ok = ok,
            Error = error,
        };
    }

    /// <summary>生成されたメッセージの型（<c>Hello</c> など）から、本文を作る。</summary>
    public static Envelope Create<T>(EnvelopeKind kind, string type, T message)
        where T : notnull
    {
        var body = JsonSerializer.SerializeToNode(message, ProtocolJson.Options) as JsonObject
            ?? throw new ArgumentException("メッセージが JSON のオブジェクトにならない", nameof(message));
        return new Envelope { Kind = kind, Type = type, Body = body };
    }

    /// <summary>本文を、生成されたメッセージの型に読む。未知のフィールドは無視し、無いフィールドは既定値のまま。</summary>
    /// <exception cref="JsonException">値の型が合わないとき。</exception>
    public T ReadBody<T>()
    {
        return Body.Deserialize<T>(ProtocolJson.Options) ?? throw new JsonException("本文が null");
    }

    public string ToJson()
    {
        var root = new JsonObject
        {
            ["kind"] = KindToString(Kind),
            ["type"] = Type,
            ["body"] = Body.DeepClone(),
        };
        if (Epoch is { } epoch)
        {
            root["epoch"] = epoch;
        }
        if (Seq is { } seq)
        {
            root["seq"] = seq;
        }
        if (Corr is { } corr)
        {
            root["corr"] = corr;
        }
        if (Ok is { } ok)
        {
            root["ok"] = ok;
        }
        if (Error is { } error)
        {
            root["error"] = error.DeepClone();
        }
        return root.ToJsonString();
    }

    public static string KindToString(EnvelopeKind kind)
    {
        return kind switch
        {
            EnvelopeKind.Command => "cmd",
            EnvelopeKind.Query => "qry",
            EnvelopeKind.Response => "rsp",
            EnvelopeKind.Event => "evt",
            _ => throw new ArgumentOutOfRangeException(nameof(kind)),
        };
    }

    private static EnvelopeKind? ParseKind(string text)
    {
        return text switch
        {
            "cmd" => EnvelopeKind.Command,
            "qry" => EnvelopeKind.Query,
            "rsp" => EnvelopeKind.Response,
            "evt" => EnvelopeKind.Event,
            _ => null,
        };
    }

    private static bool TryGetString(JsonNode node, out string text)
    {
        if (node is JsonValue value && value.TryGetValue<string>(out var found))
        {
            text = found;
            return true;
        }
        text = string.Empty;
        return false;
    }

    private static long? ReadOptionalInteger(JsonObject root, string key)
    {
        if (!root.TryGetPropertyValue(key, out var node) || node is null)
        {
            return null;
        }
        if (node is JsonValue value && value.TryGetValue<long>(out var number))
        {
            return number;
        }
        throw new EnvelopeException(EnvelopeError.BadFieldType);
    }
}
