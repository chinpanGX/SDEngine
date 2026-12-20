using System.IO;
using System.Runtime.InteropServices;
using System.Security;
using SDEngine.Editor.Platform;
using SDEngine.Editor.UiTests;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Platform;

/// <summary>ごみ箱に入らないものを、送る前に断る。本物のごみ箱には入れない。</summary>
public sealed class ShellRecycleBinTests
{
    public static TheoryData<int[], bool, long?, bool> Refused => new()
    {
        { [10], false, null, false },
        { [10], false, 1000, true },
        { [10], false, 9, false },
        { [6, 6], false, 11, false },
        { [10], true, 9, false },
    };

    [Theory]
    [MemberData(nameof(Refused))]
    public void RefusesWhatCannotBeRecycled(int[] sizes, bool inFolder, long? maxBytes, bool deletesImmediately)
    {
        using var temp = TempFolder.Create();
        var folder = Directory.CreateDirectory(Path.Combine(temp.Path, "folder")).FullName;
        var files = sizes.Select((size, index) => Write(Path.Combine(folder, $"{index}.bin"), size)).ToList();
        var asked = new List<string>();
        var bin = new ShellRecycleBin(volume =>
        {
            asked.Add(volume);
            return maxBytes is { } max ? new RecycleBinSettings(max, deletesImmediately) : null;
        });

        Assert.Throws<IOException>(() => bin.Send(inFolder ? [folder] : files));

        Assert.StartsWith(@"\\?\Volume{", Assert.Single(asked), StringComparison.OrdinalIgnoreCase);
        Assert.All(files, file => Assert.True(File.Exists(file)));
    }

    [Theory]
    [InlineData(typeof(UnauthorizedAccessException))]
    [InlineData(typeof(SecurityException))]
    [InlineData(typeof(COMException))]
    [InlineData(typeof(InvalidCastException))]
    public void OtherExceptionsBecomeIOException(Type type)
    {
        using var temp = TempFolder.Create();
        var file = Write(Path.Combine(temp.Path, "a.bin"), 10);
        var original = (Exception)Activator.CreateInstance(type)!;
        var bin = new ShellRecycleBin(_ => throw original);

        var thrown = Assert.Throws<IOException>(() => bin.Send([file]));

        Assert.Same(original, thrown.InnerException);
        Assert.True(File.Exists(file));
    }

    [Fact]
    public void PreDeleteStopsPermanentDelete()
    {
        Assert.Equal(0, ShellRecycleBin.PreDeleteResult(0x282));
        Assert.Equal(unchecked((int)0x80004004), ShellRecycleBin.PreDeleteResult(0x202));
    }

    private static string Write(string path, int size)
    {
        File.WriteAllBytes(path, new byte[size]);
        return path;
    }
}
