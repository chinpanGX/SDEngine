using System.Buffers.Binary;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// digest に入れる値の正規バイト列を作る（21_通信と同期 3.4 節の digest、notes C §4.4 の bytes(value)。N-21-03）。
/// C++ の SDEngine::DigestBytes（Core/Reflection/DigestBytes.h）と同じ並びで書く。共有のテスト用データ
/// （Tests/Data/Sync/）で、両側の結果が一致することを確かめる（X-17）。
/// 整数と float はリトルエンディアン。
/// </summary>
public sealed class DigestBytes
{
    private const uint QuietNanBits = 0x7fc00000u;

    private readonly List<byte> _bytes = [];

    public void Clear()
    {
        _bytes.Clear();
    }

    public void AppendU8(byte value)
    {
        _bytes.Add(value);
    }

    public void AppendU32(uint value)
    {
        Span<byte> buffer = stackalloc byte[4];
        BinaryPrimitives.WriteUInt32LittleEndian(buffer, value);
        _bytes.AddRange(buffer);
    }

    public void AppendI32(int value)
    {
        AppendU32(unchecked((uint)value));
    }

    public void AppendI64(long value)
    {
        Span<byte> buffer = stackalloc byte[8];
        BinaryPrimitives.WriteInt64LittleEndian(buffer, value);
        _bytes.AddRange(buffer);
    }

    /// <summary>ビット列をそのまま入れる（-0 はそのまま。NaN は quiet NaN の 0x7fc00000 にそろえる）。</summary>
    public void AppendFloat(float value)
    {
        AppendU32(float.IsNaN(value) ? QuietNanBits : BitConverter.SingleToUInt32Bits(value));
    }

    /// <summary>u32 の長さ + UTF-8。</summary>
    public void AppendString(string value)
    {
        var utf8 = Encoding.UTF8.GetBytes(value);
        AppendU32((uint)utf8.Length);
        _bytes.AddRange(utf8);
    }

    /// <summary>長さを付けずに、UTF-8 をそのまま入れる（型名の区切りは呼ぶ側が <see cref="AppendU8"/>(0) で入れる）。</summary>
    public void AppendRaw(string value)
    {
        _bytes.AddRange(Encoding.UTF8.GetBytes(value));
    }

    /// <summary>表記（32 桁）の順の 16 バイト。</summary>
    public void AppendGuid(EntityId id)
    {
        _bytes.AddRange(id.ToBytes());
    }

    public void AppendZeroGuid()
    {
        _bytes.AddRange(new byte[16]);
    }

    public byte[] ToArray()
    {
        return [.. _bytes];
    }

    /// <summary><see cref="Hash64.Compute(ReadOnlySpan{byte})"/> の値。</summary>
    public ulong Hash()
    {
        return Hash64.Compute(CollectionsMarshal.AsSpan(_bytes));
    }

    /// <summary>ドキュメントの digest: hash64(kind の長さ付き文字列 + 中身の正規バイト列)（notes C §4.4 の digest(doc)）。</summary>
    public static ulong HashDocument(string kind, ReadOnlySpan<byte> content)
    {
        var bytes = new DigestBytes();
        bytes.AppendString(kind);
        bytes._bytes.AddRange(content);
        return bytes.Hash();
    }

    /// <summary>
    /// 型情報の JSON の値を、フィールドの型に従って足す。
    /// bool=1B / int=int32 / float=4B / vec2・vec3・vec4・quat・color=float を並べる / string=長さ付き / enum=int32 の値 /
    /// layerMask=u32 / ref（Entity=GUID の 16B、Asset=GUID の 16B + fileID の 8B。無参照は 0）/
    /// curve=鍵の数 + 各鍵の 4 float + preInfinity と postInfinity / list=要素数 + 各要素。
    /// JSON が型に合わないときは false（途中まで足したままなので、呼ぶ側が印を入れる）。
    /// </summary>
    public bool AppendField(SchemaDocument schema, FieldSchema field, JsonNode? value)
    {
        switch (field.FieldType)
        {
            case "bool":
                if (value is JsonValue flag && flag.TryGetValue<bool>(out var boolean))
                {
                    AppendU8(boolean ? (byte)1 : (byte)0);
                    return true;
                }
                return false;
            case "int":
                if (TryGetInteger(value, out var integer))
                {
                    AppendI32(unchecked((int)integer));
                    return true;
                }
                return false;
            case "float":
                return AppendOneFloat(value);
            case "vec2":
                return AppendFloats(value, 2);
            case "vec3":
                return AppendFloats(value, 3);
            case "vec4" or "quat" or "color":
                return AppendFloats(value, 4);
            case "string":
                if (value is JsonValue text && text.TryGetValue<string>(out var textValue))
                {
                    AppendString(textValue);
                    return true;
                }
                return false;
            case "enum":
                return AppendEnum(schema, field, value);
            case "layerMask":
                if (TryGetInteger(value, out var mask) && mask >= 0)
                {
                    AppendU32(unchecked((uint)mask));
                    return true;
                }
                return false;
            case "ref":
                return AppendReference(field, value);
            case "curve":
                return AppendCurve(value);
            case "list":
                if (value is JsonArray items && field.Element is { } element)
                {
                    AppendU32((uint)items.Count);
                    foreach (var item in items)
                    {
                        if (!AppendField(schema, element, item))
                        {
                            return false;
                        }
                    }
                    return true;
                }
                return false;
            default:
                return false;
        }
    }

