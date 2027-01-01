using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests;

// Avatar Mask の読み書き。C++ の AvatarMaskFileTests と同じ見本（Tests/Data/AvatarMask/upper_body.mask）を使う。
public sealed class AvatarMaskSerializerTests
{
    private const string Header = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!319 &31900000\nAvatarMask:\n";
    private const string Frame =
        "  m_ObjectHideFlags: 0\n  m_CorrespondingSourceObject: {fileID: 0}\n  m_PrefabInstance: {fileID: 0}\n"
        + "  m_PrefabAsset: {fileID: 0}\n  m_Name: Custom\n";
    private const string On = "01000000";
    private const string Off = "00000000";

    private static readonly bool[] s_upperBody =
        [false, true, true, false, false, true, true, true, true, false, false, false, false];

    private static string Shared()
    {
        return RepoFile.Read(Path.Combine("Tests", "Data", "AvatarMask", "upper_body.mask"));
    }

    private static string Repeat(string part, int count)
    {
        return string.Concat(Enumerable.Repeat(part, count));
    }

    private static IReadOnlyList<bool> ReadParts(string mask)
    {
        return AvatarMaskSerializer.Read(Header + mask).Data.Parts;
    }

    [Fact]
    public void Sample_MatchesTheFile()
    {
        var created = new AvatarMaskDocument("upper_body.mask", new AvatarMaskData { Parts = s_upperBody });
        Assert.Equal(Shared(), AvatarMaskSerializer.Write(created));

        var read = AvatarMaskSerializer.Read(Shared(), "upper_body.mask");
        Assert.Equal(s_upperBody, read.Data.Parts);
        Assert.Equal(Shared(), AvatarMaskSerializer.Write(read));
    }

    [Fact]
    public void UnknownFields_AreKept()
    {
        var elements = "  m_Elements:\n  - m_Path: Hips\n    m_Weight: 1\n  - m_Path: Hips/Spine\n    m_Weight: 0\n";
        var yaml = Header + Frame + $"  m_Mask: {Repeat(On, 13)}0000803F\n" + elements + "  m_Future: {a: 1}\n";

        Assert.Equal(yaml, AvatarMaskSerializer.Write(AvatarMaskSerializer.Read(yaml, "Custom.mask")));
    }

    [Fact]
    public void UnusualValues_AreRead()
    {
        Assert.All(ReadParts(Frame), Assert.True);
        Assert.All(ReadParts("  m_Mask: \n"), Assert.True);
        bool[] firstOff = [false, .. Enumerable.Repeat(true, 12)];
        Assert.Equal(firstOff, ReadParts($"  m_Mask: {Off}u\n"));
        Assert.Equal(firstOff, ReadParts($"  m_Mask: {Off}02000000000000AA\n"));
        Assert.All(ReadParts($"  m_Mask: {Repeat(On, 13)}{Off}u\n"), Assert.True);
    }

    [Fact]
    public void AnEdit_ChangesOnlyItsPart()
    {
        // 1 以外の「動かす」と、14 個目の桁。
        var yaml = Header + Frame + $"  m_Mask: {On}02000000{Repeat(On, 11)}{Off}u\n  m_Elements: []\n";
        var document = AvatarMaskSerializer.Read(yaml, "Custom.mask");

        document.Apply(document.Data.WithPart(0, false), 1);

        Assert.Equal(yaml.Replace($": {On}0200", $": {Off}0200", StringComparison.Ordinal), AvatarMaskSerializer.Write(document));
    }

    [Theory]
    [InlineData("AvatarMask", "  m_Mask: 0100\n")]
    [InlineData("AvatarMask", "  m_Mask: 0100000u0\n")]
    [InlineData("AvatarMask", "  m_Mask: 010000000g000000\n")]
    [InlineData("AvatarMask", "  m_Mask: {x: 1}\n")]
    [InlineData("AnimatorController", "  m_Mask: 01000000\n")]
    public void BrokenValues_AreRejected(string topKey, string body)
    {
        Assert.Throws<AvatarMaskException>(
            () => AvatarMaskSerializer.Read(Header.Replace("AvatarMask", topKey, StringComparison.Ordinal) + body));
    }
}
