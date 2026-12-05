# 26 Project

| 項目 | 内容 |
|---|---|
| 対象 | エディタ（Editor.exe、WPF）の Project パネルと、アセットの管理（GUID と `.meta`、ファイル監視とホットリロード、インポータ、検索）（FR-PRJ-01〜08） |
| 状態 | 確定（2026-11-21 に、未確定事項をすべて決めた。実装中に測るものは暫定値（案）で進める。[実装で確定すること](../実装で確定すること.md)） |
| 版 | v0.2（2026-11-20: マイルストーンの表記をなくした。2026-11-21: 未確定事項の決定を反映）（2026-11-22: GUID と .meta の対象に `.vrma` を足し、02_規約 と合わせた。読み込みの置き場所（Asset、RenderPipeline、RenderHardwareInterface）を決めた。DXC のコンパイルとワーカーの関係を足した。D-ENG-53）（2026-11-22: シーンのファイルの拡張子を `.scene` にし、`fileFormatVersion` を 2 にし、ヘッドレスのランタイムが `.meta` の無いアセットに当たったときの扱いと、VRM の `.meta` に MToon のマテリアルごとの上書きの値を持つことを足した。D-PH-15）（2026-11-22: Project での移動とリネームの画面の操作と、Scene のアセットの Inspector を決めた。D-EDT-18）（2026-11-22: Scene、Volume Profile、Material、Render Pipeline Asset の本体を JSON から Unity と同じ YAML にし、`.meta` のインポータを直した。Material（`.mat`）と Render Pipeline Asset（`.renderpipeline`）のファイルと、読み込みの置き場所を足した。D-ENG-59、D-ENG-60）（2026-11-22: 参照の `type`（2 と 3）の意味、114 の最上位の鍵、シーンの YAML を Asset が読むことを足した。D-ENG-61）（2026-12-05: フォルダツリーの見た目（字下げと補助線、展開の矢印、種類ごとのアイコン、選択とホバーの色）を足した。D-EDT-44）（2026-12-05: `.prefab` の種類と Prefab Variant の作成を [32_Prefab](32_Prefab.md) に書いた。D-EDT-45）（2026-12-05: アセット一覧のアイコンの大きさを変えるスライダー（FR-PRJ-08）を足した。D-EDT-47）（2026-12-05: 32 px を一覧の表示、既定を 64 px、1 px 刻み、保存先を `Project.json` にした。D-EDT-48） |
| 作成日 | 2026-11-20 |
| 出典 | docs/1次情報/草案/01_requirements.md §13（FR-PRJ）、03_decisions.md（D-ENG-10、D-SCOPE-11〜13、D-EDT-03、D-VOL-07、D-CNV-01）、04_open_issues.md と 06_confirmed_requirements.md §3.2（Q-EDT-10、Q-EDT-17）、未確認事項.md（U-02、U-03、U-04、U-11、U-12、U-15）、02_wireframes.md（S-04、S-06）、[決定記録.md](../../1次情報/決定記録.md)（D-ENG-53、D-PH-15、D-ENG-59、D-ENG-60、D-ENG-61、D-EDT-47、D-EDT-48）、作業の計画の決めたこと（[FR-PRJ-04](../../実装計画/06_PBRライティングと影/FR-PRJ-04.md)、[FR-PRJ-05](../../実装計画/03_エディタの土台とVolume/FR-PRJ-05.md)、[FR-EDT-09](../../実装計画/03_エディタの土台とVolume/FR-EDT-09.md)、[FR-TOON-07](../../実装計画/07_セルルック・スキニング・アニメーション/FR-TOON-07.md)）。2026-11-21 に、利用者が未確定事項の推奨（notes B、C の案を含む）を採用した（D-PH-10）。採用した中身は 3.5 節 |

## 1. 目的と範囲

VRM の `.meta` の `ModelImporter` の下に `vrmMaterialOverrides` を置く。各項目は `materialIndex`（glTF の `materials` の順）と `values`（変更した `VRMC_materials_mtoon` の項目名と D-ENG-61 (1) の形式の値）を持つ。テクスチャの項目の値は参照 `{fileID: 0, guid: <テクスチャの GUID>, type: 3}`（D-ENG-61 (4)）で、作り手が VRM の中のマテリアルのテクスチャを差し替えられる（FR-TOON-07、D-EDT-29、D-EDT-37）。

目的: プロジェクトのアセット（Scene、Volume Profile、Material、RenderPipelineAsset、テクスチャ、メッシュ（glTF、FBX）、VRM、`.vrma`）を、フォルダツリーと一覧で扱い、GUID と `.meta` で管理する。外部での変更をファイル監視で反映する（Unity の Project と同じ操作感）。

作る:

- フォルダツリー、アセット一覧、パンくず（FR-PRJ-01）
- ドラッグ＆ドロップ（FR-PRJ-02）
- ファイル監視と、シェーダ・Profile・テクスチャのホットリロード（FR-PRJ-03）
- アセットの新規作成（Scene、Volume Profile、Material）（FR-PRJ-04）
- GUID と `.meta`（FR-PRJ-05）
- インポータ: glTF（cgltf）、FBX（建物などの背景モデル。X-26-C。ufbx で読む。3.5 節）、テクスチャ（DirectXTex。DDS / PNG）（FR-PRJ-06）
- 名前と種類によるアセット検索（FR-PRJ-07）
- アセット一覧のアイコンの大きさのスライダーと、1 行に 1 アセットの一覧への切り替え（FR-PRJ-08）

作らない（出典: D-SCOPE-11、D-SCOPE-13、01_requirements.md §20）:

- サムネイル（D-SCOPE-11）。アイコンは種類ごとのものを出す
- インポート設定の編集、Project Settings（D-SCOPE-13。代わりに `.meta` を直接書き換える。代わりの手段は原文で提案）
- プラグイン（D-SCOPE-10）（Prefab は作る。D-SCOPE-15。[32_Prefab](32_Prefab.md)）

