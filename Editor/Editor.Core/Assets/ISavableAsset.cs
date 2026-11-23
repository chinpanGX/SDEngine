namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 保存の操作（Ctrl+S）でファイルに書く、メモリ上のアセット（Volume Profile など）。
/// 編集はメモリ上に入れ、未保存のあいだは <see cref="IsDirty"/> が真になる（13_Volume §3.2、25_Inspector 3.4 節）。
/// </summary>
public interface ISavableAsset
{
    /// <summary>画面に出す名前（未保存マークの * は付けない）。</summary>
    string Name { get; }

    /// <summary>ファイルより新しい編集がある。</summary>
    bool IsDirty { get; }

    /// <summary><see cref="IsDirty"/> が変わったとき。</summary>
    event EventHandler? DirtyChanged;

    /// <summary>ファイルに書き、<see cref="IsDirty"/> を偽にする。</summary>
    void Save();
}
