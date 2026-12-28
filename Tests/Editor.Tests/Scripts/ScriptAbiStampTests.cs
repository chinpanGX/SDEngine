using SDEngine.Editor.Core.Scripts;
using Xunit;

namespace SDEngine.Editor.Tests.Scripts;

/// <summary>スクリプトの DLL に、エンジンの版の印を付けるリンクの引数。</summary>
public sealed class ScriptAbiStampTests : IDisposable
{
    private readonly string _directory = Directory.CreateTempSubdirectory("sdengine-abi-stamp-").FullName;

    public void Dispose() => Directory.Delete(_directory, recursive: true);

    [Fact]
    public void LibraryWithStamp_GivesIncludeOptionOfTheImport()
    {
        var library = Path.Combine(_directory, "SDEngine.lib");
        File.WriteAllBytes(library,
            [0, 0xff, .. "?Foo@SDEngine@@YAXXZ\0__imp_SDEngineAbi_0123456789abcdef\0SDEngineAbi_0123456789abcdef\0"u8]);

        Assert.Equal("/INCLUDE:__imp_SDEngineAbi_0123456789abcdef", ScriptBuildEnvironment.FindEngineAbiLinkOption(library));
    }

    [Fact]
    public void LibraryWithoutStamp_GivesNoOption()
    {
        var library = Path.Combine(_directory, "SDEngine.lib");
        File.WriteAllBytes(library, [.. "?Foo@SDEngine@@YAXXZ\0__imp_SDEngineAbi_short\0"u8]);

        Assert.Null(ScriptBuildEnvironment.FindEngineAbiLinkOption(library));
        Assert.Null(ScriptBuildEnvironment.FindEngineAbiLinkOption(Path.Combine(_directory, "none.lib")));
    }
}
