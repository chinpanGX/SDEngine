using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests;

// Physics Material の読み書き。C++ の PhysicsMaterialFileTests と同じ見本（Tests/Data/PhysicsMaterial/shared.physicMaterial）を使う。
public sealed class PhysicsMaterialSerializerTests
{
    private const string Header = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!134 &13400000\nPhysicsMaterial:\n";

    private static readonly PhysicsMaterialData SharedData = new()
    {
        DynamicFriction = 0.25f,
        StaticFriction = 0.75f,
        Bounciness = 0.5f,
        FrictionCombine = 2,
        BounceCombine = 3,
    };

    private static string Shared()
    {
        return RepoFile.Read(Path.Combine("Tests", "Data", "PhysicsMaterial", "shared.physicMaterial"));
    }

    private static PhysicsMaterialData ReadData(string body)
    {
        return PhysicsMaterialSerializer.Read(Header + body).Data;
    }

    [Fact]
    public void RoundTripKeepsEveryByte()
    {
        var document = PhysicsMaterialSerializer.Read(Shared(), "shared.physicMaterial");

        Assert.Equal(SharedData, document.Data);
        Assert.Equal(Shared(), PhysicsMaterialSerializer.Write(document));
        Assert.Contains("--- !u!134 &13400000\n", PhysicsMaterialSerializer.Write(document), StringComparison.Ordinal);
    }

    [Fact]
    public void WritesTheFileThatTheRuntimeReads()
    {
        var document = new PhysicsMaterialDocument("shared.physicMaterial", SharedData);

        Assert.Equal(Shared(), PhysicsMaterialSerializer.Write(document));
    }

    [Fact]
    public void KeepsUnknownFields()
    {
        var yaml = Header + "  m_ObjectHideFlags: 1\n  m_Name: Untitled\n  m_Future: {a: 1}\n  m_DynamicFriction: 0.5\n  m_Other: text\n";

        var document = PhysicsMaterialSerializer.Read(yaml);

        Assert.Equal(
            Header + "  m_ObjectHideFlags: 1\n  m_Name: Untitled\n  m_Future: {a: 1}\n  m_DynamicFriction: 0.5\n  m_Other: text\n"
            + "  m_CorrespondingSourceObject: {fileID: 0}\n  m_PrefabInstance: {fileID: 0}\n  m_PrefabAsset: {fileID: 0}\n"
            + "  serializedVersion: 2\n  m_StaticFriction: 0.6\n  m_Bounciness: 0\n  m_FrictionCombine: 0\n  m_BounceCombine: 0\n",
            PhysicsMaterialSerializer.Write(document));
    }

    [Fact]
    public void ReadClampsAndRejects()
    {
        var high = PhysicsMaterialSerializer.Read(Header + "  m_DynamicFriction: -1\n  m_StaticFriction: -1\n  m_Bounciness: 2\n");
        Assert.Equal(0f, high.Data.DynamicFriction);
        Assert.Equal(0f, high.Data.StaticFriction);
        Assert.Equal(1f, high.Data.Bounciness);
        Assert.False(high.IsDirty);
        Assert.Equal(0f, ReadData("  m_Bounciness: -1\n").Bounciness);

        foreach (var body in new[]
        {
            "  m_DynamicFriction: .nan\n", "  m_DynamicFriction: nan\n", "  m_StaticFriction: inf\n", "  m_StaticFriction: abc\n",
            "  m_Bounciness: +1\n", "  m_DynamicFriction: {x: 1}\n", "  m_FrictionCombine: 4\n", "  m_BounceCombine: -1\n",
            "  m_FrictionCombine: 1.5\n", "  m_BounceCombine: {x: 1}\n",
        })
        {
            Assert.Throws<PhysicsMaterialException>(() => ReadData(body));
        }
        // 古い Unity の鍵。
        Assert.Throws<PhysicsMaterialException>(() => PhysicsMaterialSerializer.Read(
            Header.Replace("PhysicsMaterial:", "PhysicMaterial:", StringComparison.Ordinal) + "  m_DynamicFriction: 0.5\n"));
    }

    [Fact]
    public void MissingAndEmptyValuesUseTheDefaults()
    {
        var defaults = PhysicsMaterialData.Default;

        Assert.Equal(defaults with { StaticFriction = 0.25f }, ReadData("  m_StaticFriction: 0.25\n"));
        Assert.Equal(defaults, ReadData(
            "  m_DynamicFriction:\n  m_StaticFriction:\n  m_Bounciness:\n  m_FrictionCombine:\n  m_BounceCombine:\n"));
        Assert.Equal(defaults with { Bounciness = 0.5f }, ReadData("  m_DynamicFriction:\n  m_Bounciness: 0.5\n"));
    }

    // 空白のある名前は、引用符で囲んで書かれる。値だけを比べる。
    private static string NameIn(string path)
    {
        const string Key = "  m_Name: ";
        return File.ReadLines(path).Single(line => line.StartsWith(Key, StringComparison.Ordinal))[Key.Length..].Trim('"');
    }

    [Fact]
    public void NameFollowsTheFile()
    {
        using var files = new AssetProject();
        var factory = new AssetFactory(files.Database, SampleScenes.LoadSchema());
        var first = factory.Create(AssetKind.PhysicsMaterial, "Assets");
        var second = factory.Create(AssetKind.PhysicsMaterial, "Assets");

        Assert.Equal("Assets/New Physics Material.physicMaterial", first.Path);
        Assert.Equal("New Physics Material", NameIn(files.Full(first.Path)));
        Assert.Equal("New Physics Material 1", NameIn(files.Full(second.Path)));

        Assert.True(files.Database.Rename(second.Path, "Ice").Succeeded);
        var renamed = files.Full("Assets/Ice.physicMaterial");
        // 名前の編集は、中身を書き直さない。
        Assert.Equal("New Physics Material 1", NameIn(renamed));
        PhysicsMaterialSerializer.ReadFile(renamed).Save();

        Assert.Equal("Ice", NameIn(renamed));
    }
}