この仕様書で扱わない: 3D モデル（VRM）、モーション（.vrma）、屋外シーンの用意。1 プロンプトの実装とは別に、事前に用意する（U-15）。資材の仕様書は [43_資材](../キャラクター/43_資材.md)（この仕様書の範囲外）。

## 2. 要件

ファイル監視とホットリロード（FR-PRJ-03）、アセットの新規作成（FR-PRJ-04）、GUID と .meta（FR-PRJ-05）は、丸ごと Volume のコアと Inspector のあとに作る（未確認事項.md の U-02、03 の D-PH-08。2026-11-20）。範囲は狭めない。

Project のドラッグ＆ドロップ（FR-PRJ-02）はアセットを指すので、GUID と .meta（FR-PRJ-05）を前提にしているように読める。そのため、GUID と `.meta` を使う部分は、FR-PRJ-05 ができてから確かめる。

担当の分け方（2026-11-21、利用者の決定。2026-11-22 に D-ENG-53 で置き換えた）: DDS、PNG、glTF、FBX の読み込みは、最初（bindless とテクスチャ読み込み FR-RHI-04、glTF メッシュの簡易描画 FR-RHI-06）から Asset に置き、CPU のデータを返す。GPU への転送と GPU のリソースの解放は RenderPipeline が行い、RenderHardwareInterface は CPU のデータから GPU のリソースを作る API だけを持つ。そのため、読み込みは最初から「元ファイル → メモリ上の中間データ → GPU リソース」の 2 段に分かれている（X-26-A）。glTF・テクスチャのインポータ（FR-PRJ-06）は、これにサブアセットの一覧を出すこと、ノード構成の問い合わせ（Q-EDT-17）に答えること、FBX（X-26-C）を足す。（2026-11-21 の「RenderHardwareInterface の最小の経路を FR-PRJ-06 で 2 段に分ける」は、D-ENG-53 で置き換えた）

