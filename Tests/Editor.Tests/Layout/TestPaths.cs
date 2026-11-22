namespace SDEngine.Editor.Tests.Layout;

/// <summary>レイアウトのテストが読むファイルの場所。</summary>
internal static class TestPaths
{
    /// <summary>Editor が出力にコピーする既定レイアウト。Editor.Tests.csproj が同じファイルを出力にコピーする。</summary>
    public static string DefaultLayoutXml { get; } = Path.Combine(AppContext.BaseDirectory, "Layout", "DefaultLayout.xml");
}
