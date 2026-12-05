# 32 Prefab

| 項目 | 内容 |
|---|---|
| 対象 | エディタ（Editor.exe、WPF）とランタイムの Prefab。作成、配置、インスタンスの表示、上書きの記録と Apply / Revert、Prefab Mode、Unpack、入れ子の Prefab、Prefab Variant、`.prefab` とシーンの PrefabInstance のファイルの形、ランタイムでの展開（FR-PFB-01〜12） |
| 状態 | 確定（未確定の項目は無い） |
| 版 | v0.2（2026-12-05: 新しく作った。D-SCOPE-15、D-EDT-45、D-EDT-46）（2026-12-05: Prefab を指す参照の `type` を 3 にした。D-ENG-78） |
| 作成日 | 2026-12-05 |
| 出典 | [決定記録](../../1次情報/決定記録.md)（D-SCOPE-15、D-EDT-45、D-EDT-46、D-ENG-59、D-ENG-61、D-ENG-62、D-EDT-03）。草案 01、02 に、この機能の要件と画面は無い（草案 03 の D-SCOPE-10 は Prefab を作らないとしていたが、D-SCOPE-15 が Prefab だけを置き換えた） |

## 1. 目的と範囲

Unity と同じ Prefab を作る（D-SCOPE-15）。操作とファイルの形は Unity と同じにする（D-EDT-45）。エンティティのまとまりを `.prefab` のアセットにし、シーンに何度でも置き、元の Prefab を変えるとすべてのインスタンスに反映する。インスタンスごとの違いは上書き（オーバーライド）として持つ。

### 作る

- 作成: Hierarchy のエンティティを Project へドラッグして `.prefab` を作る。元のエンティティはその Prefab のインスタンスになる（D-EDT-45）。
- 配置: Project の Prefab を Hierarchy か Scene View へドラッグして、インスタンスを置く。
- インスタンスの表示: Hierarchy の青い名前とアイコン、Inspector の Prefab のヘッダ（Open、Select、Overrides）。
- 上書き: インスタンスで変えたプロパティを記録し、Inspector で太字にする。Overrides の一覧から、すべて、コンポーネントごと、プロパティごとに Apply と Revert をする。
- Prefab Mode: Prefab を単独で開いて編集する。パンくずリスト、戻る、自動保存の切り替え（D-EDT-45）。
- Unpack と Unpack Completely。
- 入れ子の Prefab と、Prefab Variant。
- ファイルの形: Unity と同じ YAML の `.prefab` と `.meta`（GUID）。シーンには PrefabInstance として書く（D-EDT-45）。
- ランタイムでの展開: シーンを読むときに、Runtime の Asset が PrefabInstance をエンティティに展開する（D-EDT-46）。

### 作らない

- 実行中に Prefab からエンティティを作ること（Instantiate）（D-EDT-46）。ゲームロジック用のスクリプトも作らない（D-SCOPE-10）。再生中のワールドは、シーンを読んだときに展開したエンティティだけで作る。
- Prefab Mode の「文脈の中での編集」（In Context。シーンを薄く表示したまま Prefab を開く形）。D-EDT-45 は、Prefab Mode を「単独で開いて編集する」画面として決めた。
- 複数シーンの同時編集（D-SCOPE-10）。Prefab Mode はシーンを 1 つ開いた状態の上で、Prefab を 1 つだけ開く。

### 先に要る機能

シーンの保存と読み込み（FR-EDT-09）、全編集操作の Undo / Redo（FR-EDT-08）、Hierarchy のツリー表示と複数選択（FR-HIE-01）、Hierarchy のドラッグ＆ドロップ（FR-HIE-02）、Inspector のヘッダ（FR-INS-01）、Project のドラッグ＆ドロップ（FR-PRJ-02）、GUID と .meta（FR-PRJ-05）、モデルのドラッグ配置（FR-PLC-02）、ランタイム画像の Scene View（FR-SV-01）。作る順番は[実装計画](../../実装計画/README.md)に書く。

## 2. 要件