| 機能名 | 要件 | 優先度 | 受け入れ条件 | 出典 | ID |
| --- | --- | --- | --- | --- | --- |
| Project のフォルダツリーとアセット一覧 | フォルダツリーとアセット一覧（種類ごとのアイコン付き）、パンくず。フォルダツリーのツリーの見た目は、階層ごとの字下げと縦の補助線、子を持つ項目の展開の矢印、種類ごとのアイコン、選択とマウスを乗せた行のはっきりした色を持つ（D-EDT-44）。アイコンはフォルダとアセットの種類で選ぶ | 必須 | ViewModel テスト。UI 自動化: 子を持つフォルダに展開の矢印があり、ツリーと一覧の各項目に種類のアイコンが出る（D-EDT-44） | 01 FR-PRJ-01、D-EDT-44 | FR-PRJ-01 |
| Project のドラッグ＆ドロップ | ドラッグ＆ドロップ: Scene View に置く（FR-PLC-02）、Hierarchy に置く、Inspector のアセットフィールドに割り当てる | 必須 | Undo できる。統合テスト: ドロップに相当するメッセージを送り、エンティティが作られ、Undo で消える。UI 自動化（FlaUI）: Project から Hierarchy と Inspector のアセット欄への落とし方を、実際のマウス入力で確かめる。Scene View への落とし方は、「ランタイム画像の Scene View 表示」（FR-SV-01）の埋め込みの 4 点に従う（[23_SceneView.md](23_SceneView.md)） | 01 FR-PRJ-02、未確定事項 X-26-05 の推奨（2026-11-21、利用者の決定） | FR-PRJ-02 |
| ファイル監視とホットリロード | ファイル監視: 外部での追加・変更・削除を自動で反映する。シェーダ・Profile・テクスチャはホットリロードする。シェーダの監視と再コンパイルは「シェーダのホットリロードと PSO キャッシュ」（FR-RHI-05）の仕組みを使い、ここでは新しく作らない。エディタはシェーダの変更をランタイムへ送らない（再コンパイルを二重に起こさない）。監視の分担は 3.5 節 | 必須 | ファイルを書き換えて 1 秒以内に反映される。測り方は FR-RHI-05 と同じ: 書き換えた時刻（ファイルの最終更新時刻）から反映完了のイベントまでを 10 回測り、最大値が 1.0 秒以下で判定し、10 回の値をすべて記録する。ファイル監視の遅れで最大値が不安定なら中央値に替えるかは、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../実装で確定すること.md)）。シェーダは、FR-RHI-05 の仕組みがエディタ接続中も動くことを確かめる | 01 FR-PRJ-03、03 D-ENG-10、未確認事項 U-02、未確定事項 N-12、X-26-02 の推奨（2026-11-21、利用者の決定） | FR-PRJ-03 |
| アセットの新規作成 | アセットの新規作成（右クリック > Create）: Scene（拡張子 `.scene`。「シーンの保存と読み込み」（FR-EDT-09）と同じ）、Volume Profile（拡張子 `.volumeprofile`。[13_Volume.md](../描画/13_Volume.md) §3.2）、Material（拡張子 `.mat`。3.5 節。D-ENG-60）。どれも Unity と同じ YAML で書く（D-ENG-59） | 必須 | 作った直後に Inspector で編集できる。ViewModel と統合のテスト: Create の直後に、(a) 作ったアセットが選択され、(b) Inspector の ViewModel にそのアセットのプロパティが並び、(c) プロパティを 1 つ変えて保存し、読み込み直して値が完全一致する。Scene は Inspector に名前とパスだけを出す（編集するプロパティを持たない）ので、(b)、(c) は Volume Profile と Material で確かめ、Scene は (a) と作ったファイルの中身（Main Camera と Directional Light）を確かめる（D-EDT-18） | 01 FR-PRJ-04、未確認事項 U-02、未確定事項 X-26-04、X-13-05 の推奨（2026-11-21、利用者の決定）、作業の計画の決めたこと（FR-PRJ-04。D-PH-15）、D-ENG-59、D-ENG-60 | FR-PRJ-04 |
| GUID と .meta | GUID と `.meta`（サイドカー）。対象は Scene、VolumeProfile、Material、RenderPipelineAsset、テクスチャ、メッシュ（glTF、FBX。FBX は ModelImporter）、VRM（読み込みは FR-TOON-01）、`.vrma`（検索の種類は `t:AnimationClip`。D-ENG-53）。`.meta` の中身、GUID の表記、`.meta` が無いときと GUID が重なったときの扱いは 3.5 節。`fileFormatVersion` は Unity の今の `.meta` と同じ 2。ヘッドレスのランタイムが `.meta` の無いアセットに当たったときは、そのアセットを表に載せず、警告をログに書き、そのアセットを GUID で指す参照は「見つからない」として扱う。VRM の `.meta` には、Inspector で編集した MToon の値を、マテリアルごとの上書きの値として持つ（`.vrm` は書き換えない。「MToon マテリアルの Inspector」FR-TOON-07）。Project の画面での移動とリネームは Unity と同じ形: リネームは F2 か右クリック > Rename で一覧の名前をその場で編集し（Enter で確定、Esc でやめる）、移動はアセットをフォルダツリーか一覧のフォルダへドラッグする。行き先に同じ名前があるときは操作をやめて Console に警告を出す。Undo の対象にしない（D-EDT-18）。3.7 節 | 必須 | 移動やリネームのあとも GUID が変わらない（CPU テスト）。対象は、(1) エディタの Project での移動・リネーム（`.meta` も一緒に動かす）と、(2) 外部で `.meta` と一緒に移動したとき。外部で `.meta` を置き去りにした移動は、削除と新規として扱う（Unity と同じ。GUID が変わってよい） | 01 FR-PRJ-05、03 D-ENG-10、未確認事項 U-02、未確定事項 X-26-06 の推奨（2026-11-21、利用者の決定）、D-ENG-53、作業の計画の決めたこと（FR-PRJ-05、FR-TOON-07。D-PH-15） | FR-PRJ-05 |
| glTF・テクスチャのインポータ | インポータ: glTF（cgltf。読み込み時に Z と巻き順を反転）、テクスチャ（DirectXTex。DDS / PNG）。**FBX（建物などの背景モデル）も読み込めるようにする（X-26-C）**。FBX のパーサ（ufbx）、座標系、対応範囲は 3.5 節 | 必須 | glTF: Sponza の画像テスト。FBX: KayKit の同じモデルの FBX 版（CC0）を `Tests/` に 1〜2 個置き、変換後の頂点数、大きさ（AABB）、テクスチャが glTF 版と一致する（CPU テスト） | 01 FR-PRJ-06、03 D-CNV-01、利用者の指示（2026-11-20）X-26-C、未確定事項 P-26-01〜04 の推奨（2026-11-21、利用者の決定） | FR-PRJ-06 |
| Project の検索 | 検索: 検索ボックスに入れた文字を名前に含むアセットを、フォルダをまたいで一覧に出す。`t:Material` のように書くと、アセットの種類で絞り込む（D-SCOPE-12）。`t:` に使える種類名は 3.5 節 | 必須 | 絞り込み結果の ViewModel テスト（名前、種類、両方） | 01 FR-PRJ-07 | FR-PRJ-07 |
| Project のアイコンの大きさ | アセット一覧の下に、アイコンの大きさを変えるスライダーを置く。幅は 32〜96 px。スライダーは 1 px 刻みで動く。左端の 32 px は 1 行に 1 アセットの一覧の表示で（Unity と同じ）、33〜96 px はアイコンの表示。既定は 64 px。選んだ大きさは、エディタの設定のファイル `Project.json`（`GameView.json` と同じ置き場と形。EditorSettingsPaths に足す）に保存し、次の起動で同じ大きさで開く（D-EDT-47 (1)、D-EDT-48 (3)(5)(6)(7)） | 必須 | (1) ViewModel テスト（C# の L1）: 大きさは 32〜96 px の範囲に収まり、範囲の外の値は端に寄せ、小数は 1 px に丸める。32 px では一覧の表示、33〜96 px ではアイコンの表示になる。既定は 64 px。(2) 保存と読み込みの往復テスト（C# の L1）: 大きさを変えて `Project.json` に保存し、新しい ViewModel で読み込むと同じ大きさになる。保存のファイルが無いときと壊れているときは 64 px で開く。(3) UI 自動化（FlaUI。本物の入力は使わない）: Project パネルのスライダーの値を RangeValue パターンで変えると、アセット一覧の項目のアイコンの大きさが変わり、左端にすると 1 行に 1 アセットの一覧になる。エディタを閉じて起動し直すと、スライダーの値が同じになる | D-EDT-47、D-EDT-48（2026-12-05、利用者の決定） | FR-PRJ-08 |

優先度は、01 に FR 単位の優先度が無いため、D-SCOPE-14 と U-09 に従い、すべて「必須」とした（FR-PRJ には任意・ストレッチ項目が無い）。

FR-PRJ-04 で同名のアセットがあるときは、拡張子の前に空白と未使用の最小の正整数を付ける。例は `New Material 1.mat`。（D-DOC-105）

`Assets/Settings/` に複数の `.renderpipeline` があれば、大文字小文字を区別しない序数順で最初のファイルを使い、警告を出す。既定名は `DefaultPipeline.renderpipeline`、同じフォルダの `DefaultVolumeProfile.volumeprofile` を指す（FR-INS-09）。（D-DOC-121）

