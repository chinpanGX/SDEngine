namespace SDEngine.Editor.Tests.Layout;

/// <summary>レイアウトのテストが読むファイルの場所。</summary>
internal static class TestPaths
{
    /// <summary>Editor が出力にコピーする既定レイアウト。Editor.Tests.csproj が同じファイルを出力にコピーする。</summary>
    public static string DefaultLayoutXml { get; } = Path.Combine(AppContext.BaseDirectory, "Layout", "DefaultLayout.xml");

    /// <summary>
    /// Hierarchy の大きな階層（Sponza の primitive と VRM の node。FR-HIE-01）。共有のテスト用データ（D-TST-09）で、
    /// リポジトリの Tests/Data/Hierarchy/ にある。
    /// </summary>
    public static string LargeHierarchy { get; } = Path.Combine(RepoFile.Root, "Tests", "Data", "Hierarchy", "LargeHierarchy.scene");
}