using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// 今のプロジェクトのレイヤーの一覧。物理の設定の名前を、保存の前の編集と Undo も含めて映す。
/// 組み込みの 5 つは、アセットの中身に関わらず固定。UI スレッドだけで使う。
/// </summary>
/// <param name="open">物理の設定の文書を返す。アセットが無い、読めないときは null。<see cref="Refresh"/> を呼ぶまでは引かない。</param>
public sealed class LayerNames(Func<PhysicsManagerAssetDocument?> open)
{
    /// <summary>名前のないレイヤーを出すときの名前の前に付ける語。</summary>
    private const string UnnamedLayerPrefix = "Layer ";

    private PhysicsManagerAssetDocument? _document;

    /// <summary>組み込みの 5 つだけの一覧。変わらない。</summary>
    public static LayerNames Default { get; } = new(() => null);

    /// <summary>名前のあるレイヤー。番号の小さい順。変わらない間は、同じオブジェクトを返す。</summary>
    public IReadOnlyList<LayerOption> Named { get; private set; } = TagLayerDefaults.NamedLayers;

    /// <summary><see cref="Named"/> の中身が変わったとき。</summary>
    public event EventHandler? Changed;

    /// <summary>番号のレイヤー。名前のない番号は「Layer 3」のように番号で表す。</summary>
    public LayerOption At(int index)
    {
        return Named.FirstOrDefault(layer => layer.Index == index) ?? new LayerOption(index, UnnamedLayerPrefix + index);
    }

    /// <summary>文書を引き直す。アセットを作った、消した、戻したあとに呼ぶ。</summary>
    public void Refresh()
    {
        if (_document is not null)
        {
            _document.Changed -= OnDocumentChanged;
        }
        _document = open();
        if (_document is not null)
        {
            _document.Changed += OnDocumentChanged;
        }
        Update();
    }

    /// <summary>設定の値から作る、名前のあるレイヤーの一覧。番号の小さい順。</summary>
    public static IReadOnlyList<LayerOption> FromSettings(PhysicsManagerSettings settings)
    {
        return
        [
            .. Enumerable.Range(0, PhysicsManagerSettings.LayerCount)
                .Select(index => TagLayerDefaults.NamedLayers.FirstOrDefault(layer => layer.Index == index)
                    ?? new LayerOption(index, settings.LayerNames[index]))
                .Where(layer => layer.Name.Length > 0),
        ];
    }

    /// <summary>組み込みの 5 つか。</summary>
    public static bool IsBuiltin(int index)
    {
        return TagLayerDefaults.NamedLayers.Any(layer => layer.Index == index);
    }

    private void OnDocumentChanged(object? sender, EventArgs e)
    {
        Update();
    }

    private void Update()
    {
        var named = _document is null ? TagLayerDefaults.NamedLayers : FromSettings(_document.Settings);
        if (named.SequenceEqual(Named))
        {
            return;
        }
        Named = named;
        Changed?.Invoke(this, EventArgs.Empty);
    }
}
