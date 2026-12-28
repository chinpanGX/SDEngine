using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using Xunit;

namespace SDEngine.Editor.Tests;

// 音のファイル（.wav、.ogg、.mp3、.flac）は、.meta と GUID を持つ、種類 AudioClip のアセット。
public sealed class AudioAssetTests : IDisposable
{
    private readonly AssetProject _project = new();

    public void Dispose()
    {
        _project.Dispose();
    }

    [Theory]
    [InlineData("Assets/Audio/Beep.wav")]
    [InlineData("Assets/Audio/Beep.ogg")]
    [InlineData("Assets/Audio/Beep.mp3")]
    [InlineData("Assets/Audio/Beep.flac")]
    [InlineData("Assets/Audio/BEEP.WAV")]
    public void An_audio_file_gets_a_meta_file_and_the_audio_type(string path)
    {
        _project.Write(path);

        _project.Database.Refresh();

        Assert.True(_project.Exists(path + ".meta"));
        Assert.True(_project.Database.TryGetGuid(path, out _));
        // 読み込みの設定は持たない。importer の中身は userData の 1 行だけ。
        var meta = _project.Read(path + ".meta").Replace("\r\n", "\n");
        const string header = "AudioImporter:\n";
        var start = meta.IndexOf(header, StringComparison.Ordinal);
        Assert.True(start >= 0, meta);
        Assert.Equal("  userData: \"\"", meta[(start + header.Length)..].TrimEnd('\n'));
        Assert.Equal("AudioClip", AssetTypeResolver.Resolve(path));
    }

    [Fact]
    public void Audio_files_are_found_by_type()
    {
        foreach (var path in new[]
        {
            "Assets/Audio/Wave.wav",
            "Assets/Audio/Vorbis.ogg",
            "Assets/Audio/Layer3.mp3",
            "Assets/Audio/Lossless.flac",
            "Assets/Textures/Brick.png",
        })
        {
            _project.Write(path);
        }
        _project.Database.Refresh();
        var project = new ProjectViewModel(
            new PhysicalAssetFileSystem(_project.Root), ProjectViewModel.DefaultRoot, _project.Database, _project.Logs);

        project.SearchText = "t:AudioClip";

        Assert.Equal(["Layer3", "Lossless", "Vorbis", "Wave"], project.Items.Select(item => item.Name).Order());
        Assert.Contains("AudioClip", AssetTypeResolver.KnownTypes);
    }
}
