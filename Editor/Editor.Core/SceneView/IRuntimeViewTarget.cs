namespace SDEngine.Editor.Core.SceneView;

/// <summary>
/// ランタイムのビューの入れ物（WPF の <c>HwndHost</c>。<c>RuntimeViewHost</c>）からの知らせの受け手。
/// Scene View と Game View の ViewModel が実装する（FR-GV-01）。
/// </summary>
public interface IRuntimeViewTarget
{
    /// <summary>入れ物（子ウィンドウ）ができた。大きさは DIP。</summary>
    void OnHostReady(long hwnd, double widthDip, double heightDip, int dpi);

    /// <summary>入れ物が無くなった。</summary>
    void OnHostDestroyed();

    /// <summary>入れ物の大きさ（DIP）が変わった。</summary>
    void OnSizeChanged(double widthDip, double heightDip);

    /// <summary>入れ物の DPI が変わった。</summary>
    void OnDpiChanged(int dpi);

    /// <summary>残してある最新の大きさを送る。</summary>
    /// <returns>送ったら true。</returns>
    bool FlushPendingResize();
}