優先度は、すべて必須（D-SCOPE-15、D-EDT-45 で作ると決めた範囲）。編集の操作は、すべて Undo / Redo できる（FR-EDT-08。D-EDT-03 のとおり、シーンと Undo はエディタが持つ）。

| 機能名 | 要件 | 優先度 | 受け入れ条件 | 出典 | ID |
| --- | --- | --- | --- | --- | --- |
| Prefab のファイル | Prefab を Unity と同じ YAML の `.prefab` にする。中身はシーンと同じ形（D-ENG-59、D-ENG-61、D-ENG-62）の GameObject とコンポーネントのドキュメントで、根のエンティティを 1 つ持つ。`.prefab` は `.meta` で GUID を持ち（FR-PRJ-05）、Project では種類「Prefab」として表示する。エディタ（C#）が読み書きし、ランタイム（C++）は読むだけ（D-EDT-03） | 必須 | 1. 単体テスト（C#）: エンティティ 3 つ（親子あり、コンポーネントあり）の Prefab を書いて読み戻すと、同じ中身になり、書いた文字列がもう一度書いても変わらない。2. 単体テスト（C#）: `.prefab` の種類が「Prefab」になる | D-EDT-45、D-ENG-59 | FR-PFB-01 |
| シーンの PrefabInstance | シーンには、インスタンスを Unity と同じ PrefabInstance のドキュメント（クラス ID 1001）として書く。元の Prefab を `m_SourcePrefab`（GUID）で指し、上書きを `m_Modification` の `m_Modifications`（対象、`propertyPath`、`value`、`objectReference`）、`m_RemovedComponents`、`m_RemovedGameObjects`、`m_AddedGameObjects`、`m_AddedComponents` に持つ。インスタンスの親は `m_TransformParent`。インスタンスの中のエンティティやコンポーネントを指す必要があるとき（インスタンスの下に足した子など）だけ、Unity と同じ stripped のドキュメントを書く。`m_SourcePrefab` など Prefab を指す参照の `type` は、Unity と同じ `3`（D-ENG-78）。ほかの参照の `type` は D-ENG-61 (4) に従う。エディタは、読むときに元の Prefab の中身と上書きからインスタンスのエンティティを作って Hierarchy と Inspector に出し、書くときは PrefabInstance に戻す | 必須 | 1. 単体テスト（C#）: 位置と名前を上書きし、コンポーネントを 1 つ足したインスタンスを持つシーンを書いて読み戻すと、上書きの一覧とエンティティが同じになる。2. 単体テスト（C#）: 書いたシーンに、インスタンスの中のエンティティの GameObject のドキュメントが（stripped 以外に）無い | D-EDT-45、D-ENG-78 | FR-PFB-02 |
| ランタイムでの展開 | シーンの YAML を読むとき、Runtime の Asset（シーンの YAML を読む所。D-ENG-61 (8)）が、PrefabInstance を元の Prefab の中身と上書きからエンティティに展開し、展開したあとのデータを Scene に渡す（Scene はワールドの作り方を変えない）。元の Prefab は GUID からアセットの一覧で引く。展開したエンティティの ID は、読むたびに同じになる。元の Prefab が見つからないインスタンスは、Unity と同じく中身の無い「Missing Prefab」として扱い、シーンの読み込みは止めない。エディタとの同期（全体送りと SyncDoc。[21_通信と同期](21_通信と同期.md)）でも、同じ展開を通す | 必須 | 1. ランタイムの単体テスト: Prefab 1 つとそのインスタンス 2 つ（片方は位置を上書き）を持つシーンを読むと、エンティティの数、名前、親子、上書きした値と上書きしない値が期待どおりになる。2. ランタイムの単体テスト: 同じシーンを 2 回読むと、展開したエンティティの ID が同じ。3. ランタイムの単体テスト: 元の Prefab が無いインスタンスがあっても読み込みが成功し、ほかのエンティティができる | D-EDT-46、D-ENG-61 | FR-PFB-03 |
| Prefab の作成 | Hierarchy のエンティティを Project のフォルダ（ツリーか一覧）へドラッグすると、そのエンティティと子孫から `<名前>.prefab` を作り、元のエンティティをそのインスタンスにする。同じ名前のファイルがあれば、Project の新規作成と同じ規則で別の名前にする。ドラッグしたエンティティがすでにインスタンスなら、Unity と同じく「Original Prefab」か「Prefab Variant」かを選ぶダイアログを出す | 必須 | 1. 単体テスト（C#）: 作成の操作で `.prefab` と `.meta` ができ、元のエンティティがインスタンスになり、Undo で元に戻る（インスタンスでなくなる）。2. UI 自動化: Hierarchy のエンティティを Project へドロップすると、一覧に Prefab が出る | D-EDT-45 | FR-PFB-04 |
| Prefab の配置 | Project の Prefab を Hierarchy へドラッグすると、落とした位置（FR-HIE-02 と同じ規則）にインスタンスを置く。Scene View へドラッグすると、モデルのドラッグ配置（FR-PLC-02）と同じく、カーソルの下の面に置く。インスタンスの名前は Prefab の名前 | 必須 | 1. 単体テスト（C#）: Hierarchy へのドロップで、指定した親の下に、Prefab と同じ中身のインスタンスが 1 つでき、Undo で消える。2. 単体テスト（C#）: Scene View へのドロップで、指定した位置にインスタンスの根が置かれる | D-EDT-45 | FR-PFB-05 |
| インスタンスの表示 | Hierarchy で、インスタンスの根を青い名前と Prefab のアイコンで表示し、中のエンティティも青い名前で表示する（色は Unity の Prefab の青。作るときに Unity の画面で確かめる）。根の行の右端に、Prefab Mode を開く矢印を出す。元の Prefab が無いインスタンスは、Unity と同じく赤い名前にする。Inspector では、インスタンスを選ぶと、ヘッダの下に Prefab の行（「Open」「Select」「Overrides」のボタン）を出す。Open は Prefab Mode を開き、Select は Project で元の Prefab を選ぶ。Project で Prefab を選ぶと、Inspector に「Open Prefab」のボタンを出す | 必須 | 1. ViewModel テスト: インスタンスの根と中の行が Prefab の表示の状態になり、普通のエンティティはならない。2. ViewModel テスト: Select で Project の選択が元の Prefab になる。3. UI 自動化: インスタンスを選ぶと、Inspector に Open、Select、Overrides のボタンが出る | D-EDT-45 | FR-PFB-06 |
| 上書きの記録と太字 | インスタンスのプロパティを変えると、元の Prefab の値との違いを上書きとして記録する。元と同じ値に戻したときも、Unity と同じく上書きとして残す（Revert で消す）。Inspector では、上書きしたプロパティの名前を太字にし、行の左端に青い線を出す。コンポーネントの追加と削除、子のエンティティの追加も上書きとして記録し、Inspector と Hierarchy で印を付ける | 必須 | 1. 単体テスト（C#）: インスタンスの位置を変えると、上書きの一覧にその `propertyPath` が入り、Undo で消える。2. ViewModel テスト: 上書きしたプロパティの行だけが太字の状態になる。3. UI 自動化: Inspector で値を変えると、その行の名前が太字になる | D-EDT-45 | FR-PFB-07 |
| 上書きの Apply と Revert | Inspector の Overrides のボタンで、上書きの一覧（変えたコンポーネント、足したコンポーネント、消したコンポーネント、足したエンティティ）を出し、選んだ項目の元の値と今の値を並べて見せる。一覧の「Apply All」「Revert All」、項目ごとの Apply と Revert、コンポーネントの右クリックメニューの Apply と Revert、プロパティの右クリックメニューの Apply と Revert をする。Apply は元の Prefab のファイルに書き、ほかのインスタンスにも反映する。入れ子のときは、Unity と同じく、どの Prefab に Apply するかを選べる | 必須 | 1. 単体テスト（C#）: プロパティの Apply で、元の Prefab の値が変わり、上書きが消え、別のインスタンスの値も変わる。2. 単体テスト（C#）: コンポーネントの Revert で、そのコンポーネントの上書きだけが消える。3. 単体テスト（C#）: Apply All と Revert All が、それぞれ全部の上書きを元の Prefab に書く、全部を消す。4. UI 自動化: Overrides の一覧に、変えたコンポーネントが出る | D-EDT-45 | FR-PFB-08 |
| Prefab Mode | Prefab を単独で開いて編集する。開き方は、Project の Prefab のダブルクリック、Hierarchy の根の行の矢印、Inspector の Open と Open Prefab。開いている間、Hierarchy は Prefab の中身だけを出し、上に戻るボタンと Prefab の名前を出す。Scene View の上に、パンくずリスト（シーン、開いた Prefab の順。入れ子の Prefab を開いたら足す）と、自動保存（Auto Save）の切り替えを出す。自動保存が入なら変更のたびに `.prefab` に書き、切なら Save のボタンで書く。保存していない変更があるまま閉じると、保存、破棄、取り消しを聞く。Scene View には、開いた Prefab だけを出す | 必須 | 1. ViewModel テスト: Prefab Mode を開くと Hierarchy の根が Prefab の根になり、戻ると元のシーンの行に戻る。2. 単体テスト（C#）: 自動保存が入のとき、編集で `.prefab` が書かれ、シーンのインスタンスに反映する。3. 単体テスト（C#）: 自動保存が切で、保存していない変更があるときに閉じると、確認が呼ばれ、破棄を選ぶとファイルが変わらない。4. UI 自動化: Inspector の Open で Prefab Mode になり、パンくずリストと戻るボタンが出る | D-EDT-45 | FR-PFB-09 |
| Unpack | Hierarchy の右クリックメニューの Prefab から、Unpack と Unpack Completely をする。Unpack は、いちばん外のインスタンスだけを普通のエンティティにし、中の入れ子のインスタンスはインスタンスのまま残す。Unpack Completely は、入れ子も含めてすべてを普通のエンティティにする。上書きした値は、そのまま残す | 必須 | 1. 単体テスト（C#）: 入れ子を持つインスタンスの Unpack で、外だけが普通のエンティティになり、中はインスタンスのままで、値は変わらない。Undo でインスタンスに戻る。2. 単体テスト（C#）: Unpack Completely で、インスタンスが 1 つも残らない | D-EDT-45 | FR-PFB-10 |
| 入れ子の Prefab | Prefab の中に、別の Prefab のインスタンスを持てる（Unity と同じく、`.prefab` の中の PrefabInstance のドキュメント）。中の Prefab を変えると、外の Prefab とそのインスタンスに反映する。自分自身を含む入れ子（循環）は作らせない。ランタイムの展開（FR-PFB-03）も入れ子をたどる | 必須 | 1. 単体テスト（C#）: 中の Prefab の値を変えると、外の Prefab のインスタンスの値が変わる。2. 単体テスト（C#）: 循環になる入れ子を作る操作が断られ、ファイルが変わらない。3. ランタイムの単体テスト: 入れ子の Prefab のインスタンスを持つシーンを読むと、中の Prefab のエンティティまで展開される | D-EDT-45 | FR-PFB-11 |
| Prefab Variant | 元の Prefab から派生した Prefab Variant を作る。作り方は、Project の Prefab の右クリックメニューの Create の Prefab Variant と、インスタンスを Project へドラッグしたときのダイアログ（FR-PFB-04）。Variant の `.prefab` は、Unity と同じく、元の Prefab の PrefabInstance のドキュメントと上書きだけを持つ。元の Prefab を変えると、Variant で上書きしていない値に反映する。Variant のインスタンスの Apply は、Variant か元の Prefab かを選べる（FR-PFB-08 と同じ）。ランタイムの展開（FR-PFB-03）も Variant をたどる | 必須 | 1. 単体テスト（C#）: Variant で上書きした値は元の Prefab を変えても変わらず、上書きしていない値は変わる。2. 単体テスト（C#）: Variant の `.prefab` に、元の Prefab の PrefabInstance のドキュメントがあり、GameObject のドキュメント（stripped 以外）が無い。3. ランタイムの単体テスト: Variant のインスタンスを持つシーンを読むと、Variant の上書きが入ったエンティティができる | D-EDT-45 | FR-PFB-12 |

