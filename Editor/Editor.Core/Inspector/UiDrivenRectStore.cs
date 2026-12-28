using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// 並べる部品が決めた Rect Transform の値と親の大きさ（<c>UiDrivenRect</c>）。ランタイムは、1 つだけ選んだ UI の分を送る。
/// 最後に届いた 1 つだけを持つ。Inspector が表示と編集の計算に使い、エディタのデータと Undo の履歴は書き換えない。
/// 停止しても切断しても捨てない（停止中もランタイムが配置を計算し、切断中は最後の値を出し続けるため）。
/// </summary>
public sealed class UiDrivenRectStore
{
    private (EntityId Entity, Vector2 AnchoredPosition, Vector2 SizeDelta, Vector2 ParentSize)? _last;

    /// <summary>値が届いたとき。引数は、その値のエンティティ。</summary>
    public event Action<EntityId>? Changed;

    /// <summary>最後に届いた値が <paramref name="entity"/> のものなら真。</summary>
    public bool TryGet(EntityId entity, out Vector2 anchoredPosition, out Vector2 sizeDelta, out Vector2 parentSize)
    {
        if (_last is { } last && last.Entity == entity)
        {
            (anchoredPosition, sizeDelta, parentSize) = (last.AnchoredPosition, last.SizeDelta, last.ParentSize);
            return true;
        }
        (anchoredPosition, sizeDelta, parentSize) = (default, default, default);
        return false;
    }

    /// <summary>届いた値に入れ替える。エンティティ ID か値が読めなければ、無視する。</summary>
    public void Apply(UiDrivenRect message)
    {
        if (!EntityId.TryParse(message.Entity, out var id) || !TryRead(message.AnchoredPosition, out var position)
            || !TryRead(message.SizeDelta, out var size) || !TryRead(message.ParentSize, out var parent))
        {
            return;
        }
        _last = (id, position, size, parent);
        Changed?.Invoke(id);
    }

    public void Attach(RuntimeEventRouter router)
    {
        router.Register<UiDrivenRect>(Apply);
    }

    // 有限の数 2 つの配列だけを読む。
    private static bool TryRead(JsonNode? node, out Vector2 value)
    {
        value = default;
        if (node is not JsonArray { Count: 2 } array || array[0] is not JsonValue first || array[1] is not JsonValue second
            || !first.TryGetValue<double>(out var x) || !second.TryGetValue<double>(out var y)
            || !double.IsFinite(x) || !double.IsFinite(y))
        {
            return false;
        }
        value = new Vector2((float)x, (float)y);
        return true;
    }
}
