using SDEngine.Editor.Core.Project;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

public class PhysicalAssetFileSystemTests : IDisposable
{
    private readonly string _root = Path.Combine(Path.GetTempPath(), "SDEngine-PhysicalAssetFileSystemTests-" + Guid.NewGuid().ToString("N"));

    public PhysicalAssetFileSystemTests()
    {
        Directory.CreateDirectory(Path.Combine(_root, "Assets", "b"));
        Directory.CreateDirectory(Path.Combine(_root, "Assets", "A"));
        File.WriteAllText(Path.Combine(_root, "Assets", "z.png"), "");
        File.WriteAllText(Path.Combine(_root, "Assets", "z.png.meta"), "");
        File.WriteAllText(Path.Combine(_root, "Assets", "a.vrm"), "");
    }

    public void Dispose() => Directory.Delete(_root, recursive: true);

    [Fact]
    public void Lists_in_order_with_slash_relative_paths_and_hides_meta()
    {
        var fileSystem = new PhysicalAssetFileSystem(_root);
        Assert.True(fileSystem.FolderExists("Assets"));
        Assert.False(fileSystem.FolderExists("Assets/none"));
        Assert.Equal(["Assets/A", "Assets/b"], fileSystem.GetSubfolders("Assets"));
        Assert.Equal(["Assets/a.vrm", "Assets/z.png"], fileSystem.GetFiles("Assets"));
        Assert.Empty(fileSystem.GetFiles("Assets/none"));
    }
}
