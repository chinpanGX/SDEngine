using System.IO;
using AvalonDock;
using AvalonDock.Serializer.Xml;
using FlaUI.Core.Tools;
using FlaUI.UIA3;
using Xunit;

namespace SDEngine.Editor.Windows.Tests;

public class ExternalLibrariesTests
{
    [Fact]
    public void AvalonDockSerializerXml_writes_layout_xml()
    {
        StaTest.Run(() =>
        {
            var manager = new DockingManager();
            using var writer = new StringWriter();
            new XmlLayoutSerializer(manager).Serialize(writer);

            Assert.Contains("LayoutRoot", writer.ToString());
        });
    }

    [Fact]
    public void FlaUICore_runs_a_retry_operation()
    {
        Assert.True(Retry.WhileFalse(() => true).Result);
    }

    [Fact]
    public void FlaUI_creates_automation_and_reaches_the_desktop()
    {
        using var automation = new UIA3Automation();

        Assert.NotNull(automation.GetDesktop());
    }
}
