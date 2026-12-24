using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;
using Xunit;

namespace SDEngine.Editor.UiTests;

// 大きな階層の仮想化:Sponza と VRM のボーンを合わせた階層（数百行）を出したとき、画面の上に実際に作られた項目の数が 100 以下
// （仮想化の確認）。本物の Editor.exe を --test-scene Tests/Data/Hierarchy/LargeHierarchy.scene で起動する。
// 全部の行を開いてから数える。開くのは、キー入力（合成の入力）ではなく、各行の開閉のボタンの UIA の Toggle パターンで行う
// （合成の入力は、デスクトップの状態によって拒否されることがあり、テストが不安定になる）。
public class HierarchyUiTests(Xunit.Abstractions.ITestOutputHelper output)
{
    private const string LargeHierarchy = "Tests/Data/Hierarchy/LargeHierarchy.scene";

    [DesktopFact]
    public void OnlyAFewRowsAreRealizedForALargeHierarchy()
    {
        using var editor = EditorApp.Launch(testScene: LargeHierarchy);
        var list = editor.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("HierarchyList"));
        Assert.NotNull(list);

        OpenAllRows(list);
        var seen = CountRowsByScrolling(list);
        output.WriteLine($"スクロールして数えた行の数: {seen}");

        var realized = list.FindAllChildren(cf => cf.ByControlType(ControlType.ListItem)).Length;
        // 行の総数の見積り: 縦のスクロールの「見えている割合」（%）と、1 行ぶん（SmallIncrement）動かしたときのスクロールの位置（%）から出す。
        // 1 行の幅 p = 100 / (総数 - 見えている行数)、見えている割合 v = 見えている行数 / 総数 なので、総数 = 100 / (p * (1 - v))。
        var scroll = list.Patterns.Scroll.PatternOrDefault;
        Assert.NotNull(scroll);
        var viewSize = scroll.VerticalViewSize.ValueOrDefault;
        scroll.SetScrollPercent(FlaUI.Core.Patterns.ScrollPatternConstants.NoScroll, 0);
        scroll.Scroll(FlaUI.Core.Definitions.ScrollAmount.NoAmount, FlaUI.Core.Definitions.ScrollAmount.SmallIncrement);
        var oneRow = scroll.VerticalScrollPercent.ValueOrDefault;
        var estimatedTotal = viewSize < 100 && oneRow > 0 ? 100 / (oneRow * (1 - viewSize / 100)) : double.PositiveInfinity;
        output.WriteLine($"HierarchyList: 全部開いた後 作られた ListItem {realized}、見えている割合 {viewSize:F1}%、1 行の幅 {oneRow:F3}%、行の総数の見積り {estimatedTotal:F0}");

