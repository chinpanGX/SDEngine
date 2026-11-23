using System.Globalization;
using System.IO.Compression;
using System.Text.Json;

namespace SDEngine.Editor.UiTests;

/// <summary>
/// 2 枚の PNG の平均絶対誤差と最大誤差を、<c>Runtime/Core/ImageCompare.h</c> の <c>CompareImages</c> と同じ定義で求め
/// （全画素の全チャンネル（A を含む）の差の平均と最大。255 で割った 0〜1 の値）、<c>Tests/tolerances.json</c> の
/// 画像テストの行（<c>image_test.*</c>。D-TST-04）で判定する（FR-EDT-15）。
/// 読めるのは、8 ビット、インターレースなしの RGB（A は 255 とする）と RGBA の PNG（ランタイムの <c>CaptureFrame</c> が書く形）。
/// </summary>
internal static class PngDiff
{
    /// <summary>誤差。0〜1 の値（255 で割った値）。</summary>
    public readonly record struct Result(double MeanAbsoluteError, double MaxError, int Width, int Height)
    {
        public string Describe(Tolerance tolerance)
        {
            return string.Create(
                CultureInfo.InvariantCulture,
                $"mean={MeanAbsoluteError * 255:F4}/255 (<= {tolerance.MeanAbsoluteError * 255:F4}), max={MaxError * 255:F4}/255 (<= {tolerance.MaxError * 255:F4}), size={Width}x{Height}");
        }
    }

    /// <summary>許容値（0〜1。<c>tolerances.json</c> の 1/255 の値を 255 で割ったもの）。</summary>
    public readonly record struct Tolerance(double MeanAbsoluteError, double MaxError);

    /// <summary>復号した画像。RGBA8 の並び。</summary>
    public sealed record Image(int Width, int Height, byte[] Rgba);

    /// <summary>2 枚を比べる。大きさが違うときは <see cref="InvalidDataException"/>。</summary>
    public static Result Compare(string pathA, string pathB)
    {
        return Compare(Decode(pathA), Decode(pathB));
    }

    public static Result Compare(Image a, Image b)
    {
        if (a.Width != b.Width || a.Height != b.Height)
        {
            throw new InvalidDataException($"画像の大きさが違う: {a.Width}x{a.Height} と {b.Width}x{b.Height}");
        }
        long sum = 0;
        var max = 0;
        for (var i = 0; i < a.Rgba.Length; i++)
        {
            var difference = Math.Abs(a.Rgba[i] - b.Rgba[i]);
            sum += difference;
            max = Math.Max(max, difference);
        }
        var count = (double)a.Rgba.Length;
        return new Result(sum / count / 255.0, max / 255.0, a.Width, a.Height);
    }

    /// <summary>画像テストの許容値（<c>image_test.mean_absolute_error</c> と <c>image_test.max_error</c>）を、<c>Tests/tolerances.json</c> から読む。</summary>
    public static Tolerance LoadImageTestTolerance()
    {
        using var document = JsonDocument.Parse(File.ReadAllText(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "tolerances.json")));
        var root = document.RootElement;
        return new Tolerance(
            root.GetProperty("image_test.mean_absolute_error").GetProperty("value").GetDouble() / 255.0,
            root.GetProperty("image_test.max_error").GetProperty("value").GetDouble() / 255.0);
    }

    public static bool IsWithin(Result result, Tolerance tolerance)
    {
        return result.MeanAbsoluteError <= tolerance.MeanAbsoluteError && result.MaxError <= tolerance.MaxError;
    }

    public static Image Decode(string path)
    {
        var bytes = File.ReadAllBytes(path);
        ReadOnlySpan<byte> signature = [0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A];
        if (bytes.Length < signature.Length || !bytes.AsSpan(0, signature.Length).SequenceEqual(signature))
        {
            throw new InvalidDataException($"PNG ではない: {path}");
        }

        int width = 0, height = 0, colorType = -1;
        using var compressed = new MemoryStream();
        var offset = signature.Length;
        while (offset + 8 <= bytes.Length)
        {
            var length = ReadInt32(bytes, offset);
            var type = System.Text.Encoding.ASCII.GetString(bytes, offset + 4, 4);
            var data = offset + 8;
            if (type == "IHDR")
            {
                width = ReadInt32(bytes, data);
                height = ReadInt32(bytes, data + 4);
                var bitDepth = bytes[data + 8];
                colorType = bytes[data + 9];
                var interlace = bytes[data + 12];
                if (bitDepth != 8 || interlace != 0 || (colorType != 2 && colorType != 6))
                {
                    throw new NotSupportedException($"この PNG の形は読めない（8 ビットの RGB か RGBA、インターレースなしだけ）: {path}");
                }
            }
            else if (type == "IDAT")
            {
                compressed.Write(bytes, data, length);
            }
            else if (type == "IEND")
            {
                break;
            }
            offset = data + length + 4;
        }
        if (colorType < 0)
        {
            throw new InvalidDataException($"IHDR が無い: {path}");
        }

        var channels = colorType == 6 ? 4 : 3;
        var stride = width * channels;
        var raw = new byte[(stride + 1) * height];
        compressed.Position = 0;
        using (var inflate = new ZLibStream(compressed, CompressionMode.Decompress))
        {
            inflate.ReadExactly(raw);
        }

        var pixels = new byte[stride * height];
        for (var y = 0; y < height; y++)
        {
            var filter = raw[y * (stride + 1)];
            var source = y * (stride + 1) + 1;
            var row = y * stride;
            for (var x = 0; x < stride; x++)
            {
                int left = x >= channels ? pixels[row + x - channels] : 0;
                int up = y > 0 ? pixels[row - stride + x] : 0;
                int upLeft = y > 0 && x >= channels ? pixels[row - stride + x - channels] : 0;
                var predicted = filter switch
                {
                    0 => 0,
                    1 => left,
                    2 => up,
                    3 => (left + up) / 2,
                    4 => Paeth(left, up, upLeft),
                    _ => throw new InvalidDataException($"PNG のフィルタが正しくない: {filter}"),
                };
                pixels[row + x] = (byte)(raw[source + x] + predicted);
            }
        }

        var rgba = new byte[width * height * 4];
        for (var i = 0; i < width * height; i++)
        {
            rgba[i * 4] = pixels[i * channels];
            rgba[i * 4 + 1] = pixels[i * channels + 1];
            rgba[i * 4 + 2] = pixels[i * channels + 2];
            rgba[i * 4 + 3] = channels == 4 ? pixels[i * channels + 3] : (byte)255;
        }
        return new Image(width, height, rgba);
    }

    private static int Paeth(int a, int b, int c)
    {
        var p = a + b - c;
        var pa = Math.Abs(p - a);
        var pb = Math.Abs(p - b);
        var pc = Math.Abs(p - c);
        if (pa <= pb && pa <= pc)
        {
            return a;
        }
        return pb <= pc ? b : c;
    }

    private static int ReadInt32(byte[] bytes, int offset)
    {
        return (bytes[offset] << 24) | (bytes[offset + 1] << 16) | (bytes[offset + 2] << 8) | bytes[offset + 3];
    }
}
