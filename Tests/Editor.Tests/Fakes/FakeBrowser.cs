using SDEngine.Editor.Core.Platform;

namespace SDEngine.Editor.Tests;

/// <summary>開いた URL を覚えるだけの <see cref="IExternalBrowser"/>。</summary>
internal sealed class FakeBrowser : IExternalBrowser
{
    public List<Uri> OpenedUrls { get; } = [];

    public void Open(Uri url) => OpenedUrls.Add(url);
}
