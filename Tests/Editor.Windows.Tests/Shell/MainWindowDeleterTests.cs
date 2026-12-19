using System.Windows.Controls;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Shell;

/// <summary>本物の MainWindow が、Project に削除をつなぐ。本物の Assets/ を読むので、削除は呼ばない。</summary>
[Collection(PlayTintBrushTests.AvalonDockThemeCollection)]
public sealed class MainWindowDeleterTests
{
    [Fact]
    public void MainWindowConnectsDeleter() => StaTest.Run(() =>
    {
        using var host = MainWindowTestHost.Show();

        var project = Assert.IsType<ProjectViewModel>(host.FindByAutomationId<ListBox>("Project_Items").DataContext);

        Assert.NotNull(project.Deleter);
    });
}
