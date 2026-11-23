using System.IO.Compression;
using Xunit;

namespace SDEngine.Editor.UiTests;

// PngDiff の定義が、C++ の CompareImages（Tests/Runtime.Tests/Core/ImageCompareTests.cpp）と同じ値になることの確かめ（FR-EDT-15）。
// デスクトップも GPU も要らない。
public sealed class PngDiffTests : IDisposable
{
    private readonly string _folder = Path.Combine(Path.GetTempPath(), "sdengine-pngdiff-" + System.Guid.NewGuid().ToString("N"));

    public PngDiffTests()
    {
        Directory.CreateDirectory(_folder);
    }

    public void Dispose()
    {
        Directory.Delete(_folder, recursive: true);
    }

    [Fact]
    public void IdenticalImages_HaveZeroError()
    {
        var a = WritePng("a.png", 16, 16, 128);
        var result = PngDiff.Compare(a, a);

        Assert.Equal(0.0, result.MeanAbsoluteError);
        Assert.Equal(0.0, result.MaxError);
    }

    [Fact]
    public void OnePixelOffBy10_GivesTheSameValuesAsTheCppCompareImagesTest()
    {
        // ImageCompareTests.cpp の "one pixel off by 10": 最大誤差 10/255、平均は 10/255/(16*16*4)。
        var a = WritePng("a.png", 16, 16, 128);
        var b = WritePng("b.png", 16, 16, 128, firstByte: 138);

        var result = PngDiff.Compare(a, b);

        Assert.Equal(10.0 / 255.0, result.MaxError, 12);
        Assert.Equal(10.0 / 255.0 / (16 * 16 * 4), result.MeanAbsoluteError, 12);
    }

    [Fact]
    public void Tolerance_ComesFromTolerancesJson_AndJudgesTheResult()
    {
        var tolerance = PngDiff.LoadImageTestTolerance();
        Assert.Equal(1.0 / 255.0, tolerance.MeanAbsoluteError, 12);
        Assert.Equal(8.0 / 255.0, tolerance.MaxError, 12);

        var a = WritePng("a.png", 16, 16, 128);
        var near = WritePng("near.png", 16, 16, 128, firstByte: 136);
        var far = WritePng("far.png", 16, 16, 128, firstByte: 137);

        Assert.True(PngDiff.IsWithin(PngDiff.Compare(a, near), tolerance));
        Assert.False(PngDiff.IsWithin(PngDiff.Compare(a, far), tolerance));
    }

    [Fact]
    public void DifferentSizes_AreRejected()
    {
        var a = WritePng("a.png", 16, 16, 128);
        var b = WritePng("b.png", 8, 8, 128);

        Assert.Throws<InvalidDataException>(() => PngDiff.Compare(a, b));
    }

    // 単色の RGBA8 の PNG を書く（フィルタ 0）。firstByte が 0 以上なら、最初の 1 バイトだけその値にする。
    private string WritePng(string name, int width, int height, byte value, int firstByte = -1)
    {
        var raw = new byte[(width * 4 + 1) * height];
        for (var y = 0; y < height; y++)
        {
            for (var x = 0; x < width * 4; x++)
            {
                raw[y * (width * 4 + 1) + 1 + x] = value;
            }
        }
        if (firstByte >= 0)
        {
            raw[1] = (byte)firstByte;
        }
        using var compressed = new MemoryStream();
        using (var deflate = new ZLibStream(compressed, CompressionLevel.Fastest, leaveOpen: true))
        {
            deflate.Write(raw);
        }

        var header = new byte[13];
        WriteInt32(header, 0, width);
        WriteInt32(header, 4, height);
        header[8] = 8;
        header[9] = 6;
        var path = Path.Combine(_folder, name);
        using var file = File.Create(path);
        file.Write([0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A]);
        WriteChunk(file, "IHDR", header);
        WriteChunk(file, "IDAT", compressed.ToArray());
        WriteChunk(file, "IEND", []);
        return path;
    }

    private static void WriteChunk(Stream stream, string type, byte[] data)
    {
        var length = new byte[4];
        WriteInt32(length, 0, data.Length);
        stream.Write(length);
        var typeBytes = System.Text.Encoding.ASCII.GetBytes(type);
        stream.Write(typeBytes);
        stream.Write(data);
        var crc = Crc32(typeBytes, data);
        var crcBytes = new byte[4];
        WriteInt32(crcBytes, 0, unchecked((int)crc));
        stream.Write(crcBytes);
    }

    private static void WriteInt32(byte[] bytes, int offset, int value)
    {
        bytes[offset] = (byte)(value >> 24);
        bytes[offset + 1] = (byte)(value >> 16);
        bytes[offset + 2] = (byte)(value >> 8);
        bytes[offset + 3] = (byte)value;
    }

    private static uint Crc32(byte[] type, byte[] data)
    {
        var crc = 0xFFFFFFFFu;
        foreach (var part in new[] { type, data })
        {
            foreach (var b in part)
            {
                crc ^= b;
                for (var bit = 0; bit < 8; bit++)
                {
                    crc = (crc & 1) != 0 ? (crc >> 1) ^ 0xEDB88320u : crc >> 1;
                }
            }
        }
        return ~crc;
    }
}
