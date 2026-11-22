using System.Buffers.Binary;
using System.Text;
using SDEngine.Editor.Core.Protocol;
using Xunit;

namespace SDEngine.Editor.Tests.Protocol;

public class FrameCodecTests
{
    private static byte[] HeaderOnly(uint length)
    {
        var bytes = new byte[4];
        BinaryPrimitives.WriteUInt32LittleEndian(bytes, length);
        return bytes;
    }

    [Fact]
    public void Feed_FrameDeliveredOneByteAtATime_DecodesOnceComplete()
    {
        var bytes = FrameWriter.Encode("""{"kind":"evt","type":"Bye","body":{}}""");
        var reader = new FrameReader();
        var frames = 0;
        foreach (var value in bytes)
        {
            frames += reader.Feed([value]).Count;
        }
        Assert.Equal(1, frames);
    }

    [Fact]
    public void Encode_WritesLittleEndianLengthAndUtf8Body()
    {
        const string json = """{"a":"日本語"}""";
        var bytes = FrameWriter.Encode(json);
        var body = Encoding.UTF8.GetBytes(json);
        Assert.Equal((uint)body.Length, BinaryPrimitives.ReadUInt32LittleEndian(bytes));
        Assert.Equal(body, bytes[4..]);
    }

    [Fact]
    public void Feed_SeveralFramesInOneReceive_ReturnsAllInOrderAndKeepsThePartialOne()
    {
        var first = FrameWriter.Encode("""{"n":1}""");
        var second = FrameWriter.Encode("""{"n":2}""");
        var third = FrameWriter.Encode("""{"n":3}""");
        var reader = new FrameReader();

        var frames = reader.Feed([.. first, .. second, .. third[..5]]);
        Assert.Equal(["""{"n":1}""", """{"n":2}"""], frames);
        Assert.Equal(["""{"n":3}"""], reader.Feed(third[5..]));
    }

    [Fact]
    public void Feed_ZeroLength_Throws()
    {
        var exception = Assert.Throws<FrameException>(() => new FrameReader().Feed(HeaderOnly(0)));
        Assert.Equal(FrameError.ZeroLength, exception.Error);
    }

    [Fact]
    public void Feed_OverTheLimit_Throws_ButExactlyTheLimitWaitsForTheBody()
    {
        var exception = Assert.Throws<FrameException>(
            () => new FrameReader().Feed(HeaderOnly(FrameWriter.MaxBodyBytes + 1)));
        Assert.Equal(FrameError.TooLarge, exception.Error);

        Assert.Empty(new FrameReader().Feed(HeaderOnly(FrameWriter.MaxBodyBytes)));
    }

    [Fact]
    public void Feed_BodyWithBom_Throws()
    {
        byte[] bytes = [.. HeaderOnly(5), 0xEF, 0xBB, 0xBF, (byte)'{', (byte)'}'];
        var exception = Assert.Throws<FrameException>(() => new FrameReader().Feed(bytes));
        Assert.Equal(FrameError.BomPresent, exception.Error);
    }

    [Fact]
    public void Feed_AfterAnError_KeepsThrowingTheSameError()
    {
        var reader = new FrameReader();
        Assert.Throws<FrameException>(() => reader.Feed(HeaderOnly(0)));
        var exception = Assert.Throws<FrameException>(() => reader.Feed(FrameWriter.Encode("{}")));
        Assert.Equal(FrameError.ZeroLength, exception.Error);
    }

    [Fact]
    public void Feed_InvalidUtf8_Throws()
    {
        byte[] bytes = [.. HeaderOnly(2), 0xC3, 0x28];
        Assert.Throws<ProtocolException>(() => new FrameReader().Feed(bytes));
    }
}
