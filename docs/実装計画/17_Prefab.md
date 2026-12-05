# 17 Prefab

| 項目 | 内容 |
|---|---|
| 位置づけ | 作る順番の 17 番目。前: [エディタの見た目の直し](16_エディタの見た目の直し.md)、次: [ビジュアルテスト](18_ビジュアルテスト.md) |
| 使い方 | 状態の欄の意味と進め方は [README](README.md)。進み具合と次の要件は `pwsh -NoProfile -File docs/tools/Get-PlanStatus.ps1` |

Unity と同じ Prefab を作る（D-SCOPE-15、D-EDT-45）。ファイルの形とシーンの PrefabInstance を先に作り、ランタイムの Asset での展開（D-EDT-46）、作成と配置、表示、上書き、Prefab Mode、Unpack、入れ子、Variant の順に積む。12 件とも必須。

| 機能名 | ID | 仕様書 | 補足 | 状態 |
|---|---|---|---|---|
| Prefab のファイル | FR-PFB-01 | [32_Prefab](../仕様書/エディタ/32_Prefab.md) | [作業の計画](17_Prefab/FR-PFB-01.md) AC1 PASS（PrefabSerializerTests.RoundTrip_ThreeEntitiesWithHierarchy_IsStable）、AC2 PASS（PrefabExtension_ResolvesToPrefabKind）、規約（シーン出力）PASS（Scene フィルタ 313 件合格）。Editor.Core ビルド OK（Debug）。注記: C# の単体テストだけを確認。C++ の L0、画像テスト、全体テストは対象外。 | 検証済み |
| シーンの PrefabInstance | FR-PFB-02 | [32_Prefab](../仕様書/エディタ/32_Prefab.md) | [作業の計画](17_Prefab/FR-PFB-02.md) AC1 PASS（SceneWithOverriddenInstance_RoundTrips）、AC2 PASS（WrittenScene_HasNoGameObjectDocumentsForInstanceContents）。ビルドは sd.ps1 build -Project Editor.Core が BUILD OK（Debug）。PrefabInstanceSerializationTests は 3 件すべて成功。未実行: 全体の RunTests.bat と Release（D-PH-42、D-PH-50 により要件ごとの検証では回さない）。ファイルは変更していない。 AC1 PASS（SceneWithOverriddenInstance_RoundTrips）、AC2 PASS（WrittenScene_HasNoGameObjectDocumentsForInstanceContents）。sd.ps1 build -Project Editor.Core は BUILD OK（Debug）。PrefabInstanceSerializationTests 4 件すべて成功。全体の RunTests.bat と Release は回していない（D-PH-42、D-PH-50）。ファイルは変更していない。 | 検証済み |
| ランタイムでの展開 | FR-PFB-03 | [32_Prefab](../仕様書/エディタ/32_Prefab.md) | [作業の計画](17_Prefab/FR-PFB-03.md) FR-PFB-03: AC1 PASS（-tc=*Prefab* の Prefab instances are expanded with overrides）、AC2 PASS（Expanded prefab entity ids are the same on every load）、AC3 PASS（Missing prefab does not stop loading）。規約の警告 0 は PASS（Asset ビルド BUILD OK、警告なし。差分ビルドのため新規コンパイルの警告は未確認）。Runtime.Tests -tc=*Prefab* は 4 件 4 passed、assertions 54 passed。ファイルは変えていない。 | 検証済み |
| Prefab の作成 | FR-PFB-04 | [32_Prefab](../仕様書/エディタ/32_Prefab.md) | [作業の計画](17_Prefab/FR-PFB-04.md) AC1 PASS（PrefabCreatorTests 合格 9、失敗 0）、AC2 PASS（PrefabUiTests 合格 1 を 3 回連続で確認。前回 1 回の終了時の ElementNotEnabledException は再現せず、原因は未確定）。ビルド Editor.Core は BUILD OK (Debug)。ファイルは変更していない。 | 検証済み |
| Prefab の配置 | FR-PFB-05 | [32_Prefab](../仕様書/エディタ/32_Prefab.md) | [作業の計画](17_Prefab/FR-PFB-05.md) AC1 PASS（PrefabPlacementTests の DropOnHierarchy_CreatesInstanceUnderParent_UndoRemoves、Editor.Core ビルド OK、PrefabPlacementTests 6 件すべて成功）、AC2 PASS（DropOnSceneView_PlacesRootAtHitPoint）。未検証は無し。WPF の Editor 本体（MainWindow.xaml.cs の変更）のビルドと Editor.UiTests は今回の範囲外として回していない。ファイルは変更していない。 | 検証済み |
| インスタンスの表示 | FR-PFB-06 | [32_Prefab](../仕様書/エディタ/32_Prefab.md) | [作業の計画](17_Prefab/FR-PFB-06.md) AC1 PASS（PrefabDisplayTests.InstanceRows_HavePrefabState_PlainEntityDoesNot ほか計 7 件）、AC2 PASS（Select_SelectsSourcePrefabInProject）、AC3 PASS（PrefabUiTests.SelectingAnInstance_ShowsOpenSelectOverridesInTheInspector ほか計 2 件）。Editor.Core のビルドは BUILD OK (Debug)。 AC1 PASS（PrefabDisplayTests 合格 8、失敗 0）、AC2 PASS（同上）、AC3 PASS（PrefabUiTests 合格 2、失敗 0）。FR-PFB-06 の 3 条件すべて PASS。ビルド Editor.Core、Editor とも BUILD OK (Debug)。ファイルは変更していない。 | 検証済み |
| 上書きの記録と太字 | FR-PFB-07 | [32_Prefab](../仕様書/エディタ/32_Prefab.md) | [作業の計画](17_Prefab/FR-PFB-07.md) AC1 PASS（PrefabOverridesTests 12/12、EditingInstancePosition_RecordsOverride_UndoRemoves）、AC2 PASS（OnlyOverriddenRow_IsBold）、AC3 PASS（PrefabUiTests 3/3、EditingAnInstanceValue_MarksTheRowAsOverridden。ItemStatus で確認し、太字の描画自体は見ていない）。Editor.Core のビルドは OK（Debug）。ファイルは変えていない。 | 検証済み |
| 上書きの Apply と Revert | FR-PFB-08 | [32_Prefab](../仕様書/エディタ/32_Prefab.md) | [作業の計画](17_Prefab/FR-PFB-08.md) AC1 PASS（PrefabApplyRevertTests: ApplyProperty_WritesThePrefab_ClearsTheOverride_AndChangesTheOtherInstance）、AC2 PASS（RevertComponent_ClearsOnlyThatComponent）、AC3 PASS（ApplyAll_WritesEveryOverrideToThePrefab、RevertAll_DropsEveryOverride_AndLeavesThePrefabFile）、AC4 PASS（PrefabUiTests: OverridesList_ShowsTheChangedComponent）。C# 単体 10/10、UI 自動化 4/4。検証は worktree の未コミット変更の状態で実行（ファイルは変えていない）。 | 検証済み |
| Prefab Mode | FR-PFB-09 | [32_Prefab](../仕様書/エディタ/32_Prefab.md) | [作業の計画](17_Prefab/FR-PFB-09.md) AC1 PASS（PrefabStageTests.OpenAndBack）、AC2 PASS（AutoSaveOn）、AC3 PASS（AutoSaveOff_CloseWithChanges_DiscardKeepsFile）、AC4 PASS（PrefabUiTests.InspectorOpen_EntersPrefabMode）。ビルド Editor.Core と Editor は BUILD OK（Debug）。全体の RunTests.bat と Release は回していない。 AC1 PASS（PrefabStageTests、9 件成功）、AC2 PASS（同上、AutoSaveOn）、AC3 PASS（同上、AutoSaveOff）、AC4 PASS（PrefabUiTests、5 件成功）。直しが触った PrefabStage.cs と PrefabStageTests.cs は AC1〜4 の全部に関係するため、4 条件をすべて再実行した。Editor.Core のビルドは BUILD OK（Debug）。全体の Run-Tests.ps1 と Release は回していない。 | 検証済み |
| Unpack | FR-PFB-10 | [32_Prefab](../仕様書/エディタ/32_Prefab.md) | [作業の計画](17_Prefab/FR-PFB-10.md) AC1 PASS（Unpack_KeepsNestedInstances_AndValues_UndoRestores）、AC2 PASS（UnpackCompletely_LeavesNoInstances）。Editor.Core のビルドは OK（Debug）。PrefabUnpackTests 5 件すべて成功。 | 検証済み |
| 入れ子の Prefab | FR-PFB-11 | [32_Prefab](../仕様書/エディタ/32_Prefab.md) | [作業の計画](17_Prefab/FR-PFB-11.md) | 未着手 |
| Prefab Variant | FR-PFB-12 | [32_Prefab](../仕様書/エディタ/32_Prefab.md) | [作業の計画](17_Prefab/FR-PFB-12.md) | 未着手 |

## 作業の単位（D-PH-56）

- 単位 17-A（ブランチ `impl/17`）: FR-PFB-01 → 02 → 04 → 05 → 06 → 07 → 08 → 09 → 10 → 11 → 12。どれも `Editor/Editor.Core/Prefab/` を変え、シーンの PrefabInstance（FR-PFB-02）以降は前の要件の `PrefabInstanceBuilder` と `PrefabOverrides` の上に積むため、1 本で順に作る。
- 単位 17-B（ブランチ `impl/17b`）: ランタイムでの展開（FR-PFB-03）。`Runtime/Asset/PrefabExpander`、`Runtime/Asset/SceneFile`、`Runtime/Scene/SceneLoader.cpp`、`Tests/Runtime.Tests/Asset/` だけを変え、17-A と同じソースファイルを変えない。FR-PFB-02 のドキュメントの形が決まったら、17-A と並列に作れる。
- 重なり: 入れ子の Prefab（FR-PFB-11）と Prefab Variant（FR-PFB-12）は、17-B の `Runtime/Asset/PrefabExpander.cpp` と `Tests/Runtime.Tests/Asset/PrefabExpanderTests.cpp` も変える。17-B を先にマージしてから作る。
