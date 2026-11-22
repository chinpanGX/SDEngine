using System.IO;
using System.Xml.Linq;
using AvalonDock;
using AvalonDock.Serializer.Xml;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Layout;
using SDEngine.Editor.UiTests;
using Xunit;

namespace SDEngine.Editor.Windows.Tests;

public class LayoutPersistenceTests
{
    [Theory]
    [InlineData(false, "パネルが欠落している")]
    [InlineData(true, "パネルが重複している")]
    public void IncorrectPanelCountWarnsAndRestoresDefault(bool duplicate, string reason)
    {
        using var settings = TempFolder.Create();
        var paths = EditorSettingsPaths.FromArgs(["--settings-dir", settings.Path]);
        var defaultXml = File.ReadAllText(LayoutPersistence.DefaultLayoutFile);
        var input = XDocument.Parse(defaultXml);
        var game = input.Descendants("LayoutDocument")
            .Single(panel => (string?)panel.Attribute("ContentId") == PanelIds.Game);
        if (duplicate)
        {
            game.AddAfterSelf(new XElement(game));
        }
        else
        {
            game.Remove();
        }
        input.Save(paths.LayoutFile);

        StaTest.Run(() =>
        {
            var warnings = new List<string>();
            var manager = new DockingManager();
            new LayoutPersistence(paths, warnings.Add).Load(manager);

            var warning = Assert.Single(warnings);
            Assert.Contains(reason, warning);
            Assert.Contains(PanelIds.Game, warning);
            using var saved = new StringWriter();
            new XmlLayoutSerializer(manager).Serialize(saved);
            Assert.Empty(LayoutComparer.Compare(
                LayoutXmlReader.Read(defaultXml), LayoutXmlReader.Read(saved.ToString()), 0.05));
        });
    }

    [Fact]
    public void FailedReplacementKeepsTheSavedLayoutAndCleansOnlyItsTemporaryFile()
    {
        using var settings = TempFolder.Create();
        var paths = EditorSettingsPaths.FromArgs(["--settings-dir", settings.Path]);
        var otherTemporary = paths.LayoutFile + ".tmp";
        File.WriteAllText(paths.LayoutFile, "保存済み");
        File.WriteAllText(otherTemporary, "別の書き込み");

        using (File.Open(paths.LayoutFile, FileMode.Open, FileAccess.Read, FileShare.Read))
        {
            StaTest.Run(() =>
            {
                var warnings = new List<string>();
                new LayoutPersistence(paths, warnings.Add).Save(new DockingManager());
                Assert.Contains("レイアウトを保存できない", Assert.Single(warnings));
            });
        }

        Assert.Equal("保存済み", File.ReadAllText(paths.LayoutFile));
        Assert.Equal("別の書き込み", File.ReadAllText(otherTemporary));
        Assert.Equal(otherTemporary, Assert.Single(Directory.GetFiles(settings.Path, "*.tmp")));
    }
}