    private static bool TryGetInteger(JsonNode? value, out long integer)
    {
        integer = 0;
        // 64 bit の整数は、double を通さず long のまま読む（2^53 を超える fileID が丸められないように）。
        if (value is JsonValue exact && exact.TryGetValue<long>(out var exactInteger))
        {
            integer = exactInteger;
            return true;
        }
        if (!SchemaValueCheck.TryGetNumber(value, out var number) || !double.IsFinite(number) || number != Math.Floor(number))
        {
            return false;
        }
        integer = (long)number;
        return true;
    }

    // JSON は nan と inf を書けず null にする。null は NaN として入れる。
    private bool AppendOneFloat(JsonNode? value)
    {
        if (value is null)
        {
            AppendFloat(float.NaN);
            return true;
        }
        if (!SchemaValueCheck.TryGetNumber(value, out var number))
        {
            return false;
        }
        AppendFloat((float)number);
        return true;
    }

    private bool AppendFloats(JsonNode? value, int count)
    {
        if (value is not JsonArray array || array.Count != count)
        {
            return false;
        }
        foreach (var element in array)
        {
            if (!AppendOneFloat(element))
            {
                return false;
            }
        }
        return true;
    }

    private bool AppendEnum(SchemaDocument schema, FieldSchema field, JsonNode? value)
    {
        if (field.EnumName is null || schema.FindEnum(field.EnumName) is not { } info
            || value is not JsonValue text || !text.TryGetValue<string>(out var name))
        {
            return false;
        }
        foreach (var entry in info.Values)
        {
            if (entry.Name == name)
            {
                AppendI32(entry.Value);
                return true;
            }
        }
        return false;
    }

    private bool AppendGuidText(JsonNode? value)
    {
        if (value is not JsonValue text || !text.TryGetValue<string>(out var guid) || !EntityId.TryParse(guid, out var id))
        {
            return false;
        }
        AppendGuid(id);
        return true;
    }

    private bool AppendReference(FieldSchema field, JsonNode? value)
    {
        var isAsset = field.Reference is null || field.Reference.Kind == ReferenceKind.Asset;
        if (value is null)
        {
            AppendZeroGuid();
            if (isAsset)
            {
                AppendI64(0);
            }
            return true;
        }
        if (value is not JsonObject reference)
        {
            return false;
        }
        if (isAsset)
        {
            if (!TryGetInteger(reference["fileID"], out var fileId) || !AppendGuidText(reference["guid"]))
            {
                return false;
            }
            AppendI64(fileId);
            return true;
        }
        return AppendGuidText(reference["entity"]);
    }

    private bool AppendCurve(JsonNode? value)
    {
        if (value is not JsonObject curve || curve["keys"] is not JsonArray keys)
        {
            return false;
        }
        AppendU32((uint)keys.Count);
        foreach (var key in keys)
        {
            if (key is not JsonObject keyObject)
            {
                return false;
            }
            foreach (var name in (ReadOnlySpan<string>)["time", "value", "inSlope", "outSlope"])
            {
                if (keyObject[name] is null && !keyObject.ContainsKey(name))
                {
                    return false;
                }
                if (!AppendOneFloat(keyObject[name]))
                {
                    return false;
                }
            }
        }
        foreach (var name in (ReadOnlySpan<string>)["preInfinity", "postInfinity"])
        {
            if (!TryGetInteger(curve[name], out var infinity))
            {
                return false;
            }
            AppendI32(unchecked((int)infinity));
        }
        return true;
    }
}