## 3. 決定事項

### 3.1 03_decisions.md の決定

| ID | 決定（原文） | 出典 |
|---|---|---|
| D-ENG-10 | アセットは GUID ＋ サイドカーの `.meta`（Unity と同じ方式）。Scene と Profile は JSON。ファイル監視でシェーダ・Profile・テクスチャをホットリロードする。「Scene と Profile は JSON」は D-ENG-59 で置き換えた（Unity と同じ YAML。3.6 節） | 03 §4、11-18 |
| D-ENG-11 | `.meta` の形式、項目、サブアセットの指し方は、Unity の `.meta` を手本にする。Project に関わる細目は 3.5 節。Unity と変える点は [02_規約.md](../基盤/02_規約.md) | 03 §4、11-20 |
| D-ENG-12 | `.meta` のファイルの形式は YAML（Unity と同じ）。YAML のライブラリは、C++ が rapidyaml（D-ENG-14）、C# が VYaml（D-ENG-15） | 03 §4、11-20 |
| D-ENG-13 | `.meta` は、エディタ（C#）とランタイム（C++）の両方が読む。書くのはエディタだけ。C++ で YAML を読むライブラリは rapidyaml（D-ENG-14） | 03 §4、11-20 |
| D-VOL-07（Project 側） | Profile は JSON のアセット。共有アセットなので、変更は同じ Profile を使う別シーンにも反映される。（原文の例の JSON は `"type": "VolumeProfile"`、`"guid": "6f1c2a9e-..."`、`"components": [...]` の形。全文は [13_Volume.md](../描画/13_Volume.md)。ハイフン付きの GUID は例で、表記を決めたものではない。表記は 3.5 節）。「JSON のアセット」は D-ENG-59 で置き換えた（Unity と同じ YAML。例は [13_Volume.md](../描画/13_Volume.md) §3.1） | 03 §8、11-18 |
| D-CNV-01（インポータ側） | 座標系は左手系・Y-up・メートル。glTF（右手系）は読み込み時に Z を反転し、巻き順も反転する。スキンの逆バインド行列にも同じ変換をかける | 03 §5、11-18（スキンは 11-19） |
| D-ENG-05（インポータ側） | ライブラリ: D3D12 Memory Allocator、DirectXTex、cgltf ＋ meshoptimizer、EnTT、nlohmann/json、doctest、WinPixEventRuntime（任意で Tracy）。2026-11-21: FBX のパーサとして ufbx を足す（3.5 節） | 03 §4、11-18 |
| D-EDT-03 | シーン・Undo・保存のデータはエディタ側（C#）が持つ。シーンのファイルを書くのはエディタだけで、ランタイムは同じファイルを読める（ヘッドレスの画像テスト用） | 03 §12、11-19（同日に変更） |
| D-SCOPE-11 | サムネイルは作らない（ほか、自動保存、矩形選択など） | 03 §2、11-19 |
| D-SCOPE-12（Project 側） | Hierarchy と Project の検索を作る。名前の一部と、種類（`t:Light` など）で絞り込む。（原文は、絞り込み方を「提案」としている。2026-11-21 に、FR-PRJ-07 の本文（名前の一部、`t:Material` 形式）を確定とした。3.5 節） | 03 §2、11-19 |
| D-SCOPE-13（Project 側） | インポート設定の編集、Project Settings、スタックトレースからソースを開く、表示・選択ロックの切替などは作らない。代わりに、インポートの設定は `.meta` を直接書き換える（代わりの手段は提案） | 03 §2、11-19。「代わりの手段」は原文で提案。確定は「作らない」の部分 |
| D-SCOPE-10 | Prefab、複数シーンの同時編集、プラグインなどは作らない | 03 §2、11-19（同日に変更） |
| D-EDT-12（アセットに関わる部分） | ドラッグしたモデルは、深度から求めたカーソル下の面に置く。プリミティブ（Cube / Sphere / Plane）をエンジンに内蔵する。Prefab、ペイントや散布による大量配置、地形は作らない（配置の詳細は [28_配置.md](28_配置.md)） | 03 §12、11-19 |
| D-TOON-01 | モデルは VRM を使い、MToon（`VRMC_materials_mtoon` 1.0）を実装の目標にする。VRM は glTF 2.0 ベースなので glTF の読み込み（FR-RHI-06）を拡張すれば読める | 03 §11、11-19 |

### 3.2 04 の決定済み項目（06 §3 の記載。利用者が推奨案の採用を指示した）

| ID | 決定 | 出典 |
|---|---|---|
| Q-EDT-17 | アセットの読み込みをどちらが持つか。ランタイムだけが元ファイル（glTF / VRM / テクスチャ）を読む。エディタは GUID と `.meta` と一覧を扱う。モデルを置くときのノード構成は、ランタイムに問い合わせて受け取る（04 の記述） | 04_open_issues.md、06 §3.2 |
| Q-EDT-10 | アイコン。オープンなアイコンセットを 1 つ選び、ライセンスを確かめて統一する。Unity のアイコンは使わない（NFR-08）。アセットの種類ごとのアイコンにも使う | 04、06 §3.2 |

### 3.3 未確認事項.md で利用者が決めたこと（2026-11-20）

