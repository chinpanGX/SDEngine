using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Connection;

/// <summary>
/// 本番のハッシュの出どころ。<c>protocolHash</c> は生成した <see cref="ProtocolInfo"/>（エディタが読んだ protocol.json の値）、
/// <c>schemaHash</c> は <c>schema.json</c> を読み直して求める。
/// 既定の場所は、ビルドで出力フォルダにコピーされる <c>schema.json</c>（Editor.Core.csproj）。
/// </summary>
public sealed class FileHandshakeHashSource(string? schemaJsonPath = null) : IHandshakeHashSource
{
    private readonly string _schemaJsonPath = schemaJsonPath ?? Path.Combine(AppContext.BaseDirectory, "schema.json");

    public string ProtocolHash => ProtocolInfo.ProtocolHash;

    public string ReadSchemaHash() => SchemaDocument.Parse(File.ReadAllText(_schemaJsonPath)).SchemaHash;
}
