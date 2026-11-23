using System.Security.Cryptography;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// エディタが自分で書いたファイルの控え（FR-PRJ-03「エディタが自分で書いたファイルの変更は無視する」）。
/// 書いた直後の内容の指紋を持ち、変更の通知が来たときに、いまの内容が同じなら「自分の書き込み」と判断する。
/// 時間で決めると、書き込みと通知の遅れで取りこぼすので、内容で決める。外部が別の内容に書き換えれば、指紋が合わず、外部の変更になる。
/// UI スレッドだけで使う。
/// </summary>
public sealed class OwnWriteLedger
{
    private readonly Dictionary<string, byte[]> _hashByPath = new(StringComparer.OrdinalIgnoreCase);

    /// <summary>書いたばかりのファイルを控える。読めないときは何もしない。</summary>
    public void Record(string fullPath)
    {
        var hash = TryHash(fullPath);
        if (hash is not null)
        {
            _hashByPath[Path.GetFullPath(fullPath)] = hash;
        }
    }

    /// <summary>いまのファイルの内容が、控えた内容と同じか。ファイルが無い、読めない、控えが無いときは偽。</summary>
    public bool IsOwnWrite(string fullPath)
    {
        return _hashByPath.TryGetValue(Path.GetFullPath(fullPath), out var recorded)
            && TryHash(fullPath) is { } current
            && recorded.AsSpan().SequenceEqual(current);
    }

    /// <summary>消えたファイルの控えを捨てる。</summary>
    public void Forget(string fullPath)
    {
        _hashByPath.Remove(Path.GetFullPath(fullPath));
    }

    private static byte[]? TryHash(string fullPath)
    {
        try
        {
            using var stream = new FileStream(fullPath, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            return SHA256.HashData(stream);
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            return null;
        }
    }
}
