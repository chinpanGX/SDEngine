namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// コンポーネントのヘルプ（?）が開く、Unity のマニュアルのページ（D-EDT-17 の (5)）。
/// 型の名前からページを引く表をエディタの中に持ち、型情報には足さない。
/// 表に無い型（Unity に無いコンポーネント、Volume のオーバーライドなど、マニュアルのページが無い型）は null で、(?) は無効にする（D-PH-15）。
/// </summary>
public static class UnityManualLink
{
    // 2026-11-23 に、<c>https://docs.unity3d.com/Manual/class-&lt;型名&gt;.html</c> が今のマニュアルで開けることを確かめた型だけを載せる。
    // Transform は、同じ形の URL が今のマニュアルでは開けなかった（404）ので載せない。ページが見つかれば足す。
    private static readonly HashSet<string> PageTypes = ["Light", "Camera", "MeshRenderer"];

    /// <summary>表に無い型は null。</summary>
    public static Uri? GetUrl(string componentType)
    {
        return PageTypes.Contains(componentType)
            ? new Uri($"https://docs.unity3d.com/Manual/class-{componentType}.html")
            : null;
    }
}