| ID | 決定 | 出典 |
|---|---|---|
| U-02 | FR-PRJ-03〜05 を、Volume のコアと Inspector のあとに作る。範囲は狭めない（PRJ-05 は Scene・メッシュ・テクスチャの GUID も含むが、丸ごとあとに作る） | 未確認事項 U-02、03 D-PH-08 |
| U-04、D-CNV-07 | エンティティ ID はエディタが発番する GUID。アセットの GUID（FR-PRJ-05）とは、形式は同じ（128bit）で、別々の表で管理する。参照には、指す先の種類を一緒に書く | 未確認事項 U-04、03 §5（11-20） |
| U-11（全体送り直し） | 全体送り直しでは、読み込み済みのアセットを保持し、エンティティだけ作り直す（アセットの参照管理が要る）。シーン JSON に `schemaVersion` を持たせ、古い版は読み込み時に移行する。`schemaVersion` は D-ENG-59 で、ドキュメントごとの `serializedVersion` に置き換えた | 未確認事項 U-11（方針の決定 2、3）、D-ENG-59 |
| U-12 | ランタイムが止まっている間は、データの編集と保存だけ許す。モデルの配置や深度からのピッキングなど、ランタイムの協力が要る操作は無効にし、「ランタイムを起動してください」と表示する。Q-EDT-17 は変えない。Project の新規作成、ファイル監視、一覧と `.meta` の更新は停止中も動く（3.5 節） | 未確認事項 U-12（決定の行） |
| U-15 | 3D モデル（VRM）、モーション（.vrma）、屋外シーンの用意は、1 プロンプトの実装とは別に事前に行う。資材の仕様書（md）を別に作る（[43_資材](../キャラクター/43_資材.md) として作成。2026-11-20）。Project の最上位は、リポジトリ直下の `Assets/`（D-AST-05） | 未確認事項 U-15 |
| U-03（検証方法） | 目視はなるべくしない。数値の条件に替え、替えられないものだけ L3 に残す。UI 自動化を導入する。2026-11-21: 道具は FlaUI（MIT）。xUnit から本物の Editor.exe を起動して操作する。範囲は部品の有無、名前、並び、有効・無効、パネル内の操作（画素は比べない）。置き場は `Tests/Editor.UiTests/`（L2）。Project で UI 自動化に載せるのは、Hierarchy と Inspector のアセット欄への落とし方（FR-PRJ-02）だけ | 未確認事項 U-03-1、6。道具、範囲、置き場は未確定事項 P-40-01 の推奨（2026-11-21、利用者の決定） |

### 3.4 アセットの内部形式（利用者の指示、2026-11-20）

| ID | 決定 | 出典 |
|---|---|---|
| X-26-A | 元ファイルを内部形式へ変換する取り込み工程（インポータの出力形式）は、当面作らない。Q-EDT-17 のとおり、ランタイムが元ファイル（glTF / VRM / テクスチャ）を直接読む。ただし、読み込みは「元ファイル → メモリ上の中間データ → GPU リソース」の 2 段に分ける（パーサが GPU のバッファを直接作らない）。アセットは GUID で参照する（D-ENG-10） | 利用者の指示（2026-11-20 のセッション）。Q-EDT-17 は変えない |
| X-26-B | 内部形式の導入は、次のどれかが起きたときに検討する: 読み込みの遅さが作業の妨げになった（測ってから判断する）、FBX など別の入力形式を扱うことになった、VRAM のためにテクスチャを圧縮して持ちたくなった | 同上。目安であり、期限や数値の基準ではない。「FBX を扱うことになった」は X-26-C で起きた。2026-11-21: 実装中は内部形式を入れずに元ファイルを直接読み、テスト用の FBX と Sponza の読み込み時間を記録する。内部形式を入れるかは、記録を見て最後の人の確認で決める（[実装で確定すること](../実装で確定すること.md)） |
| X-26-C | 建物などの背景モデルを配置できるように、**FBX を対応する入力形式に加える**。glTF と同じく、Project に並べ、GUID と `.meta` で管理し、Scene View に置ける | 利用者の指示（2026-11-20 のセッション）。パーサ、座標系、対応範囲は 3.5 節、受け入れ条件は FR-PRJ-06（2026-11-21） |

### 3.5 2026-11-21 に決めたこと（未確定事項の推奨。利用者の決定。D-PH-10）