        Assert.True(realized >= 1 && realized <= 100, $"realized {realized}");
        Assert.True(viewSize < 100, $"一覧が全部の行を出している（スクロールが要らない）: {viewSize}%");
        Assert.True(seen >= 200, $"スクロールして数えた行が数百にならない: {seen}");
        Assert.True(estimatedTotal >= 200, $"行の総数が数百にならない: {estimatedTotal:F0}");
        editor.CloseNormally();
    }

    // 木の見た目: 子を持つ行には開閉の矢印があり、子の無い行には無い。どの行にも種類のアイコンが出て、種類はエンティティの主なコンポーネントで決まる。
    // デモのシーン（根に、子を持つ Character、カメラ、ライト、Volume、メッシュがある）で確かめる。アイコンの UIA の名前は、行の IconKey。
    [DesktopFact]
    public void RowsShowTheExpanderArrowAndTheKindIcon()
    {
        using var editor = EditorApp.Launch(testScene: "Samples/Demo/Assets/Scenes/demo_outdoor.scene");
        var list = editor.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("HierarchyList"));
        Assert.NotNull(list);

        // 子を持つ行（根は最初から開いている）。矢印を Toggle で閉じて、後ろの根の行を見える範囲に入れる。
        var character = Row(list, "Character");
        var arrow = character.FindFirstDescendant(cf => cf.ByControlType(ControlType.Button));
        Assert.True(arrow != null && !arrow.Properties.IsOffscreen.ValueOrDefault && !arrow.BoundingRectangle.IsEmpty, "子を持つ行に開閉の矢印が無い");
        var toggle = arrow.Patterns.Toggle.PatternOrDefault;
        Assert.NotNull(toggle);
        Assert.Equal(ToggleState.On, toggle.ToggleState.ValueOrDefault);
        toggle.Toggle();

        var leafArrow = Row(list, "Main Camera").FindFirstDescendant(cf => cf.ByControlType(ControlType.Button));
        Assert.True(leafArrow == null || leafArrow.Properties.IsOffscreen.ValueOrDefault || leafArrow.BoundingRectangle.IsEmpty, "子の無い行に開閉の矢印がある");

        var items = list.FindAllChildren(cf => cf.ByControlType(ControlType.ListItem));
        Assert.True(items.Length >= 8, $"行が少ない: {items.Length}");
        foreach (var item in items)
        {
            var icon = item.FindFirstDescendant(cf => cf.ByAutomationId("HierarchyRowIcon"));
            Assert.True(icon != null && !icon.BoundingRectangle.IsEmpty && icon.Name.Length > 0, $"種類のアイコンが無い行: {item.Name}");
        }
        Assert.Equal("Scene", IconOf(items[0]));
        Assert.Equal("Entity", IconOf(Row(list, "Character")));
        Assert.Equal("SkinnedMeshRenderer", IconOf(Row(list, "Body")));
        Assert.Equal("Camera", IconOf(Row(list, "Main Camera")));
        Assert.Equal("Light", IconOf(Row(list, "Directional Light")));
        Assert.Equal("Volume", IconOf(Row(list, "Global Volume")));
        Assert.Equal("MeshRenderer", IconOf(Row(list, "Ground")));
        editor.CloseNormally();
    }

    private static AutomationElement Row(AutomationElement list, string name)
    {
        var row = list.FindFirstChild(cf => cf.ByControlType(ControlType.ListItem).And(cf.ByName(name)));
        Assert.True(row != null, $"行が無い: {name}");
        return row;
    }

    private static string IconOf(AutomationElement row)
    {
        return row.FindFirstDescendant(cf => cf.ByAutomationId("HierarchyRowIcon"))?.Name ?? "";
    }

    // 全部の行を開く。開閉のボタンを、UIA の Toggle パターンで、見えている範囲の下から順に押す（開くと下の行がずれるが、上の行は動かない）。
    // 押すものが無くなったら、一覧をページ単位でスクロールして下まで行く。下まで行っても押したものがあれば、上からやり直す。
    // 行は仮想化で使い回され、押したあとは見えている行が変わるので、押したあとは見えている行を取り直す。
    // 使い回しで古くなったボタンを何度も押さないよう、行の名前（このシーンでは重複なし）ごとに 1 回だけ押す。
    // キー入力（合成の入力）は、デスクトップの状態によって「アクセスが拒否されました」で失敗した（マウスの Click も同じ）ので使わない。
    // Toggle は 1 回に数 ms で、全部で数秒かかる（所要時間はテストの出力に出る）。
    private int OpenAllRows(AutomationElement list)
    {
        var scroll = list.Patterns.Scroll.PatternOrDefault;
        Assert.NotNull(scroll);
        var done = new HashSet<string>();
        var swToggle = new System.Diagnostics.Stopwatch();
        var swAll = System.Diagnostics.Stopwatch.StartNew();
        var deadline = DateTime.UtcNow.AddMinutes(5);
        int pressedInRound;
        do
        {
            pressedInRound = 0;
            scroll.SetScrollPercent(FlaUI.Core.Patterns.ScrollPatternConstants.NoScroll, 0);
            while (DateTime.UtcNow < deadline)
            {
                var pressed = 0;
                foreach (var item in list.FindAllChildren(cf => cf.ByControlType(ControlType.ListItem)).Reverse())
                {
                    var button = item.FindFirstDescendant(cf => cf.ByControlType(ControlType.Button));
                    if (button == null || button.Properties.IsOffscreen.ValueOrDefault || button.BoundingRectangle.IsEmpty)
                    {
                        continue;   // 子の無い行（開閉のボタンが隠れている）や、使い回しで古くなったボタン
                    }
                    var toggle = button.Patterns.Toggle.PatternOrDefault;
                    if (toggle != null && toggle.ToggleState.ValueOrDefault == ToggleState.Off && done.Add(item.Name))
                    {
                        swToggle.Start(); toggle.Toggle(); swToggle.Stop();
                        pressed++;
                    }
                }
                pressedInRound += pressed;
                if (pressed > 0)
                {
                    continue;
                }
                if (scroll.VerticalScrollPercent.ValueOrDefault >= 99.9)
                {
                    break;
                }
                scroll.Scroll(FlaUI.Core.Definitions.ScrollAmount.NoAmount, FlaUI.Core.Definitions.ScrollAmount.LargeIncrement);
            }
        }
        while (pressedInRound > 0 && DateTime.UtcNow < deadline);
        output.WriteLine($"開いた行（押したボタン）: {done.Count}");
        output.WriteLine($"全部開くのにかかった時間: {swAll.ElapsedMilliseconds} ms（うち Toggle {done.Count} 回で {swToggle.ElapsedMilliseconds} ms）");
        scroll.SetScrollPercent(FlaUI.Core.Patterns.ScrollPatternConstants.NoScroll, 0);
        return done.Count;
    }

    // 一覧を上から下までページ単位でスクロールし、見えた行の名前（重複なし）の数を返す。
    private static int CountRowsByScrolling(AutomationElement list)
    {
        var scroll = list.Patterns.Scroll.PatternOrDefault!;
        var names = new HashSet<string>();
        scroll.SetScrollPercent(FlaUI.Core.Patterns.ScrollPatternConstants.NoScroll, 0);
        while (true)
        {
            foreach (var item in list.FindAllChildren(cf => cf.ByControlType(ControlType.ListItem)))
            {
                names.Add(item.Name);
            }
            if (scroll.VerticalScrollPercent.ValueOrDefault >= 99.9)
            {
                break;
            }
            scroll.Scroll(FlaUI.Core.Definitions.ScrollAmount.NoAmount, FlaUI.Core.Definitions.ScrollAmount.LargeIncrement);
        }
        scroll.SetScrollPercent(FlaUI.Core.Patterns.ScrollPatternConstants.NoScroll, 0);
        return names.Count;
    }
}
