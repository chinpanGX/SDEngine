using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests.Assets;

// 会社名、製品名、版の読み書き。C++ の ProjectSettingsFileTests と同じ見本（Tests/Data/ProjectSettings/known.asset）を使う。
public sealed class ProjectSettingsAssetTests
{
    private static ProjectSettings ReadBody(string body)
    {
        return ProjectSettingsSerializer.Read("--- !u!129 &1\nPlayerSettings:\n" + body).Settings;
    }

    [Theory]
    [InlineData("会社", "ゲーム", "1.2.3")]
    [InlineData(" 前後: 空白 #1 ", "\"引用\\符\"", "2.0 beta")]
    [InlineData("null", "true", "1.0")]
    public void WriteThenRead_IsIdentical(string company, string product, string version)
    {
        var settings = new ProjectSettings { CompanyName = company, ProductName = product, Version = version };

        var first = ProjectSettingsSerializer.Write(new ProjectSettingsDocument(settings: settings));
        var read = ProjectSettingsSerializer.Read(first);

        Assert.Equal(settings, read.Settings);
        Assert.Equal(first, ProjectSettingsSerializer.Write(read));
    }

    [Fact]
    public void ReadsTheSharedSample()
    {
        var text = RepoFile.Read(Path.Combine("Tests", "Data", "ProjectSettings", "known.asset"));

        var document = ProjectSettingsSerializer.Read(text);

        Assert.Equal(new ProjectSettings { CompanyName = " 確認: 会社 #1 ", ProductName = "プレイヤー確認", Version = "1.2.3" }, document.Settings);
        Assert.Equal(text, ProjectSettingsSerializer.Write(document));
    }

    [Fact]
    public void EmptyProductName_IsKept()
    {
        const string Text = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!129 &1\nPlayerSettings:\n  m_ObjectHideFlags: 0\n"
            + "  companyName: Studio\n  productName: \"\"\n  bundleVersion: 1.0.0\n";

        var document = ProjectSettingsSerializer.Read(Text);

        Assert.Equal("Studio", document.Settings.CompanyName);
        Assert.Empty(document.Settings.ProductName);
        Assert.Equal(Text, ProjectSettingsSerializer.Write(document));
        Assert.Equal("MyGame", document.Settings.ResolveProductName("C:/Work/MyGame"));
        Assert.Equal("MyGame", document.Settings.ResolveProductName("C:/Work/MyGame/"));
    }

    [Fact]
    public void MissingAndEmptyItems_UseTheDefaults()
    {
        Assert.Equal(ProjectSettings.Default, ReadBody("  m_ObjectHideFlags: 0\n"));
        Assert.Equal(ProjectSettings.Default with { ProductName = "Game" }, ReadBody("  companyName:\n  productName: Game\n  bundleVersion: \"\"\n"));
    }

    [Theory]
    [InlineData("PhysicsManager:\n  companyName: A\n", "PlayerSettings")]
    [InlineData("PlayerSettings:\n  companyName: {a: 1}\n", "companyName")]
    [InlineData("PlayerSettings:\n  productName: [a]\n", "productName")]
    public void WrongShape_Throws(string body, string expected)
    {
        var exception = Assert.Throws<ProjectSettingsException>(() => ProjectSettingsSerializer.Read("--- !u!129 &1\n" + body));
        Assert.Contains(expected, exception.Message);
    }
}
