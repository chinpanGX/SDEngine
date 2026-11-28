using System.Text;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// MToon マテリアルの Inspector: VRM のマテリアルの上書きを .meta に往復する。.vrm は書き換えない
public sealed class VrmMaterialOverridesTests : IDisposable
{
    private readonly string _dir = Directory.CreateTempSubdirectory("vrmov").FullName;

    public void Dispose() => Directory.Delete(_dir, true);

    // 材料 1 つだけの最小の glb（JSON チャンクだけ）と、その .meta を作る。
    internal static string CreateVrm(string dir, bool withMToonFields = true)
    {
        var material = withMToonFields
            ? "{\"name\":\"Face\",\"extensions\":{\"VRMC_materials_mtoon\":{\"shadingToonyFactor\":0.5}}}"
            : "{\"name\":\"Face\"}";
        var json = Encoding.UTF8.GetBytes("{\"asset\":{\"version\":\"2.0\"},\"materials\":[" + material + "]}");
        var padded = new byte[(json.Length + 3) / 4 * 4];
        Array.Fill(padded, (byte)' ');
        json.CopyTo(padded, 0);
        var path = Path.Combine(dir, "A.vrm");
        using (var writer = new BinaryWriter(File.Create(path)))
        {
            writer.Write(0x46546C67u);
            writer.Write(2u);
            writer.Write((uint)(20 + padded.Length));
            writer.Write((uint)padded.Length);
            writer.Write(0x4E4F534Au);
            writer.Write(padded);
        }
        File.WriteAllText(path + ".meta", MetaFile.CreateFor("Assets/A.vrm", AssetGuid.NewId())!.Write(), new UTF8Encoding(false));
        return path;
    }

    [Fact]
    public void Defaults_come_from_the_glb_then_the_fallbacks()
    {
        var doc = new VrmMaterialOverrides(CreateVrm(_dir));

        Assert.Equal("Face", doc.MaterialName(0));
        Assert.Equal([0.5f], doc.Get(0, "shadingToonyFactor"));
        Assert.Equal([0.5f], doc.Get(0, "alphaCutoff"));
        Assert.False(doc.IsOverridden(0, "shadingToonyFactor"));
    }

    [Fact]
    public void Save_round_trips_through_meta_and_leaves_the_vrm_bytes_alone()
    {
        var path = CreateVrm(_dir);
        var before = File.ReadAllBytes(path);
        var doc = new VrmMaterialOverrides(path);
        doc.Set(0, "shadingToonyFactor", [0.25f]);
        doc.Set(0, "outlineColorFactor", [1f, 0f, 0f, 1f]);
        doc.Save();

        var reloaded = new VrmMaterialOverrides(path);
        Assert.Equal([0.25f], reloaded.Get(0, "shadingToonyFactor"));
        Assert.Equal([1f, 0f, 0f, 1f], reloaded.Get(0, "outlineColorFactor"));
        Assert.True(reloaded.IsOverridden(0, "shadingToonyFactor"));
        Assert.Equal(before, File.ReadAllBytes(path));
        Assert.False(doc.IsDirty);
    }

    [Fact]
    public void Undo_of_a_first_edit_unsets_the_override()
    {
        var doc = new VrmMaterialOverrides(CreateVrm(_dir));
        var undo = new UndoStack();
        undo.Execute(new SetVrmMaterialValueCommand(doc, 0, "alphaCutoff", "Set Cutoff", [0.8f]));
        Assert.True(doc.IsOverridden(0, "alphaCutoff"));

        undo.Undo();

        Assert.False(doc.IsOverridden(0, "alphaCutoff"));
        Assert.Equal([0.5f], doc.Get(0, "alphaCutoff"));
    }

    [Fact]
    public void Texture_override_round_trips_as_a_guid_reference_and_undo_unsets_it()
    {
        const string guid = "fedcba9876543210fedcba9876543210";
        var path = CreateVrm(_dir);
        var doc = new VrmMaterialOverrides(path);
        var undo = new UndoStack();
        undo.Execute(new SetVrmMaterialTextureCommand(doc, 0, "baseColorTexture", "Set Base", guid));
        Assert.Equal(guid, doc.TextureText(0, "baseColorTexture"));

        doc.Save();

        Assert.Contains($"baseColorTexture: {{fileID: 0, guid: {guid}, type: 3}}", File.ReadAllText(path + ".meta"));
        Assert.Equal(guid, new VrmMaterialOverrides(path).GetTextureGuid(0, "baseColorTexture"));

        undo.Undo();

        Assert.Null(doc.GetTextureGuid(0, "baseColorTexture"));
        Assert.Equal("None", doc.TextureText(0, "baseColorTexture"));
    }

    [Fact]
    public void Save_without_a_meta_throws_and_keeps_the_edit_unsaved()
    {
        var path = CreateVrm(_dir);
        File.Delete(path + ".meta");
        var doc = new VrmMaterialOverrides(path);
        doc.Set(0, "alphaCutoff", [0.8f]);

        Assert.Throws<IOException>(doc.Save);

        Assert.True(doc.IsDirty);
        Assert.True(doc.IsOverridden(0, "alphaCutoff"));
    }

    // C++ の Runtime.Tests が読む見本（Tests/Data/Toon/toon_overrides.vrm.meta）は、C# の書き手が出した形そのまま。
    internal static string WriteOverridesSample()
    {
        var meta = MetaFile.Read(RepoFile.Read("Tests/Data/Toon/toon_alpha.vrm.meta"))
            .WithVrmMaterialOverrides(
            [
                new MetaVrmMaterialOverride(1, new Dictionary<string, float[]>
                {
                    ["alphaMode"] = [2f],
                    ["alphaCutoff"] = [0.25f],
                    ["doubleSided"] = [1f],
                    ["shadeColorFactor"] = [0.1f, 0.2f, 0.3f, 1f],
                    ["outlineWidthMode"] = [1f],
                    ["renderQueueOffsetNumber"] = [-3f],
                }),
            ]);
        return meta.Write();
    }

    [Fact]
    public void Runtime_sample_meta_is_what_the_csharp_writer_produces()
    {
        var expected = Normalize(RepoFile.Read("Tests/Data/Toon/toon_overrides.vrm.meta"));
        Assert.Equal(expected, Normalize(WriteOverridesSample()));
    }

    private static string Normalize(string text) => text.Replace("\r", "", StringComparison.Ordinal);
}
