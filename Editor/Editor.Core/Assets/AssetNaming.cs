namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 新しいアセットの名前の決め方（FR-PRJ-04 の決めたこと 6）。同じフォルダに同じ名前があれば、Unity と同じく名前の後ろに
/// 「 1」「 2」…と、使われていない一番小さい番号を足す。複製などほかの作成も、この関数を使う。
/// </summary>
public static class AssetNaming
{
    /// <summary>
    /// 使われていない名前（拡張子を除く）。比べるのは拡張子を含めたファイル名で、大文字と小文字を区別しない。
    /// 同じ名前のフォルダ（拡張子なし）とは重ならないので、拡張子が空のときはフォルダも見る。
    /// </summary>
    /// <param name="folder">フォルダの場所（絶対パス）。無いフォルダは、空として扱う。</param>
    /// <param name="baseName">元の名前（拡張子を除く）。</param>
    /// <param name="extension">拡張子（<c>.mat</c> のように先頭に点を付ける）。</param>
    public static string MakeUnique(string folder, string baseName, string extension)
    {
        var taken = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        if (Directory.Exists(folder))
        {
            foreach (var entry in Directory.EnumerateFileSystemEntries(folder))
            {
                taken.Add(Path.GetFileName(entry));
            }
        }
        return MakeUnique(baseName, extension, taken.Contains);
    }

    /// <summary>使われているかを調べる関数（ファイル名。拡張子を含む）で決める版。</summary>
    public static string MakeUnique(string baseName, string extension, Func<string, bool> exists)
    {
        var name = baseName;
        for (var number = 1; exists(name + extension); number++)
        {
            name = $"{baseName} {number}";
        }
        return name;
    }
}
