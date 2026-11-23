using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// Profile のドキュメントの digest（21_通信と同期 3.4 節の digest、N-21-03）。C++ の ComputeVolumeProfileDigest
/// （RenderPipeline/Volume/VolumeProfileDigest.h）と同じ手順で、共有のテスト用データで一致を確かめる（X-17）。
/// 並び: 型情報にあるオーバーライドの数、そのあとオーバーライドごとに、型名 + 0x00、m_Active、型情報の順の各パラメータの
/// （override の 1 バイト + 値のバイト列）。型情報に無い型は、ランタイムが読まずに捨てるので含めない。
/// </summary>
public static class VolumeProfileDigest
{
    public const string Kind = "VolumeProfile";

    public static ulong Compute(VolumeProfileDocument document, SchemaDocument schema)
    {
        var bytes = new DigestBytes();
        var known = document.Components.Where(component => component.IsKnown).ToList();
        bytes.AppendU32((uint)known.Count);
        foreach (var component in known)
        {
            var componentSchema = schema.FindVolumeOverride(component.TypeName)!;
            bytes.AppendRaw(component.TypeName);
            bytes.AppendU8(0);
            bytes.AppendU8(component.Active ? (byte)1 : (byte)0);
            foreach (var field in componentSchema.Fields)
            {
                var parameter = component.Parameters.GetValueOrDefault(field.Name)
                    ?? VolumeProfileDocument.DefaultParameter(schema, field);
                bytes.AppendU8(parameter.OverrideState ? (byte)1 : (byte)0);
                // 前の形のパスの文字列は、GUID に直せず残ったもの。Runtime は registry なしで読むと無参照（null）にするので、同じく null として数える。
                var value = field.FieldType == "ref" && parameter.Value is JsonValue { } text && text.TryGetValue<string>(out _) ? null : parameter.Value;
                if (!bytes.AppendField(schema, field, value))
                {
                    bytes.AppendU8(0xFF);
                }
            }
        }
        return DigestBytes.HashDocument(Kind, bytes.ToArray());
    }
}
