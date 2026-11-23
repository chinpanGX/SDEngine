using System.Text;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-TOON-07: VRM のマテリアルの上書きを .meta に往復する。.vrm は書き換えない
public sealed class VrmMaterialOverridesTests : IDisposable
{
    private readonly string _dir = Directory.CreateTempSubdirectory("vrmov").FullName;

    public void Dispose() => Directory.Delete(_dir, true);

    // 材料 1 つだけの最小の glb（JSON チャンクだけ）と、その .meta を作る。
    internal static string CreateVrm(string dir)
    {
        var json = Encoding.UTF8.GetBytes("{\"asset\":{\"version\":\"2.0\"},\"materials\":[{\"name\":\"Face\",\"extensions\":{\"VRMC_materials_mtoon\":{\"shadingToonyFactor\":0.5}}}]}");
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
}
