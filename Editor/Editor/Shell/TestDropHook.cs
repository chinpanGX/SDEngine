using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Project;

namespace SDEngine.Editor.Shell;

/// <summary>
/// UI テスト用の入口（<c>--test-drop-hook</c> を付けて起動したときだけ付く）。Project の一覧からのドロップを、マウスを使わずに起こす（FR-PRJ-02）。
/// UI 自動化の <c>ValuePattern</c> で、自動化 ID <c>TestDropHook</c> の欄へ <c>"落とし先の自動化ID アセットのパス [fileID 種類]"</c> を書くと、
/// Project のドラッグが運ぶ <see cref="System.Windows.DataObject"/>（<see cref="ProjectDragData"/>）を作り、落とし先のウィンドウが OLE に登録している
/// <c>IDropTarget</c>（<c>DragEnter</c>、<c>DragOver</c>、<c>Drop</c>）を、落とし先の要素の中心の座標で呼ぶ。WPF のドラッグ＆ドロップのイベント
/// （<c>DragOver</c>、<c>Drop</c>）は、本物のドラッグのときと同じ経路で、落とし先の画面の部品に届く。落とし先が <c>HierarchyList</c> のときは、
/// 空いた所（一覧の下の端）に落とす。FlaUI の本物のマウス入力は、利用者の入力を奪うので使わない（docs/rules/build-and-test.md、NoRealInputGuardTests）。
/// 結果は、<c>HelpText</c>（<c>effect=None</c> など、<c>Drop</c> が返した効果）と、画面の変化で確かめる。
/// </summary>
internal static class TestDropHook
{
    public const string Argument = "--test-drop-hook";
    public const string AutomationId = "TestDropHook";

    public static bool IsRequested() => Environment.GetCommandLineArgs().Contains(Argument);

    /// <param name="resolve">アセットのパスと、指定された fileID と種類（無ければ null）から、運ぶ中身を作る（GUID の表から）。</param>
    public static TextBox Create(Window window, Func<string, long?, string?, AssetDragData?> resolve)
    {
        var box = new TextBox { Height = 1, Opacity = 0 };
        AutomationProperties.SetAutomationId(box, AutomationId);
        box.TextChanged += (_, _) =>
        {
            var parts = box.Text.Split(' ', StringSplitOptions.RemoveEmptyEntries);
            if (parts.Length is 2 or 4)
            {
                var asset = resolve(parts[1], parts.Length == 4 ? long.Parse(parts[2], System.Globalization.CultureInfo.InvariantCulture) : null, parts.Length == 4 ? parts[3] : null);
                AutomationProperties.SetHelpText(box, "effect=" + Run(window, parts[0], asset));
            }
        };
        return box;
    }

    private static string Run(Window window, string targetId, AssetDragData? asset)
    {
        if (asset is null)
        {
            return "NoAsset";
        }
        var target = Find(window, targetId);
        if (target is null || PresentationSource.FromVisual(target) is not HwndSource source)
        {
            return "NoTarget";
        }
        // OLE に登録された IDropTarget（RegisterDragDrop が、ウィンドウの属性に入れる）。
        var pointer = GetProp(source.Handle, "OleDropTargetInterface");
        if (pointer == IntPtr.Zero)
        {
            return "NoDropTarget";
        }
        var y = targetId == "HierarchyList" ? target.ActualHeight - 6 : target.ActualHeight / 2;
        var screen = target.PointToScreen(new Point(target.ActualWidth / 2, y));
        var point = new Pointl { X = (int)screen.X, Y = (int)screen.Y };
        var data = (System.Runtime.InteropServices.ComTypes.IDataObject)ProjectDragData.Create([], asset);
        var dataPointer = Marshal.GetIUnknownForObject(data);
        try
        {
            var table = Marshal.ReadIntPtr(pointer);
            var dragEnter = Marshal.GetDelegateForFunctionPointer<DragEnterDelegate>(Marshal.ReadIntPtr(table, 3 * IntPtr.Size));
            var dragOver = Marshal.GetDelegateForFunctionPointer<DragOverDelegate>(Marshal.ReadIntPtr(table, 4 * IntPtr.Size));
            var drop = Marshal.GetDelegateForFunctionPointer<DropDelegate>(Marshal.ReadIntPtr(table, 6 * IntPtr.Size));
            const uint AllEffects = 1 | 2 | 4;   // Copy、Move、Link
            var effect = AllEffects;
            _ = dragEnter(pointer, dataPointer, 0, point, ref effect);
            effect = AllEffects;
            _ = dragOver(pointer, 0, point, ref effect);
            if (effect == 0)
            {
                return "None";
            }
            _ = drop(pointer, dataPointer, 0, point, ref effect);
            return effect.ToString(System.Globalization.CultureInfo.InvariantCulture);
        }
        finally
        {
            _ = Marshal.Release(dataPointer);
        }
    }

    private static FrameworkElement? Find(DependencyObject root, string automationId)
    {
        if (root is FrameworkElement element && AutomationProperties.GetAutomationId(element) == automationId)
        {
            return element;
        }
        var count = root is Visual or System.Windows.Media.Media3D.Visual3D ? VisualTreeHelper.GetChildrenCount(root) : 0;
        for (var i = 0; i < count; i++)
        {
            if (Find(VisualTreeHelper.GetChild(root, i), automationId) is { } found)
            {
                return found;
            }
        }
        return null;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Pointl
    {
        public int X;
        public int Y;
    }

    [UnmanagedFunctionPointer(CallingConvention.Winapi)]
    private delegate int DragEnterDelegate(IntPtr self, IntPtr data, uint keyState, Pointl point, ref uint effect);

    [UnmanagedFunctionPointer(CallingConvention.Winapi)]
    private delegate int DragOverDelegate(IntPtr self, uint keyState, Pointl point, ref uint effect);

    [UnmanagedFunctionPointer(CallingConvention.Winapi)]
    private delegate int DropDelegate(IntPtr self, IntPtr data, uint keyState, Pointl point, ref uint effect);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr GetProp(IntPtr window, string name);
}
