using System.Numerics;
using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests;

// 物理の設定のアセットの読み書き。C++ の PhysicsManagerFileTests と同じ見本（Tests/Data/PhysicsManager/known.asset）を使う。
public sealed class PhysicsManagerAssetTests : IDisposable
{
    private const string Header = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!55 &1\nPhysicsManager:\n";

    private readonly AssetProject _files = new();

    public void Dispose()
    {
        _files.Dispose();
    }

    private static string Known()
    {
        return RepoFile.Read(Path.Combine("Tests", "Data", "PhysicsManager", "known.asset"));
    }

    private static PhysicsManagerSettings KnownSettings()
    {
        var defaults = PhysicsManagerSettings.Default;
        return (defaults with
        {
            Gravity = new Vector3(1.5f, -20f, 0.25f),
            FixedTimestep = 0.01f,
            LayerNames = defaults.LayerNames.SetItem(8, "Player").SetItem(9, "Bullet"),
        }).WithLayerCollision(8, 9, false).WithLayerCollision(9, 9, false);
    }

    private static PhysicsManagerSettings ReadSettings(string body)
    {
        return PhysicsManagerAssetSerializer.Read(Header + body).Settings;
    }

    [Fact]
    public void New_asset_has_the_default_values()
    {
        _files.MakeFolder("Assets/Profiles");
        _files.Database.Refresh();

        var created = new AssetFactory(_files.Database, SampleScenes.LoadSchema()).Create(AssetKind.PhysicsManager, "Assets/Profiles");

        Assert.Equal("Assets/Settings/PhysicsManager.asset", created.Path);
        var settings = PhysicsManagerAssetSerializer.ReadFile(_files.Full(created.Path)).Settings;
        Assert.Equal(new Vector3(0f, -9.81f, 0f), settings.Gravity);
        Assert.Equal(0.02f, settings.FixedTimestep);
        Assert.Equal(Enumerable.Repeat(0xFFFFFFFFu, 32), settings.LayerCollisionMatrix);
        string[] names = ["Default", "TransparentFX", "Ignore Raycast", "", "Water", "UI"];
        Assert.Equal(names.Concat(Enumerable.Repeat("", 26)), settings.LayerNames);
    }

    [Fact]
    public void Written_text_matches_the_shared_sample()
    {
        Assert.Equal(Known(), PhysicsManagerAssetSerializer.Write(new PhysicsManagerAssetDocument(null, KnownSettings())));
    }

    [Fact]
    public void Save_and_load_round_trip_is_exact()
    {
        var path = _files.Full("Assets/Settings/PhysicsManager.asset");
        new PhysicsManagerAssetDocument(path, KnownSettings()).Save();

        var loaded = PhysicsManagerAssetSerializer.ReadFile(path);

        Assert.Equal(KnownSettings(), loaded.Settings);
        Assert.Equal(File.ReadAllText(path), PhysicsManagerAssetSerializer.Write(loaded));
    }

    [Fact]
    public void Unknown_keys_stay_in_place()
    {
        const string Gravity = "  m_Gravity: {x: 1.5, y: -20, z: 0.25}\n";
        var text = Known().Replace(Gravity, Gravity + "  m_BounceThreshold: 2\n", StringComparison.Ordinal);
        Assert.Contains("m_BounceThreshold", text, StringComparison.Ordinal);

        Assert.Equal(text, PhysicsManagerAssetSerializer.Write(PhysicsManagerAssetSerializer.Read(text)));
    }

    [Fact]
    public void Matrix_without_the_suffix_is_read()
    {
        var text = Known().Replace("ffffu\n", "ffff\n", StringComparison.Ordinal);
        Assert.NotEqual(Known(), text);

        Assert.Equal(KnownSettings(), PhysicsManagerAssetSerializer.Read(text).Settings);
    }

    public static TheoryData<string> BrokenBodies { get; } =
    [
        $"  m_LayerCollisionMatrix: {new string('f', 255)}u\n",
        $"  m_LayerCollisionMatrix: {new string('f', 255)}gu\n",
        "  m_Gravity: {x: nan, y: 0, z: 0}\n",
        "  m_FixedTimestep: inf\n",
        "  m_FixedTimestep: +1\n",
        "  m_Gravity: 5\n",
        "  m_LayerNames: abc\n",
        "  m_FixedTimestep: {x: 1}\n",
    ];

    [Theory]
    [MemberData(nameof(BrokenBodies))]
    public void Broken_files_are_rejected(string body)
    {
        Assert.Throws<PhysicsManagerAssetException>(() => ReadSettings(body));
    }

    [Fact]
    public void Broken_files_are_rejected_when_the_top_key_differs()
    {
        var path = _files.Full("Assets/Settings/Other.asset");
        new InputManagerAssetDocument(path).Save();

        Assert.Null(PhysicsManagerAssetSerializer.TryReadFile(path));
        Assert.Throws<PhysicsManagerAssetException>(() => PhysicsManagerAssetSerializer.ReadFile(path));
    }

    [Theory]
    [InlineData("  m_ObjectHideFlags: 0\n")]
    [InlineData("  m_FixedTimestep:\n")]
    [InlineData("  m_LayerCollisionMatrix:\n  m_LayerNames:\n")]
    public void Missing_and_empty_values_use_the_defaults(string body)
    {
        Assert.Equal(PhysicsManagerSettings.Default, ReadSettings(body));
    }

    [Fact]
    public void Missing_and_empty_values_use_the_defaults_per_gravity_axis()
    {
        Assert.Equal(PhysicsManagerSettings.Default with { Gravity = new Vector3(1f, -9.81f, 0f) }, ReadSettings("  m_Gravity: {x: 1}\n"));
    }
}
