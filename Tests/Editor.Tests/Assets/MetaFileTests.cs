using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-PRJ-05: .meta の読み書き（YAML。fileFormatVersion 2、GUID はハイフンなし小文字 16 進 32 桁、インポータの欄、サブアセットの表）
public class MetaFileTests
{
    private const string Guid1 = "0123456789abcdef0123456789abcdef";

    [Theory]
    [InlineData("0123456789abcdef0123456789abcdef", true)]
    [InlineData("0123456789ABCDEF0123456789ABCDEF", false)]   // 大文字は受けない
    [InlineData("01234567-89ab-cdef-0123-456789abcdef", false)]   // ハイフン付きは受けない（D-CNV-09）
    [InlineData("0123456789abcdef", false)]
    [InlineData("", false)]
    public void Guid_notation_is_32_lowercase_hex_digits(string text, bool valid)
    {
        Assert.Equal(valid, AssetGuid.TryParse(text, out var guid));
        if (valid)
        {
            Assert.Equal(text, guid.ToString());
        }
    }

    [Fact]
    public void New_guids_are_written_in_the_required_notation()
    {
        var text = AssetGuid.NewId().ToString();
        Assert.Matches("^[0-9a-f]{32}$", text);
    }

    [Fact]
    public void A_new_meta_file_has_file_format_version_2_and_the_guid()
    {
        var meta = MetaFile.CreateFor("Assets/Textures/Brick.png", AssetGuid.Parse(Guid1))!;

        Assert.Equal(2, meta.FileFormatVersion);
        Assert.Equal(
            "fileFormatVersion: 2\nguid: " + Guid1 + "\nTextureImporter:\n  sRGBTexture: 1\n  generateMipMaps: 1\n",
            meta.Write());
    }

    [Theory]
    [InlineData("Assets/A.scene", "DefaultImporter", null)]
    [InlineData("Assets/A.volumeprofile", "NativeFormatImporter", 11400000L)]
    [InlineData("Assets/A.mat", "NativeFormatImporter", 2100000L)]
    [InlineData("Assets/A.renderpipeline", "NativeFormatImporter", 11400000L)]
    [InlineData("Assets/A.png", "TextureImporter", null)]
    [InlineData("Assets/A.DDS", "TextureImporter", null)]
    [InlineData("Assets/A.gltf", "ModelImporter", null)]
    [InlineData("Assets/A.glb", "ModelImporter", null)]
    [InlineData("Assets/A.fbx", "ModelImporter", null)]   // FBX は ModelImporter（D-ENG-53）
    [InlineData("Assets/A.vrm", "ModelImporter", null)]
    [InlineData("Assets/A.vrma", "ModelImporter", null)]   // .vrma も .meta を持つ（D-ENG-53）
    public void The_importer_comes_from_the_extension(string path, string importer, long? mainObjectFileId)
    {
        var meta = MetaFile.CreateFor(path, AssetGuid.NewId())!;

        Assert.True(MetaFile.IsSupported(path));
        Assert.Equal(importer, meta.ImporterName);
        Assert.Equal(mainObjectFileId, meta.MainObjectFileId);
        Assert.StartsWith("fileFormatVersion: 2\n", meta.Write());
        Assert.Contains("\n" + importer + ":", meta.Write());
    }

    [Theory]
    [InlineData("Assets/Shaders/Common.hlsl")]
    [InlineData("Assets/Characters/LICENSE.md")]
    [InlineData("Assets/Models/base.bin")]
    [InlineData("Assets/noextension")]
    public void Files_that_are_not_assets_of_this_requirement_have_no_meta(string path)
    {
        Assert.False(MetaFile.IsSupported(path));
        Assert.Null(MetaFile.CreateFor(path, AssetGuid.NewId()));
    }