## 3. 決定事項

| 項目 | 内容 | 出典 |
|---|---|---|
| 作ること | Prefab を作る。D-SCOPE-10 のうち Prefab だけを置き換える | D-SCOPE-15 |
| 範囲と操作 | Unity と同じ。作成、配置、上書き（太字、Overrides の一覧、プロパティごととコンポーネントごとの Apply と Revert）、Prefab Mode（単独で開く）、Open Prefab と Select Asset、Unpack と Unpack Completely、入れ子、Variant のすべて | D-EDT-45 |
| ファイルの形 | Unity と同じ YAML の `.prefab` と `.meta`（GUID）。シーンには、元の Prefab の GUID と上書きの一覧を持つ PrefabInstance として書く | D-EDT-45 |
| 展開する場所 | Runtime の Asset（シーンの YAML を読む所。D-ENG-61 (8)）。Scene は展開したあとのデータでワールドを作る | D-EDT-46 |
| Instantiate | 実行中に Prefab からエンティティを作ることは作らない | D-EDT-46 |
| 書く側と読む側 | ファイルを書くのはエディタだけで、ランタイムは読むだけ。シーンと Undo はエディタが持つ | D-EDT-03 |

## 4. 画面

- Hierarchy: インスタンスの根は青い名前と Prefab のアイコン、右端に Prefab Mode を開く矢印。中のエンティティは青い名前。上書きで足した子は、アイコンに「+」の印。右クリックメニューに Prefab（Open Asset in Context は作らない。Select Asset、Open Asset、Unpack、Unpack Completely）。
- Hierarchy（Prefab Mode）: 上に戻るボタンと Prefab の名前。行は Prefab の中身だけ。
- Inspector: インスタンスを選ぶと、ヘッダ（FR-INS-01）の下に「Prefab」の行と Open、Select、Overrides のボタン。Overrides は、一覧と、選んだ項目の元と今の並べた表示と、Apply All と Revert All のポップアップ。上書きしたプロパティの名前は太字、行の左端に青い線。
- Scene View（Prefab Mode）: 上にパンくずリスト、右上に Auto Save の切り替えと Save のボタン。
- Project: `.prefab` は Prefab のアイコンで出す。右クリックメニューの Create に Prefab Variant。

