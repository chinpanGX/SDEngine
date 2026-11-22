namespace SDEngine.Editor.Core.Platform;

/// <summary>
/// 既定のブラウザで URL を開く窓口（ヘルプ（?）が使う。FR-INS-02）。
/// 実体は Editor（WPF）の <c>ShellBrowser</c>。テストでは、開いた URL を覚えるだけの偽物に替える。
/// </summary>
public interface IExternalBrowser
{
    void Open(Uri url);
}
