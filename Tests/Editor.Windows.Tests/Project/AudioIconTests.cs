using System.Globalization;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Project;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Project;

/// <summary>Project のタイルで、音のアセットは音符のアイコンになる。画素は見ない。</summary>
public sealed class AudioIconTests
{
    [Fact]
    public void Audio_clips_have_their_own_icon() => StaTest.Run(() =>
    {
        // アイコンの表は、pack の URI で読む。
        ThemeBrushTests.EnsureApplication();
        var audio = AssetIconConverter.Instance.Convert(
            AssetTypeResolver.AudioClip, typeof(string), null!, CultureInfo.InvariantCulture);
        var generic = AssetIconConverter.Instance.Convert(
            AssetItemViewModel.GenericIconKey, typeof(string), null!, CultureInfo.InvariantCulture);

        Assert.Equal("\uE405", audio);
        Assert.NotEqual(generic, audio);
    });
}