## 5. 他の仕様書への依存

| 仕様書 | 関係 |
|---|---|
| [22_エディタ共通](22_エディタ共通.md) | シーンの保存と読み込み（FR-EDT-09）、全編集操作の Undo / Redo（FR-EDT-08） |
| [21_通信と同期](21_通信と同期.md) | 全体送りと SyncDoc で送るシーンの YAML に PrefabInstance が入る。ランタイムは FR-PFB-03 で展開する |
| [24_Hierarchy](24_Hierarchy.md) | 作成と配置のドラッグ、インスタンスの表示、Unpack のメニュー |
| [25_Inspector](25_Inspector.md) | Prefab の行、上書きの太字、Overrides の一覧、Apply と Revert のメニュー |
| [26_Project](26_Project.md) | `.prefab` の種類とアイコン、GUID と `.meta`（FR-PRJ-05）、Prefab Variant の作成メニュー |
| [28_配置](28_配置.md) | Scene View へのドラッグ配置（FR-PLC-02 と同じ置き方） |
| [02_規約](../基盤/02_規約.md) | ファイルの形（D-ENG-59、D-ENG-61、D-ENG-62）と、PrefabInstance の書き方 |

## 6. 未確定事項

無い（2026-12-05 に、範囲と形を D-EDT-45、展開の場所と Instantiate を D-EDT-46 で決めた）。
