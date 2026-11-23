using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.SceneView;

/// <summary>
/// ランタイムのクリック選択の結果（<c>Picked</c>。FR-SV-04、D-EDT-16）を、<see cref="SelectionService"/> に反映する。
/// 修飾キーなしは置き換え、Ctrl か Shift は追加（すでに選ばれているものは外す。Unity と同じ）。修飾キーなしで何も無い所なら、選択を空にする。
/// ランタイムが止まっている（つながっていない）あいだは何もしない（U-12）。
/// 追加と外すは、FR-INS-01 の最小の <see cref="SelectionService.Set"/> で新しい並びを作って置く
/// （<c>Add</c> と <c>Toggle</c> は FR-EDT-10 が足し、そのときに置き換える。D-PH-17）。UI スレッドで使う。
/// </summary>
public sealed class ScenePickHandler
{
    private readonly SelectionService _selection;
    private readonly Func<bool> _connected;

    /// <param name="selection">選択。</param>
    /// <param name="connected">ランタイムにつながっているか。false のあいだは、<see cref="OnPicked"/> は何もしない。</param>
    public ScenePickHandler(SelectionService selection, Func<bool> connected)
    {
        _selection = selection;
        _connected = connected;
    }

    /// <summary><see cref="Picked"/> の受け手として、<paramref name="router"/> に登録する。</summary>
    public void Attach(RuntimeEventRouter router)
    {
        router.Register<Picked>(OnPicked);
    }

    /// <summary>クリック選択の結果を、選択に反映する。つながっていなければ何もしない。</summary>
    public void OnPicked(Picked message)
    {
        if (!_connected())
        {
            return;
        }
        var additive = message.Ctrl || message.Shift;
        // guid は、何も無い画素のとき JSON の null（文字列でなければ、何も無いものとして扱う）。
        string? text = null;
        if (message.Guid is JsonValue value)
        {
            value.TryGetValue(out text);
        }
        if (!EntityId.TryParse(text, out var id))
        {
            // 何も無い所。修飾キーなしなら選択を空にし、Ctrl か Shift なら何もしない。
            if (!additive)
            {
                _selection.Set([], null);
            }
            return;
        }
        if (!additive)
        {
            _selection.Set([id], id);
            return;
        }

        var selected = _selection.Selected.ToList();
        if (selected.Remove(id))
        {
            // 外す。主の選択を外したときは、残りの最後を主にする。
            var primary = _selection.Primary == id ? (selected.Count > 0 ? selected[^1] : (EntityId?)null) : _selection.Primary;
            _selection.Set(selected, primary);
            return;
        }
        selected.Add(id);
        _selection.Set(selected, id);
    }
}
