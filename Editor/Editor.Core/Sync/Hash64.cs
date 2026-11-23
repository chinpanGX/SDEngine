using System.Text;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// C++ の SDEngine::Hash64、Mix64（Core/Hash64.h）と同じ手順の C# 版。
/// FNV-1a 64 を 1 バイトずつ回し、最後に Mix64（splitmix64 の終端）を掛ける。
/// 共有のテスト用データ（Tests/Data/Protocol/hash64_vectors.json）で結果の一致を確かめる。
/// </summary>
public static class Hash64
{
    private const ulong FnvOffsetBasis = 0xcbf29ce484222325UL;
    private const ulong FnvPrime = 0x100000001b3UL;

    public static ulong Mix64(ulong value)
    {
        value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9UL;
        value = (value ^ (value >> 27)) * 0x94d049bb133111ebUL;
        return value ^ (value >> 31);
    }

    public static ulong Compute(ReadOnlySpan<byte> bytes)
    {
        var hash = FnvOffsetBasis;
        foreach (var value in bytes)
        {
            hash ^= value;
            hash *= FnvPrime;
        }
        return Mix64(hash);
    }

    public static ulong Compute(string text)
    {
        return Compute(Encoding.UTF8.GetBytes(text));
    }

    /// <summary>小文字の 16 進数 16 桁。</summary>
    public static string Format(ulong hash)
    {
        return hash.ToString("x16", System.Globalization.CultureInfo.InvariantCulture);
    }
}
