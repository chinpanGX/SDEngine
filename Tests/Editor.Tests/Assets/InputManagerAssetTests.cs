using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests;

// 入力の設定のアセット: 新しく作ったアセットの軸が既定の軸の表と一致し、保存と読み込みの往復が完全に一致する
public sealed class InputManagerAssetTests : IDisposable
{
    private readonly string _root = Path.Combine(Path.GetTempPath(), "sd-input-" + Guid.NewGuid().ToString("N"));

    public void Dispose()
    {
        if (Directory.Exists(_root))
        {
            Directory.Delete(_root, recursive: true);
        }
    }

    // 仕様書の「既定の軸」の表を、そのまま写したもの（実装の表とは別に持ち、写し間違いを見つける）。
    private static readonly (string Name, string Neg, string Pos, string AltNeg, string AltPos, float Gravity, float Dead, float Sensitivity,
        bool Snap, bool Invert, int Type, int Axis, int JoyNum)[] SpecTable =
    [
        ("Horizontal", "left", "right", "a", "d", 3, 0.001f, 3, true, false, 0, 0, 0),
        ("Vertical", "down", "up", "s", "w", 3, 0.001f, 3, true, false, 0, 0, 0),
        ("Fire1", "", "left ctrl", "", "mouse 0", 1000, 0.001f, 1000, false, false, 0, 0, 0),
        ("Fire2", "", "left alt", "", "mouse 1", 1000, 0.001f, 1000, false, false, 0, 0, 0),
        ("Fire3", "", "left shift", "", "mouse 2", 1000, 0.001f, 1000, false, false, 0, 0, 0),
        ("Jump", "", "space", "", "", 1000, 0.001f, 1000, false, false, 0, 0, 0),
        ("Mouse X", "", "", "", "", 0, 0, 0.1f, false, false, 1, 0, 0),
        ("Mouse Y", "", "", "", "", 0, 0, 0.1f, false, false, 1, 1, 0),
        ("Mouse ScrollWheel", "", "", "", "", 0, 0, 0.1f, false, false, 1, 2, 0),
        ("Horizontal", "", "", "", "", 0, 0.19f, 1, false, false, 2, 2, 0),
        ("Vertical", "", "", "", "", 0, 0.19f, 1, false, false, 2, 3, 0),
        ("Fire1", "", "joystick button 12", "", "", 1000, 0.001f, 1000, false, false, 0, 0, 0),
        ("Fire2", "", "joystick button 13", "", "", 1000, 0.001f, 1000, false, false, 0, 0, 0),
        ("Fire3", "", "joystick button 14", "", "", 1000, 0.001f, 1000, false, false, 0, 0, 0),
        ("Jump", "", "joystick button 15", "", "", 1000, 0.001f, 1000, false, false, 0, 0, 0),
        ("Submit", "", "return", "", "joystick button 12", 1000, 0.001f, 1000, false, false, 0, 0, 0),
        ("Submit", "", "enter", "", "space", 1000, 0.001f, 1000, false, false, 0, 0, 0),
        ("Cancel", "", "escape", "", "joystick button 13", 1000, 0.001f, 1000, false, false, 0, 0, 0),
    ];

    internal static IReadOnlyList<InputAxis> SpecAxes()
    {
        return [.. SpecTable.Select(row => new InputAxis
        {
            Name = row.Name, NegativeButton = row.Neg, PositiveButton = row.Pos, AltNegativeButton = row.AltNeg, AltPositiveButton = row.AltPos,
            Gravity = row.Gravity, Dead = row.Dead, Sensitivity = row.Sensitivity, Snap = row.Snap, Invert = row.Invert,
            Type = row.Type, Axis = row.Axis, JoyNum = row.JoyNum,
        })];
    }

    [Fact]
    public void New_asset_has_the_default_axes_of_the_spec_table()   // 条件 1
    {
        var path = Path.Combine(_root, "Assets", "Settings", InputManagerAssetSerializer.FileName);
        new InputManagerAssetDocument(path).Save();

        var reloaded = InputManagerAssetSerializer.ReadFile(path);

        Assert.Equal(18, reloaded.Axes.Count);
        Assert.Equal(SpecAxes(), reloaded.Axes);
    }

    [Fact]
    public void Save_and_load_round_trip_is_exact()   // 条件 2
    {
        var path = Path.Combine(_root, InputManagerAssetSerializer.FileName);
        var edited = InputAxisOptions.DefaultAxes.Select((axis, index) => index == 0
            ? axis with { Name = "Steer", DescriptiveName = "左右 \"quoted\"", Invert = true, Gravity = 2.5f, JoyNum = 3 }
            : axis).ToList();
        new InputManagerAssetDocument(path, edited).Save();
        var written = File.ReadAllText(path);

        var reloaded = InputManagerAssetSerializer.ReadFile(path);

        Assert.Equal(edited, reloaded.Axes);
        Assert.Equal(written, InputManagerAssetSerializer.Write(reloaded));
    }

    [Fact]
    public void Unknown_top_level_keys_are_kept_in_place()
    {
        var text = InputManagerAssetSerializer.Write(new InputManagerAssetDocument("InputManager.asset"))
            .Replace("  serializedVersion: 2\n", "  serializedVersion: 2\n  m_UsePhysicalKeys: 1\n", StringComparison.Ordinal);

        var document = InputManagerAssetSerializer.Read(text, "InputManager.asset");

        Assert.Equal(text, InputManagerAssetSerializer.Write(document));
    }

    [Fact]
    public void Unity_file_with_empty_buttons_is_read()
    {
        const string unity = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!13 &1\nInputManager:\n  m_ObjectHideFlags: 0\n  serializedVersion: 2\n"
            + "  m_Axes:\n  - serializedVersion: 3\n    m_Name: Jump\n    descriptiveName: \n    descriptiveNegativeName: \n    negativeButton: \n"
            + "    positiveButton: space\n    altNegativeButton: \n    altPositiveButton: \n    gravity: 1000\n    dead: 0.001\n    sensitivity: 1000\n"
            + "    snap: 0\n    invert: 0\n    type: 0\n    axis: 0\n    joyNum: 0\n";

        var document = InputManagerAssetSerializer.Read(unity);

        Assert.Equal([SpecAxes()[5]], document.Axes);
    }

    [Fact]
    public void Other_asset_files_are_not_read_as_input_manager()
    {
        Directory.CreateDirectory(_root);
        var path = Path.Combine(_root, "Other.asset");
        File.WriteAllText(path, "%YAML 1.1\n--- !u!114 &11400000\nMonoBehaviour:\n  m_Name: Other\n");

        Assert.Null(InputManagerAssetSerializer.TryReadFile(path));
    }
}