| 項目 | 決定 | 出典 |
|---|---|---|
| シェーダのホットリロードの担当 | 「シェーダのホットリロードと PSO キャッシュ」（FR-RHI-05）が、ランタイムのファイル監視（`FileWatcher`）とシェーダの再コンパイルを持つ。ファイル監視とホットリロード（FR-PRJ-03）は、エディタの監視（一覧、`.meta`、ドキュメントの外部変更）と、Profile・テクスチャの反映を足す。シェーダは FR-PRJ-03 では新しく作らず、FR-RHI-05 の仕組みがエディタ接続中も動くことを確かめるだけにする（[10_RHI.md](../描画/10_RHI.md)） | 未確定事項 X-26-02 の推奨。2026-11-21、利用者の決定 |
| 誰がファイルを監視するか | ソースのアセット（テクスチャ、glTF、HLSL）は、ランタイムが監視して自分で読み直す（内容の指紋が前回と同じなら飛ばす）。ドキュメント（シーン、Profile、Material）と `.meta` と一覧は、エディタが監視し、外部の変更を編集として取り込んでメッセージで届ける。接続中、ランタイムはドキュメントを監視しない。接続していないとき（ヘッドレス）は、ランタイムがドキュメントも監視する。エディタは、自分が書いたファイルの変更を無視する | 未確定事項 X-26-02 の推奨（notes C §10.2）。2026-11-21、利用者の決定 |
| `.meta` の中身 | Unity の `.meta` と同じ形（YAML）: `fileFormatVersion`、`guid`、種類ごとのインポータの節（`TextureImporter`、`ModelImporter` など。インポート設定はここを直接書き換える）、サブアセットの ID の表。Unity と変える点は [02_規約.md](../基盤/02_規約.md) | 未確定事項 X-26-06 の推奨。2026-11-21、利用者の決定 |
| GUID の表記 | Unity と同じ、小文字の 16 進 32 桁（ハイフンなし）。シーンと Profile の本体（D-ENG-59 で JSON から YAML に置き換えた）も同じ表記にする。D-VOL-07 の `"6f1c2a9e-..."` は例で、表記を決めたものではない | 未確定事項 X-26-06 の推奨（D-ENG-11 は D-VOL-07 より新しい）。2026-11-21、利用者の決定 |
| `.meta` が無いとき、GUID が重なったとき | Unity と同じ。`.meta` が無いファイルを見つけたら、エディタが新しい GUID で `.meta` を作る。`.meta` ごとコピーされて GUID が重なったら、あとから見つけた方に新しい GUID を振り直し、Console に警告を出す | 未確定事項 X-26-06 の推奨。2026-11-21、利用者の決定 |
| 検索の絞り込み方（D-SCOPE-12 の「提案」） | FR-PRJ-07 の本文（名前の一部、`t:Material` 形式）を確定とする（[24_Hierarchy.md](24_Hierarchy.md) の検索と同じ扱い） | 未確定事項 X-26-07 の推奨。2026-11-21、利用者の決定 |
| `t:` に使える種類名 | Unity と同じく、アセットの型名を、大文字小文字を区別せずに使う: `t:Scene`、`t:VolumeProfile`、`t:Material`、`t:RenderPipelineAsset`、`t:Texture2D`（`t:Texture` でも当たる）、`t:Model`（glTF、FBX）、`t:Mesh`（サブアセット）、`t:VRM`、`t:AnimationClip`（`.vrma`） | 未確定事項 X-26-07 の推奨。2026-11-21、利用者の決定。`t:AnimationClip` は D-ENG-53 |
| FBX のパーサ | ufbx を使う（単一ファイルの C ライブラリ。ほかのライブラリと同じく `External/` にサブモジュールで置く）。採用の前にライセンスを確かめ、NFR-08 の台帳に載せる。D-ENG-05 の一覧に足す | 未確定事項 P-26-01 の推奨。2026-11-21、利用者の決定 |
| FBX の座標系、単位、軸 | 読み込むときに、ファイルの上方向の軸、座標系の向き、単位を読み、左手系・Y-up・メートルにそろえる（ufbx の軸と単位の変換の設定を使う）。座標系を反転するときは、巻き順も反転する。結果は D-CNV-01 と同じ規則になる | 未確定事項 P-26-02 の推奨。2026-11-21、利用者の決定 |
| FBX の対応範囲 | 静的メッシュ、ノード階層、マテリアルの基本（拡散色と拡散テクスチャを baseColor に、ほかは既定値）、外部テクスチャの参照と埋め込みテクスチャ。ASCII とバイナリの両方。スキンとアニメーションは対象外（キャラクターは VRM で読む） | 未確定事項 P-26-04 の推奨。2026-11-21、利用者の決定 |
| FBX のテスト用のファイル | KayKit の同じモデルの FBX 版（CC0）を `Tests/` に 1〜2 個置く（`Assets/` には置かない。D-AST-05）。正解は glTF 版から機械で決まるので、golden の承認は要らない | 未確定事項 P-26-03 の推奨。2026-11-21、利用者の決定 |
| FBX の中の複数メッシュの指し方 | Unity と同じく、アセットの GUID と、`.meta` に持つファイル内の ID（fileID）の組で指す。glTF と同じ規則 | D-ENG-11（未確定事項 P-26-04 の論点 3 を、この決定で消した） |
| ランタイム停止中の Project | 停止中も動く: 新規作成（Scene、Profile、Material は、エディタが YAML のファイルを書く。D-ENG-59）、エディタ側のファイル監視、一覧と `.meta` の更新（データの編集として許す。U-12）。ソースのアセットの読み直しは、ランタイムを起動したときに行う | 未確定事項 26 の U-12 の項目の推奨。2026-11-21、利用者の決定 |
| Project の最上位のフォルダ | リポジトリ直下の `Assets/` を Project の最上位にする | D-AST-05（未確定事項 26 の U-15 の項目を、この決定で消した） |
| アセットの本体の形式 | Scene、Volume Profile、Material、Render Pipeline Asset の本体は、Unity と同じ YAML（外枠、シーンの組み立て、項目の名前は [02_規約.md](../基盤/02_規約.md) §3.4）。`.meta` のインポータは Unity と同じく、Scene は `DefaultImporter`、Volume Profile、Material、Render Pipeline Asset は `NativeFormatImporter`（`mainObjectFileID` を持つ） | D-ENG-59（決定記録（11-22）。2026-11-22 に足した） |
| Material のファイル | Unity と同じ `.mat`。主のオブジェクトは `--- !u!21 &2100000` で、`m_Name`、`m_Shader`（`{fileID, guid, type}`）、`m_SavedProperties` の下に `m_TexEnvs`（プロパティ名ごとに `m_Texture`、`m_Scale`、`m_Offset`）、`m_Floats`、`m_Colors` を持つ。プロパティ名は Unity の URP の Lit と同じ（`_BaseMap`、`_BaseColor`、`_Metallic`、`_Smoothness` など）。内蔵のシェーダ（Lit、MToon など）には、エンジンで決めた固定の GUID を振る | D-ENG-60（決定記録（11-22）。2026-11-22 に足した） |
| Render Pipeline Asset のファイル | `.renderpipeline`（Unity は汎用の `.asset` だが、Project の一覧は拡張子で種類を決める（FR-PRJ-01）ので、`.volumeprofile` と同じく専用にする）。主のオブジェクトは 114 の `&11400000` で、最上位の鍵は `MonoBehaviour:`（D-ENG-61 (3)）、型名を `m_TypeName` に持つ。項目は [25_Inspector.md](25_Inspector.md) の S-10 の並び | D-ENG-60、D-ENG-59、D-ENG-61（決定記録（11-22）。2026-11-22 に足した） |
| Material と Render Pipeline Asset の読み込み | Asset が CPU のデータ（`LitMaterialDesc` と同じ形の構造体）を返し、RenderPipeline がそれを受け取る（Asset は Core だけを参照する。[project-structure.md](../../project-structure.md)） | D-ENG-60（決定記録（11-22）。2026-11-22 に足した） |
| 参照の `type` | アセットの本体の中の参照 `{fileID, guid, type}` の `type` は、2 が本体が YAML のアセット（Scene、Volume Profile、Material、Render Pipeline Asset）、3 がインポートしたアセット（テクスチャ、モデル、VRM、`.vrma`）。Unity と同じ | D-ENG-61 (4)（決定記録（11-22）。2026-11-22 に足した） |
| glTF のサブアセットの fileID | Unity と同じ並びで振る: Mesh は 4300000 + 2n、Material は 2100000 + 2n（n は glTF の `meshes`、`materials` の番号）。テストのデータ（`Tests/Data/` の下）の `.meta` は、実装者かテストのコードが、エディタと同じ形で書いてよい（D-ENG-13 の例外） | D-ENG-74（決定記録（11-23）。D-PH-37 のおすすめの案） |
| シーンの読み込み | シーンの YAML は Asset が読んで CPU のデータを返し、Scene がそれでワールドを作る（Material と同じ分担。[project-structure.md](../../project-structure.md)） | D-ENG-61 (8)（決定記録（11-22）。2026-11-22 に足した） |

