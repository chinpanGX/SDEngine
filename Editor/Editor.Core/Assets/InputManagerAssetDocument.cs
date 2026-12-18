using System.Text;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 入力の設定の軸の 1 つ（Unity の Input Manager の <c>m_Axes</c> の要素と同じ項目）。不変で、編集は
/// <see cref="InputManagerAssetDocument"/> が軸の並びごと入れ替える。ボタンの名前は Unity と同じ文字列のまま持つ
/// （<c>left shift</c>、<c>mouse 0</c>、<c>joystick button 12</c>）。解釈は Runtime の入力の機能が行う。
/// </summary>
public sealed record InputAxis
{
    public string Name { get; init; } = string.Empty;

    public string DescriptiveName { get; init; } = string.Empty;

    public string DescriptiveNegativeName { get; init; } = string.Empty;

    public string NegativeButton { get; init; } = string.Empty;

    public string PositiveButton { get; init; } = string.Empty;

    public string AltNegativeButton { get; init; } = string.Empty;

    public string AltPositiveButton { get; init; } = string.Empty;

    public float Gravity { get; init; }

    public float Dead { get; init; }

    public float Sensitivity { get; init; }

    public bool Snap { get; init; }

    public bool Invert { get; init; }

    /// <summary>0 はキーかマウスのボタン、1 はマウスの動き、2 はゲームパッドの軸（<see cref="InputAxisOptions.Types"/>）。</summary>
    public int Type { get; init; }

    /// <summary>軸の番号（0 始まり）。</summary>
    public int Axis { get; init; }

    /// <summary>0 はすべてのゲームパッド、1〜4 は XInput の 0〜3 番。</summary>
    public int JoyNum { get; init; }
}

/// <summary>選択肢の名前（番号は宣言の順に 0 から。Unity の Input Manager の表示と同じ）。</summary>
public static class InputAxisOptions
{
    public static readonly IReadOnlyList<string> Types = ["Key or Mouse Button", "Mouse Movement", "Joystick Axis"];

    public static readonly IReadOnlyList<string> JoyNums =
        ["Get Motion from all Joysticks", "Joystick 1", "Joystick 2", "Joystick 3", "Joystick 4"];

    /// <summary>
    /// 新しく作ったアセットの軸。Runtime（C++ の <c>DefaultInputAxes</c>）と同じ表を持つ。
    /// 同じ名前の軸（キーボードとゲームパッドの Horizontal など）があるので、辞書にせず並びで持つ。
    /// </summary>
    public static IReadOnlyList<InputAxis> DefaultAxes { get; } =
    [
        Button("Horizontal", "left", "right", "a", "d", 3f, 3f, snap: true),
        Button("Vertical", "down", "up", "s", "w", 3f, 3f, snap: true),
        Button("Fire1", "", "left ctrl", "", "mouse 0"),
        Button("Fire2", "", "left alt", "", "mouse 1"),
        Button("Fire3", "", "left shift", "", "mouse 2"),
        Button("Jump", "", "space", "", ""),
        Motion("Mouse X", 1, 0, 0f, 0.1f),
        Motion("Mouse Y", 1, 1, 0f, 0.1f),
        Motion("Mouse ScrollWheel", 1, 2, 0f, 0.1f),
        Motion("Horizontal", 2, 2, 0.19f, 1f),
        Motion("Vertical", 2, 3, 0.19f, 1f),
        Button("Fire1", "", "joystick button 12", "", ""),
        Button("Fire2", "", "joystick button 13", "", ""),
        Button("Fire3", "", "joystick button 14", "", ""),
        Button("Jump", "", "joystick button 15", "", ""),
        Button("Submit", "", "return", "", "joystick button 12"),
        Button("Submit", "", "enter", "", "space"),
        Button("Cancel", "", "escape", "", "joystick button 13"),
    ];

    private static InputAxis Button(
        string name, string negative, string positive, string altNegative, string altPositive,
        float gravity = 1000f, float sensitivity = 1000f, bool snap = false)
    {
        return new InputAxis
        {
            Name = name,
            NegativeButton = negative,
            PositiveButton = positive,
            AltNegativeButton = altNegative,
            AltPositiveButton = altPositive,
            Gravity = gravity,
            Dead = 0.001f,
            Sensitivity = sensitivity,
            Snap = snap,
        };
    }

    private static InputAxis Motion(string name, int type, int axis, float dead, float sensitivity)
    {
        return new InputAxis { Name = name, Type = type, Axis = axis, Dead = dead, Sensitivity = sensitivity };
    }
}

/// <summary>
/// メモリ上の入力の設定（<c>Assets/Settings/InputManager.asset</c>）。編集はここに入れ、ファイルに書くのは <see cref="Save"/> のとき。
/// 編集は <see cref="InputManagerAssetCommands"/> の Undo のコマンドで行う。知らない最上位の項目は <see cref="Extras"/> で保ち、書き戻す。
/// Runtime はファイルの変更を監視して読み直すので、保存すれば再生中の入力に効く。
/// </summary>
public sealed class InputManagerAssetDocument : ISavableAsset
{
    private long _revision;
    private long _savedRevision;

    public InputManagerAssetDocument(string? path = null, IReadOnlyList<InputAxis>? axes = null)
    {
        Path = path;
        Axes = axes ?? InputAxisOptions.DefaultAxes;
    }

    public string? Path { get; }

    public IReadOnlyList<InputAxis> Axes { get; private set; }

    /// <summary>知らない最上位の項目（書き戻すために持つ）。</summary>
    internal List<KeyValuePair<string, YamlNode>> Extras { get; } = [];

    /// <summary>読んだファイルの最上位の項目の並び。新しく作った文書では空。</summary>
    internal List<string> KeyOrder { get; } = [];

    public string Name => Path is null ? "Untitled" : System.IO.Path.GetFileNameWithoutExtension(Path);

    public string DisplayName => IsDirty ? Name + "*" : Name;

    public bool IsDirty => _revision != _savedRevision;

    public event EventHandler? DirtyChanged;

    public event EventHandler? Saved;

    /// <summary>軸が変わったとき（編集、Undo、Redo）。</summary>
    public event EventHandler? Changed;

    /// <summary>軸の並びを入れ替える。<paramref name="revisionDelta"/> は、やり直しで +1、元に戻すで -1。</summary>
    internal void Apply(IReadOnlyList<InputAxis> axes, int revisionDelta)
    {
        var wasDirty = IsDirty;
        Axes = axes;
        _revision += revisionDelta;
        if (wasDirty != IsDirty)
        {
            DirtyChanged?.Invoke(this, EventArgs.Empty);
        }
        Changed?.Invoke(this, EventArgs.Empty);
    }

    /// <exception cref="InvalidOperationException">パスが無い。</exception>
    public void Save()
    {
        var path = Path ?? throw new InvalidOperationException("パスの無い入力の設定は保存できない");
        var text = InputManagerAssetSerializer.Write(this);
        var directory = System.IO.Path.GetDirectoryName(System.IO.Path.GetFullPath(path));
        if (!string.IsNullOrEmpty(directory))
        {
            Directory.CreateDirectory(directory);
        }
        // Runtime が監視して読むので、書きかけのファイルを読ませないよう、一時ファイルから置き換える。
        var temporary = path + ".tmp";
        File.WriteAllText(temporary, text, new UTF8Encoding(false));
        File.Move(temporary, path, overwrite: true);
        var wasDirty = IsDirty;
        _savedRevision = _revision;
        if (wasDirty)
        {
            DirtyChanged?.Invoke(this, EventArgs.Empty);
        }
        Saved?.Invoke(this, EventArgs.Empty);
    }
}
