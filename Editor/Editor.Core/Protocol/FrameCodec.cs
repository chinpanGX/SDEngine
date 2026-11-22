using System.Buffers.Binary;
using System.Text;

namespace SDEngine.Editor.Core.Protocol;

public enum FrameError
{
    ZeroLength,
    TooLarge,
    BomPresent,
}

/// <summary>フレームかメッセージの形が壊れている。呼び出し側は接続を閉じる。</summary>
public class ProtocolException(string message, Exception? inner = null) : Exception(message, inner);

public sealed class FrameException(FrameError error) : ProtocolException($"フレームの形が壊れている: {error}")
{
    public FrameError Error { get; } = error;
}

/// <summary>
/// フレーム = uint32（リトルエンディアン）の本文のバイト数 N + UTF-8（BOM なし）の JSON（N-21-01）。
/// C++ の FrameWriter / FrameReader と同じ形式。
/// </summary>
public static class FrameWriter
{
    public const int MaxBodyBytes = 16 * 1024 * 1024;
    public const int HeaderBytes = 4;

    /// <exception cref="ArgumentException">本文が空、または上限を超えるとき（呼び出し側のバグ）。</exception>
    public static byte[] Encode(string json)
    {
        var body = new UTF8Encoding(false).GetBytes(json);
        if (body.Length is 0 or > MaxBodyBytes)
        {
            throw new ArgumentException("フレームの本文の大きさが 1 バイト以上、上限以下でない", nameof(json));
        }
        var frame = new byte[HeaderBytes + body.Length];
        BinaryPrimitives.WriteUInt32LittleEndian(frame, (uint)body.Length);
        body.CopyTo(frame, HeaderBytes);
        return frame;
    }
}

public sealed class FrameReader
{
    private static readonly UTF8Encoding s_utf8 = new(false, true);

    private readonly List<byte> _buffer = [];
    private FrameError? _error;

    /// <summary>
    /// 届いた分だけ受け、そろったフレームの本文を順に返す。1 回の受信で全部届く前提にしない。
    /// 一度エラーになったら、以後も同じエラーを投げる（接続は閉じる）。
    /// </summary>
    /// <exception cref="FrameException">0 バイト、上限超え、BOM 付きの本文。</exception>
    public IReadOnlyList<string> Feed(ReadOnlySpan<byte> bytes)
    {
        if (_error is { } failed)
        {
            throw new FrameException(failed);
        }
        _buffer.AddRange(bytes.ToArray());

        var frames = new List<string>();
        var consumed = 0;
        while (_buffer.Count - consumed >= FrameWriter.HeaderBytes)
        {
            var length = (uint)_buffer[consumed] | ((uint)_buffer[consumed + 1] << 8) |
                ((uint)_buffer[consumed + 2] << 16) | ((uint)_buffer[consumed + 3] << 24);
            if (length == 0)
            {
                throw Fail(FrameError.ZeroLength);
            }
            if (length > FrameWriter.MaxBodyBytes)
            {
                throw Fail(FrameError.TooLarge);
            }
            if (_buffer.Count - consumed < FrameWriter.HeaderBytes + (long)length)
            {
                break;
            }
            var body = _buffer.GetRange(consumed + FrameWriter.HeaderBytes, (int)length).ToArray();
            if (body.Length >= 3 && body[0] == 0xEF && body[1] == 0xBB && body[2] == 0xBF)
            {
                throw Fail(FrameError.BomPresent);
            }
            try
            {
                frames.Add(s_utf8.GetString(body));
            }
            catch (DecoderFallbackException exception)
            {
                throw new ProtocolException("フレームの本文が UTF-8 として読めない", exception);
            }
            consumed += FrameWriter.HeaderBytes + (int)length;
        }
        _buffer.RemoveRange(0, consumed);
        return frames;
    }

    private FrameException Fail(FrameError error)
    {
        _error = error;
        return new FrameException(error);
    }
}
