using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using Xunit;

namespace SDEngine.Editor.Tests;

// スクリプトのファイル（.cpp、.h、.asmdef）も、ほかのアセットと同じく .meta と GUID を持つ。
public sealed class ScriptAssetMetaTests : IDisposable
{
    private readonly AssetProject _project = new();

    public void Dispose()
    {
        _project.Dispose();
    }

    [Theory]
    [InlineData("Assets/Scripts/Health.h")]
    [InlineData("Assets/Scripts/Health.cpp")]
    [InlineData("Assets/Scripts/Game.asmdef")]
    public void A_script_file_found_in_the_project_gets_a_meta_file_with_a_guid(string path)
    {
        _project.Write(path);

        _project.Database.Refresh();

        Assert.True(_project.Exists(path + ".meta"));
        Assert.True(_project.Database.TryGetGuid(path, out var guid));
        Assert.Contains($"guid: {guid}\n", _project.Read(path + ".meta"));
    }

    [Theory]
    [InlineData("Assets/Scripts/Health.h")]
    [InlineData("Assets/Scripts/Health.cpp")]
    [InlineData("Assets/Scripts/Game.asmdef")]
    public void A_script_file_added_while_the_editor_runs_gets_a_meta_file(string path)
    {
        _project.Database.Refresh();
        _project.Write(path);

        _project.Database.Track(path);

        Assert.True(_project.Exists(path + ".meta"));
        Assert.True(_project.Database.TryGetGuid(path, out _));
    }

    [Theory]
    [InlineData("Assets/Scripts/Health.h", AssetTypeResolver.Script)]
    [InlineData("Assets/Scripts/Health.cpp", AssetTypeResolver.Script)]
    [InlineData("Assets/Scripts/Game.asmdef", AssetTypeResolver.AssemblyDefinition)]
    public void A_script_file_has_an_asset_type(string path, string type)
    {
        Assert.Equal(type, AssetTypeResolver.Resolve(path));
        Assert.Contains(type, AssetTypeResolver.KnownTypes);
    }
}