    [Fact]
    public void Writing_and_reading_again_gives_the_same_text()
    {
        foreach (var path in new[] { "a.scene", "a.volumeprofile", "a.mat", "a.png", "a.gltf", "a.vrma" })
        {
            var written = MetaFile.CreateFor(path, AssetGuid.NewId())!.Write();
            Assert.Equal(written, MetaFile.Read(written).Write());
        }
    }

    // C++ のテスト（Asset/MetaFileTests.cpp）も同じ見本を読む（D-TST-09）。エディタが書く形と、バイト列まで同じ。
    [Theory]
    [InlineData("Brick.png.meta", "TextureImporter")]
    [InlineData("Sponza.gltf.meta", "ModelImporter")]
    [InlineData("Sky.volumeprofile.meta", "NativeFormatImporter")]
    [InlineData("Level.scene.meta", "DefaultImporter")]
    public void The_shared_sample_metas_are_read_and_written_back_byte_for_byte(string name, string importer)
    {
        var text = RepoFile.Read("Tests/Data/Meta/" + name);

        var meta = MetaFile.Read(text);

        Assert.Equal(importer, meta.ImporterName);
        Assert.Equal(2, meta.FileFormatVersion);
        Assert.Equal(text, meta.Write());
    }

    [Fact]
    public void Settings_that_this_editor_does_not_know_are_kept_when_written_back()
    {
        var yaml = "fileFormatVersion: 2\nguid: " + Guid1 + "\nTextureImporter:\n  sRGBTexture: 0\n  maxTextureSize: 512\n  note: \"a b\"\n";

        var meta = MetaFile.Read(yaml);

        Assert.Equal(AssetGuid.Parse(Guid1), meta.Guid);
        Assert.Equal("TextureImporter", meta.ImporterName);
        Assert.Equal(yaml, meta.Write());   // 利用者が .meta を書き換えた設定を、失わない（D-SCOPE-13）
    }

    [Fact]
    public void The_sub_asset_table_is_written_and_read()
    {
        var meta = MetaFile.CreateFor("Assets/Models/Sponza.gltf", AssetGuid.Parse(Guid1))!
            .WithSubAssets([new MetaSubAsset("Mesh", "Floor", 4300000), new MetaSubAsset("Material", "Brick", -7)]);

        var text = meta.Write();
        var again = MetaFile.Read(text);

        Assert.Equal(
            "fileFormatVersion: 2\nguid: " + Guid1 + "\nModelImporter:\n  subAssets:\n"
            + "  - type: Mesh\n    name: Floor\n    fileID: 4300000\n"
            + "  - type: Material\n    name: Brick\n    fileID: -7\n",
            text);
        Assert.Equal([new MetaSubAsset("Mesh", "Floor", 4300000), new MetaSubAsset("Material", "Brick", -7)], again.SubAssets);
    }

    [Fact]
    public void Changing_the_guid_keeps_the_rest()
    {
        var meta = MetaFile.CreateFor("Assets/A.gltf", AssetGuid.Parse(Guid1))!
            .WithSubAssets([new MetaSubAsset("Mesh", "A", 1)]);
        var renewed = meta.WithGuid(AssetGuid.NewId());

        Assert.NotEqual(meta.Guid, renewed.Guid);
        Assert.Equal(meta.SubAssets, renewed.SubAssets);
        Assert.Equal(meta.ImporterName, renewed.ImporterName);
    }

    [Theory]
    [InlineData("")]
    [InlineData("- a\n- b\n")]
    [InlineData("fileFormatVersion: 2\n")]
    [InlineData("fileFormatVersion: 2\nguid: not-a-guid\n")]
    [InlineData("fileFormatVersion: 2\nguid: 0123456789ABCDEF0123456789ABCDEF\n")]
    [InlineData("guid: 0123456789abcdef0123456789abcdef\n")]
    [InlineData("fileFormatVersion: 2\nguid: [unclosed\n")]
    public void An_unreadable_meta_is_an_error_not_a_crash(string yaml)
    {
        Assert.Throws<MetaFileException>(() => MetaFile.Read(yaml));
    }
}
