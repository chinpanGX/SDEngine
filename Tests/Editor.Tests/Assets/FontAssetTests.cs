using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Project;
using Xunit;

namespace SDEngine.Editor.Tests;

// フォントのファイル（.ttf、.otf）は、.meta と GUID を持つアセット。何本も入った .ttc は対象にしない。
public sealed class FontAssetTests : IDisposable
{
    private readonly AssetProject _project = new();

    public void Dispose()
    {
        _project.Dispose();
    }

    [Theory]
    [InlineData("Assets/Fonts/Title.ttf")]
    [InlineData("Assets/Fonts/Title.otf")]
    [InlineData("Assets/Fonts/TITLE.TTF")]
    public void A_font_file_gets_a_meta_file_and_the_font_type(string path)
    {
        _project.Write(path);

        _project.Database.Refresh();

        Assert.True(_project.Exists(path + ".meta"));
        Assert.True(_project.Database.TryGetGuid(path, out _));
        Assert.Contains("TrueTypeFontImporter:", _project.Read(path + ".meta"));
        Assert.Equal("Font", AssetTypeResolver.Resolve(path));
    }

    [Fact]
    public void A_font_collection_is_not_an_asset()
    {
        const string path = "Assets/Fonts/Title.ttc";
        _project.Write(path);

        _project.Database.Refresh();

        Assert.False(_project.Exists(path + ".meta"));
        Assert.False(_project.Database.TryGetGuid(path, out _));
        Assert.Null(AssetTypeResolver.Resolve(path));
    }

    [Fact]
    public void The_font_picker_lists_the_builtin_and_project_fonts()
    {
        _project.Write("Assets/Fonts/Title.ttf");
        _project.Write("Assets/Brick.png");
        _project.Database.Refresh();
        var catalog = new AssetReferenceCatalog(_project.Database, new PhysicalAssetFileSystem(_project.Root));

        var fonts = catalog.Find("Font");

        Assert.Equal(["Noto Sans JP", "Title"], fonts.Select(font => font.Name));
        Assert.Equal(10102, fonts[0].Data.FileId);
        Assert.Equal(0, fonts[1].Data.FileId);
    }
}