### 3.6 2026-11-22 の決定（決定記録）

| ID | 決定 | 出典 |
|---|---|---|
| D-ENG-53 | (1) 「GUID と .meta」（FR-PRJ-05）の対象に `.vrma`（検索の種類は `t:AnimationClip`）と FBX（ModelImporter）を含める（26_Project と [02_規約.md](../基盤/02_規約.md) を合わせる）。(2) DDS、PNG、glTF、FBX の読み込みは、最初から Asset に置き（FR-RHI-04、FR-RHI-06 から）、CPU のデータを返す。GPU への転送と GPU のリソースの解放は RenderPipeline が行い、RenderHardwareInterface は CPU のデータから GPU のリソースを作る API だけを持つ（§2 の「RenderHardwareInterface の最小の経路を FR-PRJ-06 で 2 段に分ける」を置き換える）。(3) DXC のコンパイルは RenderHardwareInterface に触らないので、ワーカーで行ってよい。PSO の作成と差し替えはメインスレッドで行う（D-ENG-09 の補足） | 決定記録（11-22） |
| D-ENG-59 | D-ENG-10 と D-VOL-07 の「JSON」を置き換え、アセットの本体（Scene、Volume Profile、Material、Render Pipeline Asset）を Unity と同じ YAML にする。拡張子は今のまま（`.scene`、`.volumeprofile`）。`.meta` のインポータは、Scene が `DefaultImporter`、ほかは `NativeFormatImporter`（3.5 節）。テストシーンは `Tests/Scenes/<名前>.scene` | 決定記録（11-22） |
| D-ENG-60 | Material は `.mat`、Render Pipeline Asset は `.renderpipeline`。中身と読み込みの置き場所は 3.5 節 | 決定記録（11-22） |
| D-ENG-61（該当部分） | D-ENG-59 の YAML の細部を Unity と同じにする。この仕様書に関わるもの: 114 の最上位の鍵は `MonoBehaviour:`、参照の `type` は 2 が本体が YAML のアセット、3 がインポートしたアセット、シーンの YAML は Asset が読んで CPU のデータを返し、Scene がワールドを作る（3.5 節）。ほかの細部は [02_規約.md](../基盤/02_規約.md) §3.4 | 決定記録（11-22） |

### 3.7 2026-11-22 の決定（作業の計画の決めたこと。D-PH-15）

| ID | 決定 | 出典 |
|---|---|---|
| D-PH-15（該当部分） | 作業の計画の「確認したいこと」を、おすすめの案で決めた。この仕様書に関わるもの: (1) シーンのファイルの拡張子は `.scene`（FR-EDT-09、FR-PRJ-04。テストシーンは D-TST-09 のとおり `Tests/Scenes/<名前>.json` のままで、中身は同じ形。テストシーンの `<名前>.json` は D-ENG-59 で `<名前>.scene` に置き換えた）。(2) `.meta` の `fileFormatVersion` は、Unity の今の `.meta` と同じ 2（FR-PRJ-05）。(3) ヘッドレスのランタイムが `.meta` の無いアセットに当たったときは、表に載せず、警告をログに書く。そのアセットを GUID で指す参照は「見つからない」として扱う（FR-PRJ-05。エディタが `.meta` を作る 3.5 節の扱いは変えない）。(4) 編集した MToon の値は、`.vrm` を書き換えず、VRM の `.meta` にマテリアルごとの上書きの値として保存する。書くのは保存の操作のとき（[25_Inspector.md](25_Inspector.md) §3.4 と同じ扱い。FR-TOON-07） | 決定記録（11-22）、作業の計画の決めたこと（FR-PRJ-04、FR-PRJ-05、FR-EDT-09、FR-TOON-07）。利用者の指示（2026-11-22）:「これからはすべておすすめどおりで決めて、ループしてほしい」 |
| D-EDT-18（該当部分） | (4) Project の画面に、移動とリネームの操作を Unity と同じ形で足す（FR-PRJ-05。F2 か右クリック > Rename、フォルダへのドラッグ。同じ名前があればやめて Console に警告。Undo の対象にしない。確かめ方は ViewModel の CPU テスト）。(5) Scene のアセットは Inspector に名前とパスだけを出す。アセットの新規作成（FR-PRJ-04）の (b)、(c) は Volume Profile と Material で確かめる | 決定記録（11-22） |

### 3.8 2026-12-05 の決定（決定記録）

