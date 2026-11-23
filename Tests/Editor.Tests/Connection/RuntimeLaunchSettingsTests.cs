using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Settings;
using Xunit;

namespace SDEngine.Editor.Tests.Connection;

// FR-DBG-08（D-PH-31 の決めたこと 4）: ランタイムを --pix 付きで起動するかの設定。
public class RuntimeLaunchSettingsTests
{
    [Fact]
    public void Default_is_auto_and_adds_pix_only_when_pix_is_installed()
    {
        var settings = new RuntimeLaunchSettings();

        Assert.Equal(PixLaunchMode.Auto, settings.UsePix);
        Assert.Equal(["--pix"], settings.ResolveRuntimeArguments([], () => true));
        Assert.Empty(settings.ResolveRuntimeArguments([], () => false));
    }

    [Fact]
    public void On_always_adds_pix_and_off_never_does_without_looking_for_pix()
    {
        var looked = false;
        bool Probe()
        {
            looked = true;
            return false;
        }

        Assert.Equal(["--pix"], new RuntimeLaunchSettings { UsePix = PixLaunchMode.On }.ResolveRuntimeArguments([], Probe));
        Assert.Empty(new RuntimeLaunchSettings { UsePix = PixLaunchMode.Off }.ResolveRuntimeArguments([], Probe));
        Assert.False(looked);
    }

    [Fact]
    public void Existing_arguments_are_kept_and_pix_is_added_once_and_not_for_null_render()
    {
        var settings = new RuntimeLaunchSettings { UsePix = PixLaunchMode.On };

        Assert.Equal(["--no-embed", "--pix"], settings.ResolveRuntimeArguments(["--no-embed"], () => true));
        Assert.Equal(["--pix"], settings.ResolveRuntimeArguments(["--pix"], () => true));
        Assert.Equal(["--null-render"], settings.ResolveRuntimeArguments(["--null-render"], () => true));
    }

    [Fact]
    public void Settings_are_read_from_the_settings_folder_and_a_bad_file_falls_back_to_auto()
    {
        var directory = Path.Combine(Path.GetTempPath(), "sdengine-launch-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(directory);
        try
        {
            var paths = EditorSettingsPaths.FromArgs(["--settings-dir", directory]);
            Assert.Equal(PixLaunchMode.Auto, RuntimeLaunchSettings.Load(paths.RuntimeLaunchFile).UsePix);

            File.WriteAllText(paths.RuntimeLaunchFile, "{ \"usePix\": \"off\" }");
            Assert.Equal(PixLaunchMode.Off, RuntimeLaunchSettings.Load(paths.RuntimeLaunchFile).UsePix);

            File.WriteAllText(paths.RuntimeLaunchFile, "{ \"usePix\": \"sometimes\" }");
            Assert.Equal(PixLaunchMode.Auto, RuntimeLaunchSettings.Load(paths.RuntimeLaunchFile).UsePix);

            File.WriteAllText(paths.RuntimeLaunchFile, "not json");
            Assert.Equal(PixLaunchMode.Auto, RuntimeLaunchSettings.Load(paths.RuntimeLaunchFile).UsePix);
        }
        finally
        {
            Directory.Delete(directory, recursive: true);
        }
    }

    [Fact]
    public void Pix_installation_is_found_by_a_version_folder_that_has_the_capturer()
    {
        var root = Path.Combine(Path.GetTempPath(), "sdengine-pix-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try
        {
            Assert.False(PixInstallation.IsInstalled(root));
            Directory.CreateDirectory(Path.Combine(root, "2700.0"));
            Assert.False(PixInstallation.IsInstalled(root));
            Directory.CreateDirectory(Path.Combine(root, "2611.19"));
            File.WriteAllText(Path.Combine(root, "2611.19", "WinPixGpuCapturer.dll"), "x");
            Assert.True(PixInstallation.IsInstalled(root));
            Assert.False(PixInstallation.IsInstalled(Path.Combine(root, "no-such-folder")));
        }
        finally
        {
            Directory.Delete(root, recursive: true);
        }
    }
}
