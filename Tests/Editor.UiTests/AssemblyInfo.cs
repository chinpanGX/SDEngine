using Xunit;

// 本物の Editor.exe を起動してウィンドウを操作するので、テストを並列に動かさない。
[assembly: CollectionBehavior(DisableTestParallelization = true)]
