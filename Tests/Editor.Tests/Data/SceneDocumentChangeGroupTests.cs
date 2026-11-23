using SDEngine.Editor.Core.Data;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-HIE-02: 複数の変更を 1 回の通知にまとめる（Batch の単位）。
public sealed class SceneDocumentChangeGroupTests
{
    [Fact]
    public void ChangesInAGroupAreNotifiedOnceWhenTheGroupEnds()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B,C)");
        var notifications = new List<SceneChangedEventArgs>();
        document.Changed += (_, e) => notifications.Add(e);

        using (document.BeginChangeGroup())
        {
            document.Reparent(ids["A"], ids["C"], 0);
            document.Reparent(ids["B"], ids["C"], 1);
            Assert.Empty(notifications);
        }

        var notification = Assert.Single(notifications);
        Assert.Equal([ids["A"], ids["B"]], notification.Changes.Cast<EntityReparented>().Select(change => change.Id));
    }

    [Fact]
    public void NestedGroupsNotifyWhenTheOutermostEnds()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B,C)");
        var count = 0;
        document.Changed += (_, _) => ++count;

        using (document.BeginChangeGroup())
        {
            using (document.BeginChangeGroup())
            {
                document.Reparent(ids["A"], ids["C"], 0);
            }
            Assert.Equal(0, count);
        }

        Assert.Equal(1, count);
    }

    [Fact]
    public void AnEmptyGroupNotifiesNothingAndDirtyIsSetAtOnce()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B)");
        document.MarkSaved();
        var count = 0;
        document.Changed += (_, _) => ++count;

        using (document.BeginChangeGroup())
        {
        }
        Assert.Equal(0, count);
        Assert.False(document.IsDirty);

        using (document.BeginChangeGroup())
        {
            document.Reparent(ids["A"], ids["B"], 0);
            Assert.True(document.IsDirty);
        }
    }
}
