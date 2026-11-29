using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Debugger;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.SceneView;

/// <summary>
/// ランタイムのクリック選択の結果（<c>Picked</c>）を、<see cref="SelectionService"/> に反映する。
/// 修飾キーなしは置き換え、Ctrl か Shift は追加（すでに選ばれているものは外す。Unity と同じ）。修飾キーなしで何も無い所なら、選択を空にする。
/// ランタイムが止まっている（つながっていない）あいだは何もしない。
/// 追加と外すは <see cref="SelectionService.Toggle"/> で行う。UI スレッドで使う。
/// </summary>
public sealed class ScenePickHandler
{
    private readonly SelectionService _selection;
    private readonly Func<bool> _connected;
    private readonly RenderingDebuggerViewModel? _debugger;

    /// <param name="selection">選択。</param>
    /// <param name="connected">ランタイムにつながっているか。false のあいだは、<see cref="OnPicked"/> は何もしない。</param>
    /// <param name="debugger">GI パネルの選んだ画素を書く先。null なら <see cref="OnClicked"/> は何もしない。</param>
    public ScenePickHandler(SelectionService selection, Func<bool> connected, RenderingDebuggerViewModel? debugger = null)
    {
        _selection = selection;
        _connected = connected;
        _debugger = debugger;
    }

    /// <summary>GI パネルの名前と、レイの可視化で選ぶ画素のウィジェット（ランタイムの SurfaceCacheDebugPanel と同じ）。</summary>
    public const string GiPanelName = "GI";
    public const string SelectedPixelXWidget = "selectedPixelX";
    public const string SelectedPixelYWidget = "selectedPixelY";

    /// <summary>
    /// Scene View でクリックした画素（ビューの左上が原点）を、GI パネルの選んだ画素として 2 つの <c>DebugSetWidget</c> で書く（FR-DBG-11）。
    /// つながっていなければ何もしない。
    /// </summary>
    public void OnClicked(int x, int y)
    {
        if (!_connected() || _debugger is null)
        {
            return;
        }
        _debugger.SetWidgetValue(GiPanelName, SelectedPixelXWidget, JsonValue.Create(x));
        _debugger.SetWidgetValue(GiPanelName, SelectedPixelYWidget, JsonValue.Create(y));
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

        _selection.Toggle(id);
    }
}