| ID | 決定 | 出典 |
|---|---|---|
| D-EDT-47（該当部分） | (1) Project のアセット一覧の下に、アイコンの大きさを変えるスライダーを置く。幅は 32〜96 px。左端まで下げると、1 行に 1 アセットの一覧に切り替わる（Unity と同じ）。選んだ大きさは、エディタを閉じても覚えておく。(4) Hierarchy と Project のツリーの展開の矢印の背景は [22_エディタ共通.md](22_エディタ共通.md) の「ツリーの展開の矢印の背景」 | 決定記録（12-05）。利用者の発言:「5は推奨どおり」（推奨は 32〜96 px、左端で一覧に切り替え。大きさを覚えておくことは、推奨が無かったため Unity と同じにした） |
| D-EDT-48（該当部分） | D-EDT-47 (1) の作り方を決めた。(3) スライダーの左端の 32 px を一覧の表示にし、アイコンの表示は 33〜96 px。(5) 既定は 64 px。設定のファイルが無いときと壊れているときも 64 px。(6) スライダーは 1 px 刻み。(7) 設定のファイル `Project.json` を、`GameView.json` と同じ形で EditorSettingsPaths に足す。ほかの項目は [22_エディタ共通.md](22_エディタ共通.md) | 決定記録（12-05）。利用者の発言:「32 を一覧にする (Recommended)」「全部おすすめどおり (Recommended)」 |

## 4. 画面

02_wireframes.md の画面 ID: S-06（Project と Console。Project の部分）、S-04（ドラッグ＆ドロップでの配置）。Console は [27_Console.md](27_Console.md)。

### S-06 Project

```text
+--------------------------------------------------------------------------------------+
| [Project] [Console] [Rendering Debugger]                                             |
+-------------------------+------------------------------------------------------------+
| v Assets                | Assets > Profiles   [Search           ] [+ Create v]       |
|   > Scenes              |                                                            |
|   v Profiles            | [profile]          [profile]          [profile]            |
|   > Materials           | GlobalVolume       Interior           Hall_Box             |
|   > Models              |                                                            |
|   > Textures            |                                                            |
|   > Shaders             |                                                            |
+-------------------------+------------------------------------------------------------+
```

- 左がフォルダツリー、右が選んだフォルダの中身。上にパンくず、検索欄、Create（Scene / Volume Profile / Material）。検索すると、フォルダをまたいで一致したアセットを出す（FR-PRJ-07）。
- アセットは Scene View、Hierarchy、Inspector のアセットフィールドへドラッグできる。
- 外部での追加・変更・削除は自動で反映する（FR-PRJ-03）。サムネイルは作らない（D-SCOPE-11）。

### S-04 ドラッグ＆ドロップでの配置

```text
 Project                          Scene View
+--------------------+           +--------------------------------------------+
| > Models           |           |                                            |
|   [Sponza.gltf]    |---drag--->|            (cursor)                        |
|   [Avatar.vrm]     |           |               |  depth under the cursor    |
+--------------------+           |               v                            |
                                 |  ==========[ placed here ]========= floor  |
                                 |                                            |
                                 +--------------------------------------------+
```

- Project のモデル（glTF。VRM の読み込み（FR-TOON-01）ができたあとは VRM も）を Scene View にドラッグすると、カーソルの下の面に置く。位置は深度から求める（FR-PLC-02）。何も無い所では注視点までの距離に置く。
- glTF のノード階層は、エンティティの親子として Hierarchy に並ぶ。
- Hierarchy にドロップしても作れる。

### 画面のつながり（02 §2 から、Project に関わる部分）

- ドラッグ＆ドロップ: Project → Scene View（面に置く）、Project → Hierarchy（作る）、Project → Inspector のアセットフィールド（割り当てる）、Hierarchy の中（親子と順番を変える）。

## 5. 他の仕様書への依存

- [01_概要と範囲.md](../基盤/01_概要と範囲.md): 範囲、完成の定義
- [02_規約.md](../基盤/02_規約.md): 座標系の変換（D-CNV-01。glTF 読み込み時）
- [10_RHI.md](../描画/10_RHI.md): glTF のメッシュ・マテリアル、テクスチャの読み込み（FR-RHI-04、05、06）、シェーダのホットリロード（FR-RHI-05）
- [13_Volume.md](../描画/13_Volume.md): VolumeProfile のファイル（Unity と同じ YAML。FR-VOL-02）
- [16_セルルックとスキニング.md](../キャラクター/16_セルルックとスキニング.md): VRM の読み込み（FR-TOON-01）
- [17_アニメーションと時刻.md](../キャラクター/17_アニメーションと時刻.md): `.vrma` の読み込み（FR-ANIM-01）。Project にアセットとして並ぶ
- [20_ECS.md](../基盤/20_ECS.md): エンティティ ID と GUID（U-04）
- [21_通信と同期.md](21_通信と同期.md): アセット表と全体送り直しでのアセットの保持（U-11）、ランタイム停止時の動作
- [22_エディタ共通.md](22_エディタ共通.md): シーンの保存と読み込み（FR-EDT-09。GUID と `.meta` を含む）
- [24_Hierarchy.md](24_Hierarchy.md): Hierarchy へのドロップ
- [25_Inspector.md](25_Inspector.md): アセット参照のフィールド（FR-INS-07）、Material、Render Pipeline Asset の Inspector
- [28_配置.md](28_配置.md): Scene View へのドロップ（FR-PLC-02）
- [40_検証.md](../品質/40_検証.md): ViewModel テスト、UI 自動化（FlaUI）、`test_sponza`
- [41_非機能.md](../品質/41_非機能.md): NFR-08（権利。3D モデルは利用条件を確かめたものだけを使う）

## 6. 未確定事項

未確定の項目は無い（2026-11-21 にすべて決め、未確定事項のファイルを消した）。
