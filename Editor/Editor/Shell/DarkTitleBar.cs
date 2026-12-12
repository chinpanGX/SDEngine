using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media;

namespace SDEngine.Editor.Shell;

/// <summary>DWM に設定した 3 つの属性の結果と、渡した色（COLORREF）。HRESULT は 0 が成功。</summary>
public readonly record struct DarkTitleBarResult(
    int DarkModeHr, int CaptionColorHr, int TextColorHr, uint CaptionColorRef, uint TextColorRef)
{
    public bool Succeeded => DarkModeHr == 0 && CaptionColorHr == 0 && TextColorHr == 0;
}

/// <summary>ウィンドウのタイトルバーを暗い表示にし、見出しの色と文字の色を DWM に渡す。</summary>
public static class DarkTitleBar
{
    private const int UseImmersiveDarkMode = 20;
    private const int CaptionColor = 35;
    private const int TextColor = 36;

    /// <summary>ハンドルができたあと（OnSourceInitialized 以降）に呼ぶ。失敗は例外にせず、HRESULT で返す。</summary>
    public static DarkTitleBarResult Apply(Window window, Color caption, Color text)
    {
        var handle = new WindowInteropHelper(window).Handle;
        var dark = 1;
        var captionRef = ToColorRef(caption);
        var textRef = ToColorRef(text);
        var darkHr = DwmSetWindowAttribute(handle, UseImmersiveDarkMode, ref dark, sizeof(int));
        var captionHr = DwmSetWindowAttribute(handle, CaptionColor, ref captionRef, sizeof(uint));
        var textHr = DwmSetWindowAttribute(handle, TextColor, ref textRef, sizeof(uint));
        return new DarkTitleBarResult(darkHr, captionHr, textHr, captionRef, textRef);
    }

    // COLORREF は 0x00BBGGRR。
    private static uint ToColorRef(Color color) => (uint)(color.R | (color.G << 8) | (color.B << 16));

    [DllImport("dwmapi.dll")]
    private static extern int DwmSetWindowAttribute(IntPtr window, int attribute, ref int value, int size);

    [DllImport("dwmapi.dll")]
    private static extern int DwmSetWindowAttribute(IntPtr window, int attribute, ref uint value, int size);
}
