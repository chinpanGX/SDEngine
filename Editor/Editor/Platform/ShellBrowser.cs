using System.Diagnostics;
using SDEngine.Editor.Core.Platform;

namespace SDEngine.Editor.Platform;

/// <summary>既定のブラウザで URL を開く（<see cref="Process.Start(ProcessStartInfo)"/>、<c>UseShellExecute = true</c>）。</summary>
public sealed class ShellBrowser : IExternalBrowser
{
    /// <exception cref="ArgumentException">http と https 以外の URL（シェルに任せるとファイルや実行ファイルも開いてしまうため）。</exception>
    public void Open(Uri url)
    {
        if (url.Scheme != Uri.UriSchemeHttp && url.Scheme != Uri.UriSchemeHttps)
        {
            throw new ArgumentException($"http と https 以外は開かない: {url}", nameof(url));
        }
        Process.Start(new ProcessStartInfo(url.AbsoluteUri) { UseShellExecute = true })?.Dispose();
    }
}
