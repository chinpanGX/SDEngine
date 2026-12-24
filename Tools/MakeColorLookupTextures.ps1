# Color Lookup のテスト用 LUT（1024x32 のストリップ。x = 青の段 * 32 + 赤、y = 緑）を作る。
# 外部ライブラリなしで PNG（RGB 8 ビット）を書く。
param([string]$OutputDirectory = (Join-Path $PSScriptRoot '..\Samples\Demo\Assets\VisualTests\Data\PostProcess'))
$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.IO.Compression;
public static class LutWriter
{
    public static void Write(string path, bool warm)
    {
        const int W = 1024, H = 32;
        var raw = new byte[H * (1 + W * 3)];
        int p = 0;
        for (int y = 0; y < H; y++)
        {
            raw[p++] = 0; // フィルタなし
            for (int x = 0; x < W; x++)
            {
                double r = (x % 32) / 31.0, g = y / 31.0, b = (x / 32) / 31.0;
                if (warm) { r = r * 1.1 + 0.04; b = b * 0.8; }
                raw[p++] = Q(r); raw[p++] = Q(g); raw[p++] = Q(b);
            }
        }
        var zipped = new MemoryStream();
        zipped.WriteByte(0x78); zipped.WriteByte(0x9C);
        using (var d = new DeflateStream(zipped, CompressionLevel.Optimal, true)) d.Write(raw, 0, raw.Length);
        uint a = 1, s = 0;
        foreach (byte v in raw) { a = (a + v) % 65521; s = (s + a) % 65521; }
        uint adler = (s << 16) | a;
        zipped.Write(new[] { (byte)(adler >> 24), (byte)(adler >> 16), (byte)(adler >> 8), (byte)adler }, 0, 4);
        using (var f = File.Create(path))
        {
            f.Write(new byte[] { 137, 80, 78, 71, 13, 10, 26, 10 }, 0, 8);
            var ihdr = new byte[13];
            Put(ihdr, 0, W); Put(ihdr, 4, H); ihdr[8] = 8; ihdr[9] = 2;
            Chunk(f, "IHDR", ihdr);
            Chunk(f, "IDAT", zipped.ToArray());
            Chunk(f, "IEND", new byte[0]);
        }
    }
    static byte Q(double v) { return (byte)Math.Round(Math.Min(1.0, Math.Max(0.0, v)) * 255.0); }
    static void Put(byte[] b, int o, uint v) { b[o] = (byte)(v >> 24); b[o + 1] = (byte)(v >> 16); b[o + 2] = (byte)(v >> 8); b[o + 3] = (byte)v; }
    static void Chunk(Stream f, string type, byte[] data)
    {
        var head = new byte[8];
        Put(head, 0, (uint)data.Length);
        for (int i = 0; i < 4; i++) head[4 + i] = (byte)type[i];
        f.Write(head, 0, 8); f.Write(data, 0, data.Length);
        uint crc = 0xFFFFFFFF;
        foreach (var part in new[] { new ArraySegment<byte>(head, 4, 4), new ArraySegment<byte>(data) })
            for (int i = 0; i < part.Count; i++)
            {
                crc ^= part.Array[part.Offset + i];
                for (int k = 0; k < 8; k++) crc = (crc & 1) != 0 ? (crc >> 1) ^ 0xEDB88320 : crc >> 1;
            }
        var tail = new byte[4]; Put(tail, 0, ~crc); f.Write(tail, 0, 4);
    }
}
'@
New-Item -ItemType Directory -Force $OutputDirectory | Out-Null
$dir = (Resolve-Path $OutputDirectory).Path
[LutWriter]::Write((Join-Path $dir 'lut_identity_32.png'), $false)
[LutWriter]::Write((Join-Path $dir 'lut_warm_32.png'), $true)
