using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Connection;

/// <summary>接続の最初の <c>Hello</c> を照合した結果。</summary>
public enum HandshakeResult
{
    Accepted,
    ProtocolMismatch,
    SchemaMismatch,
    BadSession,
}

/// <summary>エディタ側のハッシュの出どころ。テストでは差し替える。</summary>
public interface IHandshakeHashSource
{
    /// <summary>エディタが読んだ <c>protocol.json</c> の <c>protocolHash</c>。</summary>
    string ProtocolHash { get; }

    /// <summary><c>schema.json</c> を読み直して、<c>schemaHash</c> を返す。</summary>
    string ReadSchemaHash();
}

/// <summary>
/// <c>Hello</c> の版と型情報のハッシュを、エディタのものと比べる（FR-EDT-16。X-20）。
/// 完全に一致したときだけ受ける。小さい版の差も許さず、交渉もしない。<c>build</c> は表示だけで、比べない。
/// </summary>
public sealed class HandshakeValidator
{
    private readonly IHandshakeHashSource _source;
    private readonly string _expectedSession;
    private string _schemaHash;

    public HandshakeValidator(IHandshakeHashSource source, string expectedSession)
    {
        _source = source;
        _expectedSession = expectedSession;
        _schemaHash = source.ReadSchemaHash();
    }

    public HandshakeResult Validate(Hello hello)
    {
        if (hello.ProtocolHash != _source.ProtocolHash)
        {
            return HandshakeResult.ProtocolMismatch;
        }
        if (hello.Session != _expectedSession)
        {
            return HandshakeResult.BadSession;
        }
        if (hello.SchemaHash == _schemaHash)
        {
            return HandshakeResult.Accepted;
        }
        // ランタイムを作り直したあとかもしれないので、schema.json を読み直して、もう一度比べる（21 3.4 節「型情報」）。
        _schemaHash = _source.ReadSchemaHash();
        return hello.SchemaHash == _schemaHash ? HandshakeResult.Accepted : HandshakeResult.SchemaMismatch;
    }

    public static HelloRejectCode ToRejectCode(HandshakeResult result)
    {
        return result switch
        {
            HandshakeResult.ProtocolMismatch => HelloRejectCode.ProtocolMismatch,
            HandshakeResult.SchemaMismatch => HelloRejectCode.SchemaMismatch,
            HandshakeResult.BadSession => HelloRejectCode.BadSession,
            _ => throw new ArgumentOutOfRangeException(nameof(result), result, "受けた接続に断りの code は無い"),
        };
    }

    /// <summary>利用者に見せる説明（S-15）。</summary>
    public static string Describe(HandshakeResult result)
    {
        return result switch
        {
            HandshakeResult.ProtocolMismatch or HandshakeResult.SchemaMismatch
                => "Runtime version mismatch. Rebuild Runtime.",
            HandshakeResult.BadSession => "Runtime session mismatch. Restart Runtime from the Editor.",
            _ => throw new ArgumentOutOfRangeException(nameof(result), result, "受けた接続に断りの説明は無い"),
        };
    }

    /// <summary>断る結果から、ランタイムに送る <c>HelloReject</c> を作る。</summary>
    public static HelloReject ToHelloReject(HandshakeResult result)
    {
        return new HelloReject { Code = ToRejectCode(result), Message = Describe(result) };
    }
}
