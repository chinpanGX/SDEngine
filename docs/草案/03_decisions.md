# 確定事項

| 項目 | 内容 |
|---|---|
| 版 | v0.7（2026-11-20） |
| 対象 | DX12 フォトリアル・レンダリングエンジン（Unity URP 風）＋ Unity 風エディタ（WPF） |
| 関連ファイル | [01_requirements.md](01_requirements.md)（機能要件）、[02_wireframes.md](02_wireframes.md)（画面ワイヤー）、[04_open_issues.md](04_open_issues.md)（未確定事項） |
| 元資料 | DX12_Engine_Plan.md v0.1（2026-11-18）、2026-11-19 のエディタ検討、同日のプロセス構成・ECS・デモの検討 |

## 0. このファイルの使い方

- 用語: エディタは `Editor.exe`（WPF、C#）、ランタイムは `Runtime.exe`（C++ のエンジン本体）。2 つは別プロセスで動く（D-EDT-05）。この文書で「エンジン」「エンジン側」と書いた所は、ランタイムのこと。
- ここにあるのは決定済みの事項。変えるときは、先にこのファイルを書き換えて §16 の変更履歴に理由を残し、それから実装とテストを直す。
- ID は `D-<分類>-<番号>`。ほかのファイルからはこの ID で参照する。番号は振り直さない。
- 「日付」は決めた日（2026 年）。11-18 は計画書 v0.1 で決めたもの、11-19 はエディタの検討で決めたもの。
- 決まっていないことは [04_open_issues.md](04_open_issues.md) に置く。

## 1. 文書

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-DOC-01 | この 4 ファイル（01〜04）を最新とする。DX12_Engine_Plan.md のうち §9（Dear ImGui のエディタ）、§10.4（M2 のタスク）、付録 A（画面一覧）はこの 4 ファイルで置き換える | エディタの方針を WPF に変えたため。プロセス構成（D-EDT-03〜06）と ECS（D-ECS）も、この 4 ファイルの内容を正とする | 11-19 |
| D-DOC-02 | クラス設計やデータ構造のコードスケッチは DX12_Engine_Plan.md の §5〜§8 を参照する。この 4 ファイルには決定の要点を書く | 内容の重複を避ける | 11-19 |
| D-DOC-03 | 00_overview.md は全体の概要。食い違うときは 01〜04 を正とする | 概要は読みやすさを優先して短く書く | 11-19 |

## 2. 目的と範囲

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-SCOPE-01 | DirectX 12 で Unity URP 相当のフォトリアル描画を作る（PBR / GGX、CSM の影、IBL、物理ベースの空、HDR パイプライン、GTAO、SSR） | 目標 | 11-18 |
| D-SCOPE-02 | Unity の Global / Local Volume を同じクラス名・同じブレンド式で再現し、ポストプロセスなどを Volume で付け替えられるようにする | Unity で作った設定値の感覚をそのまま使える | 11-18 |
| D-SCOPE-03 | 最新機能を取り入れる: Surface Cache GI（Unity 6.7 の SCGI 相当）、ACES 2.0 / AgX / Khronos PBR Neutral と HDR 出力、URP 6.7 相当の SSR / GTAO | 最新動向のキャッチアップ | 11-18 |
| D-SCOPE-04 | Unity 風のエディタを作る（Hierarchy / Inspector / Scene / Game / Project / Console / Lighting / Rendering Debugger）。UI は WPF（D-EDT-01） | 目標 | 11-18（WPF は 11-19） |
| D-SCOPE-05 | VRM のキャラクターをセルルック（MToon）で表示する。スキニングを入れ、静止ポーズを付けられるようにする。ボーンのアニメーションも再生する（D-ANIM-01） | 追加の目標 | 11-19 |
| D-SCOPE-06 | 最初のゴールは画面クリアと三角形（M0） | 小さく始める | 11-18 |
| D-SCOPE-07 | ECS のコンポーネントを C# で書けるようにするのは将来の目標とし、今は計画に入れない。ただし Reflection のメタデータを C# 側に公開できる形にしておく | 最終的には「本当に Unity ライクなエンジン」にしたい | 11-18 |
| D-SCOPE-08 | 作らないものは [01_requirements.md](01_requirements.md) §20 の一覧の通り（モバイル / Vulkan / Metal、物理、オーディオ、ビルドとパッケージング、ゲームロジック用のスクリプトほか） | スコープの肥大を防ぐ | 11-18 / 11-19 |
| D-SCOPE-09 | 到達点は「1 日の経過デモ」。ECS のシステムでキャラクターのボーンのアニメーションを再生し、大気散乱で描いた空の下で時刻が進む。デモ v1 は Phase 2 の終わり、GI を入れたデモ v2 は Phase 3 の終わり（D-PH-07） | 利用者の希望 | 11-19 |
| D-SCOPE-10 | Prefab、複数シーンの同時編集、プラグイン、ショートカットの変更、UI の多言語化、地形、ペイントや散布による大量配置は作らない。ゲームロジック用のスクリプト（MonoBehaviour のようなもの）も作らない | 利用者の決定。同日に一度「作りたいもの」に移したが、取りやめた | 11-19（同日に変更） |
| D-SCOPE-11 | 複数選択での同時編集、Inspector のロック、サムネイル、自動保存、レイアウトの切替、Preferences、矩形選択は作らない（複数選択は Ctrl / Shift を押しながらのクリックと Hierarchy で行う） | 利用者の希望（当初は時期未定としていた） | 11-19 |
| D-SCOPE-12 | Hierarchy と Project の検索を作る。名前の一部と、種類（`t:Light` など）で絞り込む。時期は M2（時期と絞り込み方は提案） | 利用者の決定（当初は時期未定としていた）。エディタがデータを持つので、エディタ側だけで作れる | 11-19 |
| D-SCOPE-13 | 視点切替キューブ、頂点・面へのスナップ、コンポーネントのコピー / ペースト（Volume の Copy / Paste Settings を含む）、Show Additional Properties、表示・選択ロックの切替、インポート設定の編集、Project Settings、スタックトレースからソースを開く、ボーンの表示とクリック選択は作らない。代わりに、Tag と Layer の一覧は固定の既定値にし、インポートの設定は `.meta` を直接書き換え、ボーンは Hierarchy から選ぶ（代わりの手段は提案） | 利用者の希望（当初は時期未定としていた） | 11-19 |
| D-SCOPE-14 | 完成の定義は、[01_requirements.md](01_requirements.md) の §2〜§18、§21、§22 の全範囲（ポストプロセスを含む）。M0〜M7 のすべてを作る。期間は固定しない（約 2 週間は利用者の見込みで、締め切りではない）。目的はポートフォリオ | 利用者の決定 | 11-20 |

## 3. 開発環境と進め方

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-ENV-01 | 開発機は Windows 11 と DXR Tier 1.1 対応 GPU | SCGI に DXR が必須 | 11-18 |
| D-ENV-02 | IDE は Visual Studio 2026 Community（C++ と C#）。MSVC と Windows SDK は Visual Studio に含まれるものを使う | 利用者の決定。Visual Studio が入っている。当初は Rider だった | 11-20（当初は 11-18） |
| D-ENV-03 | エディタとランタイムは別プロセスなので（D-EDT-05）、Visual Studio の複数スタートアッププロジェクトで同時にデバッグする | D-ENV-02 の変更に伴う。当初は Rider 2026.1 の混合モードデバッグを使う案だった | 11-20（当初は 11-19） |
| D-ENV-04 | エンジンは `.vcxproj`（MSBuild）、エディタは `.csproj` で作る | Rider で両方を扱える | 11-18（csproj は 11-19） |
| D-ENV-05 | DirectX 系のライブラリは NuGet、それ以外は git submodule で入れる。DirectX 関連の便利な NuGet パッケージは必要に応じて入れてよい | | 11-18 |
| D-ENV-06 | 1 タスク = 1 セッション。同じファイルに書き込むタスクは 1 つにまとめるか同じセッションで行う。先行タスクでスタブを作り、書き込み先が重ならないようにする | セッションをまたいだ衝突を防ぐ | 11-18 |
| D-ENV-07 | 同じマイルストーン内のタスクは書き込み先を共有しない。マイルストーンをまたいで既存ファイルを変えるときは、タスクの表に「既存ファイルの変更」と書く | | 11-18 |
| D-ENV-08 | 1 タスクの目安は、新規ファイル 3〜8 個と検証コマンド 1 回 | | 11-18 |
| D-ENV-09 | 機能はマクロ（C++）や属性（C#）による自己登録で足し、既存ファイルを触らない | D-ENV-07 を守るため | 11-18（属性は 11-19） |
| D-ENV-10 | タスクの状態は「未着手」「実装済み・未検証」「検証済み」の 3 つ。テストを回していないものは「未検証」と書く | | 11-18 |

## 4. エンジン基盤

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-ENG-01 | 言語は C++20、API は DirectX 12 | | 11-18 |
| D-ENG-02 | Agility SDK 1.620.x（retail）。`D3D12SDKVersion = 620` と `D3D12SDKPath = ".\\D3D12\\"` を export し、起動時に実際のバージョンをログに出す | 2026-11 時点の最新 retail。配置ミスに気づけるようにする | 11-18 |
| D-ENG-03 | シェーダは HLSL を DXC（ライブラリとして組み込み）でコンパイルし、ホットリロードする。ベースラインは SM 6.6（`ResourceDescriptorHeap` による bindless）。ルートシグネチャはグローバル bindless の 1 種類 ＋ ルート定数 | | 11-18 |
| D-ENG-04 | レイトレーシングは DXR 1.1 のインライン `RayQuery`。SM 6.9 の SER は M7 で任意に試す。1.72x のプレビュー機能は追わない | | 11-18 |
| D-ENG-05 | ライブラリ: D3D12 Memory Allocator、DirectXTex、cgltf ＋ meshoptimizer、EnTT、nlohmann/json、doctest、WinPixEventRuntime（任意で Tracy） | | 11-18 |
| D-ENG-06 | EnTT は `Scene` / `Entity` の薄いラッパ越しに使う | 自作 ECS に差し替えてもエディタ側を変えずに済む | 11-18 |
| D-ENG-07 | OCIO はツールとしてだけ使い、ACES 2.0 の LUT をベイクする。エンジンには組み込まない | | 11-18 |
| D-ENG-08 | Dear ImGui 1.93（docking ブランチ）と ImGuizmo は、エンジン側でビューポートの中だけに使う（ギズモ、Stats、アイコンなど） | エディタ本体は WPF にしたため（D-EDT-06） | 11-19 |
| D-ENG-09 | フレーム・イン・フライトは 2〜3。定数とアップロードはフレームごとのリングバッファ。コマンドの記録は当面シングルスレッドで、パス単位の並列記録は M7 以降 | | 11-18 |
| D-ENG-10 | アセットは GUID ＋ サイドカーの `.meta`（Unity と同じ方式）。Scene と Profile は JSON。ファイル監視でシェーダ・Profile・テクスチャをホットリロードする | | 11-18 |
| D-ENG-11 | `.meta` の形式、項目、サブアセットの指し方は、Unity の `.meta` を手本にする。D-ENG-10 の「Unity と同じ方式」を、`.meta` の中身にも当てはめる | 利用者の決定 | 11-20 |
| D-ENG-12 | `.meta` のファイルの形式は YAML（Unity と同じ）。Scene と Profile は JSON のまま（D-ENG-10） | 利用者の決定 | 11-20 |
| D-ENG-13 | `.meta` は、エディタ（C#）とランタイム（C++）の両方が読む。書くのはエディタだけ | 利用者の決定。同じ日に「当面、エディタだけが読み書きする」と決めたあと、C++ も `.meta` を読む必要があるとして変えた | 11-20 |
| D-ENG-14 | C++ で `.meta`（YAML）を読むのは rapidyaml（git submodule）。rapidyaml のエラーは、例外か `longjmp` か `abort` でしか受けられないので、例外で受ける。例外は、`.meta` を読む関数の中だけで捕まえ、戻り値に変えて返す（コーディング規約の「例外は使わない」の、外部ライブラリの境界に限った例外）。D-ENG-05 の一覧に足す | 未確定事項 P-02-04 の推奨。利用者の決定。同じ日に「例外を使わずに書ける」としていたが、v0.16.0 のヘッダ（`common.hpp` の `pfn_error_basic` の説明）で、エラーのコールバックは戻れないと確かめたので改めた。yaml-cpp と fkYAML も例外を投げる | 11-21 |
| D-ENG-15 | C# で `.meta`（YAML）を読み書きするのは VYaml（NuGet）。`Editor.Core` が参照する | 利用者の決定。YamlDotNet と比べ、設計が新しいほうを選んだ | 11-21 |
| D-ENG-16 | FBX のパーサは ufbx（git submodule）。入れる前にライセンスを確かめ、NFR-08 の台帳に載せる。D-ENG-05 の一覧に足す | 未確定事項 P-26-01 の推奨。利用者の決定（D-PH-10） | 11-21 |
| D-ENG-17 | UI 自動化は FlaUI（MIT、NuGet）。xUnit から本物の Editor.exe を起動して操作する。置き場所は `Tests/Editor.UiTests/`（L2） | 未確定事項 P-40-01 の推奨。利用者の決定（D-PH-10） | 11-21 |
| D-ENG-18 | エディタのフォントは Inter を主にし、日本語の文字だけ Noto Sans JP（どちらも SIL OFL 1.1）。アイコンは Material Symbols（Apache-2.0）。同梱するときにライセンスの文を付け、台帳に載せる | 未確定事項 N-22-10 の推奨。利用者の決定（D-PH-10） | 11-21 |

ECS（2026-11-19 に追加。日付に「提案」とあるものは、決定から導いた案で、確認待ち）:

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-ECS-01 | エンジンは ECS ベースにする。シーンの中身はエンティティとコンポーネント（データだけ）で持ち、処理はシステムに書く | 目標（Unity ライクなエンジン。D-SCOPE-07 の土台にもなる） | 11-19 |
| D-ECS-02 | ライブラリは EnTT（D-ENG-05、D-ENG-06）。親子関係とシステムの実行順は自前で持つ。flecs や自作に替えるかは Q-ECS-01 | 計画書 v0.1 で決めたものを引き継ぐ。EnTT は Minecraft で使われている | 11-18 |
| D-ECS-03 | 描画も ECS に乗せる。システムが ECS から描画用のデータ（メッシュ、マテリアル、ライト、カメラ、Volume）を取り出し、RenderGraph に渡す。RenderGraph のパスは ECS を直接見ない | 描画の処理とシーンの持ち方を切り離す | 11-19（提案） |
| D-ECS-04 | エディタ（C#）のデータも同じ形（エンティティ＋コンポーネント）で持つ。これが編集用の正のデータで、ランタイムはそれを受け取って自分の ECS のワールドを作る（D-EDT-03） | Unity の Entities も、編集用のデータと実行用のデータを分けている | 11-19（提案） |
| D-ECS-05 | コンポーネントとシステムは C++ のマクロで自己登録する（D-ENV-09）。コンポーネントの型情報は C++ の 1 か所で定義し、エディタにも渡す（Q-EDT-11） | 既存ファイルを触らずに足せる。エディタと二重に定義しない | 11-19（提案） |
| D-ECS-06 | システムの実行段階は、Initialization、Simulation、Presentation の 3 つ（Unity の Entities と同じ分け方）。毎フレーム、この順に実行する | 利用者の決定。段階が少なく、Unity の資料を参考にできる。04 の Q-ECS-03（登録時に段階と順番を書く）の、段階の中身を決めた | 11-20 |
| D-ECS-07 | 同じ段階の中の順番は、システムの登録時に「どのシステムの前 / 後」を書いて決める（Unity の Entities と同じ書き方）。並べ替えは、エンジンが起動時に自動で行う。前後の指定が循環していたら、起動時にエラーにする | 利用者の決定。システムを足すときに、関係のあるシステムだけを見れば済み、既存のファイルを触らない（D-ENV-09）。04 の Q-ECS-03 の「苦しくなったら自動化を考える」を、最初から入れる | 11-20 |
| D-ECS-08 | エディタ（C#）は、コンポーネントのデータを汎用の入れ物（型の名前と、項目名から値への表）で持ち、型情報で検証する。コンポーネントごとの C# のクラスは生成しない。Transform など、エディタが中身を知って触る型にだけ、手書きの型付きの窓口を足す | 利用者の決定。C++ にコンポーネントを足しても、エディタを作り直さずに Inspector、保存、同期で扱える（D-ENV-09、D-EDT-03）。RE ENGINE のツールも、型情報から作る汎用のオブジェクトに、よく使う型だけ包みを足す形（「ラピッドイテレーションを実現する RE ENGINE の設計」。§17 の参考資料） | 11-20 |

## 5. 規約

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-CNV-01 | 座標系は左手系・Y-up・メートル。glTF（右手系）は読み込み時に Z を反転し、巻き順も反転する。スキンの逆バインド行列にも同じ変換をかける | Unity と同じにする | 11-18（スキンは 11-19） |
| D-CNV-02 | 深度は Reverse-Z（`D32_FLOAT`、near = 1 / far = 0） | 遠景の精度 | 11-18 |
| D-CNV-03 | シーンはリニア HDR。出力は sRGB（SDR）か HDR10 / scRGB | | 11-18 |
| D-CNV-04 | 光の単位は物理単位（Directional = lux、Point / Spot = lm / cd）＋ 露出（EV100）＋ プリエクスポージャ | フォトリアル寄り（HDRP の考え方） | 11-18 |
| D-CNV-05 | 粗さは Unity と同じく Smoothness（= 1 − Roughness）で持つ | Unity のアセットと感覚を合わせる | 11-18 |
| D-CNV-06 | コンポーネント名、オーバーライド名、パラメータ名は Unity と同じにする | Unity で作った値を移しやすい | 11-18 |
| D-CNV-07 | エンティティの GUID とアセットの GUID は、形式は同じ（128bit）で、別々の表で管理する。参照には、指す先の種類（アセットか、エンティティか）を一緒に書く | 利用者の決定。エンティティはシーンごと、アセットはプロジェクト全体で、寿命と持ち主が違う。指す先の種類の間違いを、読み込むときに見つけられる。未確認事項 U-04 の未決部分を決めた | 11-20 |

## 6. 描画パイプライン

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-RND-01 | パス構成は下の表の通り。URP を手本にする | | 11-18（0・9・10 は 11-19） |
| D-RND-02 | GBuffer は URP の Deferred と同じ配置（下の表） | Unity と比べやすい | 11-18 |
| D-RND-03 | Lit マテリアル（Metallic ワークフロー: Base Color / Metallic / Smoothness / Normal / Occlusion / Emission）。拡散は Lambert（Burley は任意）、鏡面は GGX ＋ Height-correlated Smith ＋ Schlick Fresnel ＋ マルチスキャッタリング補償。IBL は Split-sum（プリフィルタ済みキューブ ＋ DFG LUT）、拡散は SH9、Specular Occlusion あり | 粗い金属が暗くならないようにする | 11-18 |
| D-RND-04 | 透明は Forward+、Premultiplied Alpha | | 11-18 |
| D-RND-05 | 影: Directional は CSM 4 分割（テクセルスナップで安定化）と PCF 5×5（PCSS は任意）。Point / Spot はシャドウアトラス。クラスタードカリングは 16×9×24。Contact Shadows は任意 | | 11-18 |
| D-RND-06 | 空と環境光: Hillaire 2020 の大気散乱（Transmittance / Multi-scattering / Sky-View の各 LUT）。太陽が動いたときだけ環境キューブを作り直し、鏡面プリフィルタと SH9 を作る。SH9 は SCGI の Distance Fallback にも使う。Reflection Probe は Box Projection | | 11-18 |
| D-RND-07 | TAA は YCoCg の近傍クリップと履歴の再投影 | | 11-18 |
| D-RND-08 | アップスケーラは自前 TAAU のあと、FSR / DLSS / XeSS を優先順位リストで選ぶ（M7） | Unity 6.7 の Upscaler Priority List を参考にする | 11-18 |
| D-RND-09 | HDR 出力は HDR10（PQ）と scRGB。Paper White と Max Nits を設定できる | | 11-18 |

パス構成（D-RND-01）:

| # | パス | 主な入力 | 主な出力 | URP での相当 / 備考 |
|---|---|---|---|---|
| 0 | Skinning（compute） | スキンメッシュ、ボーン行列 | 変形後の頂点バッファ | ポーズが変わったときだけ実行。アニメーション中は毎フレーム（M3.5） |
| 1 | Depth Prepass | メッシュ | Depth | Depth Priming |
| 2 | GBuffer | メッシュ / マテリアル | GBuffer0〜3、Motion Vectors | Deferred（MV もここで出す） |
| 3 | Shadow Maps | ライト | CSM 配列、シャドウアトラス | Main / Additional Light Shadows |
| 4 | Depth Pyramid（Hi-Z） | Depth | HZB | SSR / GTAO 用 |
| 5 | GTAO | Depth、Normal | AO（半解像度） | SSAO（GTAO モード） |
| 6 | Surface Cache GI | GBuffer、TLAS | 間接拡散光 | SCGI |
| 7 | Clustered Light Culling | ライト | クラスタごとのライトリスト | Forward+ |
| 8 | Deferred Lighting | GBuffer、影、AO、GI、IBL | Scene Color（HDR） | Deferred Lighting |
| 9 | Toon Forward（MToon） | トゥーンのメッシュ、クラスタのライトリスト、影 | Scene Color | `UniversalForwardOnly` 相当（M3.5） |
| 10 | Toon Outline | トゥーンのメッシュ | Scene Color | 裏面を法線方向に膨らませる追加パス（M3.5） |
| 11 | Sky / Atmosphere | 大気 LUT | Scene Color | Skybox |
| 12 | SSR | 前フレームの色（再投影）、HZB | 鏡面の間接光 | SSR（URP 6.7） |
| 13 | Transparent | クラスタのライトリスト | Scene Color | Forward+ の透明 |
| 14 | TAA / Upscale | Color、MV、History | Color | TAA / STP |
| 15 | Post Process | Color、VolumeStack | 出力 | §9 |
| 16 | Editor Overlay | — | グリッド、ギズモ、選択アウトライン、アイコン | エディタで表示しているときだけ |
| 17 | ImGui（ビューポート内） | — | Back Buffer | Stats とギズモの UI |

GBuffer（D-RND-02）:

| RT | フォーマット | RGB | A |
|---|---|---|---|
| GBuffer0 | `R8G8B8A8_SRGB` | Albedo | Material Flags |
| GBuffer1 | `R8G8B8A8_UNORM` | Metallic（R）/ Specular | Occlusion |
| GBuffer2 | `R8G8B8A8_UNORM` | Normal（八面体エンコードを 24bit に詰める） | Smoothness |
| GBuffer3 | `R16G16B16A16_FLOAT` | Emission ＋ ライティングの蓄積 | — |
| Motion Vectors | `R16G16_FLOAT` | 画面空間の速度 | — |
| Depth | `D32_FLOAT`（Reverse-Z） | — | — |

## 7. RenderGraph

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-RG-01 | Unity 6 の RenderGraph と同じ考え方にする。パスは `AddPass(name, setup, execute)` で登録し、setup で `Read` / `Write` / `Create` を宣言する | Unity と同じく「登録 → コンパイル → 実行」の 3 段階 | 11-18 |
| D-RG-02 | 宣言から実行順とリソースバリアを自動で決める。まず従来の `ResourceBarrier`、M7 で Enhanced Barriers | DX12 ではバリアをアプリが出す必要があり、ここが一番の利点 | 11-18 |
| D-RG-03 | 最終出力に寄与しないパスはカリングする。トランジェントリソースは Placed Resource でエイリアスする | メモリを節約する | 11-18 |
| D-RG-04 | 全パスに PIX マーカーとタイムスタンプを入れる | Rendering Debugger でパスごとの GPU 時間を出す | 11-18 |
| D-RG-05 | RenderFeature で足したパス（SCGI、トゥーンなど）もグラフに入る | URP の ScriptableRendererFeature と同じ | 11-18 |
| D-RG-06 | 複数のパスを 1 つのネイティブレンダーパスにまとめる機能（タイルベースのモバイル GPU 向け）は入れない | モバイルは対象外 | 11-19 |
| D-RG-07 | Async Compute（SCGI、GTAO）は M7 で RenderGraph の上で扱う | | 11-18 |

## 8. Volume フレームワーク

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-VOL-01 | クラス名は Unity と同じ: `Volume` / `VolumeProfile` / `VolumeComponent` / `VolumeParameter<T>` / `VolumeManager` / `VolumeStack` | | 11-18 |
| D-VOL-02 | パラメータ型: Float、ClampedFloat（スライダー）、MinFloat（下限付き）、Color（HDR とアルファの指定）、Bool、Enum、Texture、Curve | | 11-18 |
| D-VOL-03 | ブレンドは Unity と同じ式（下のコード） | | 11-18 |
| D-VOL-04 | 補間: float と Color は lerp。bool、enum、texture は t > 0 のとき置き換える | | 11-18 |
| D-VOL-05 | `Volume` コンポーネント: Mode（Global / Local）、Blend Distance（Local のみ）、Weight（0〜1）、Priority、Profile。Local の形状は Box / Sphere（本家の Collider の代わり） | | 11-18 |
| D-VOL-06 | Default Profile（Unity 6 の Default Volume Profile 相当）を持つ | | 11-18 |
| D-VOL-07 | Profile は JSON のアセット（下の例）。共有アセットなので、変更は同じ Profile を使う別シーンにも反映される | Unity と同じ | 11-18 |
| D-VOL-08 | 効果が 0 のコンポーネント（`IsActive()` が false）はパスごと飛ばす | | 11-18 |
| D-VOL-09 | Volume の Inspector は 02_wireframes.md の S-02 の通り。⋮ メニューは Phase 1 では Reset と Remove だけで、Copy / Paste Settings は作らない（D-SCOPE-13） | 機能の振り分け（D-EDT-11）に合わせる | 11-19 |
| D-VOL-10 | Add Override のカテゴリは Post-processing / Lighting / Sky / Exposure。追加済みの型は灰色にする | | 11-18 |
| D-VOL-11 | GUID と .meta（FR-PRJ-05）ができるまで、Volume は Profile をファイルのパスで指す。FR-PRJ-05 ができたら GUID で指すように替え、パスで保存したシーンは読み込むときに GUID に直す | 「Volume の Inspector」（FR-INS-06）は、GUID より前に作るため。利用者の決定（おすすめどおり） | 11-21 |

ブレンド（D-VOL-03）:

```text
1. stack の全パラメータを既定値に戻す（Default Profile があればそれで上書き）
2. 対象の Volume を priority の昇順に並べる（後に適用したものが勝つ）
3. for volume in volumes:
     if !enabled || profile == null || weight <= 0: continue
     if Global:
         t = weight
     else:
         d2 = (形状までの最短距離)^2   // 内側なら 0
         b2 = blendDistance^2
         if d2 > b2: continue
         t = weight * (b2 > 0 ? 1 - d2 / b2 : 1)
     for comp in profile.components where comp.active:
         s = stack.Get(comp.type)
         for (sp, vp) in zip(s.params, comp.params) where vp.overrideState:
             sp.Interp(sp, vp, t)    // float / Color は lerp、bool / enum は t > 0 で置換
4. PostProcess / GI / Sky の各パスは stack から値を読む
```

Profile の例（D-VOL-07）:

```json
{
  "type": "VolumeProfile",
  "guid": "6f1c2a9e-...",
  "components": [
    { "type": "Tonemapping", "active": true,
      "params": { "mode": { "override": true, "value": "ACES2" } } },
    { "type": "Vignette", "active": true,
      "params": {
        "color":      { "override": false, "value": [0, 0, 0, 1] },
        "center":     { "override": false, "value": [0.5, 0.5] },
        "intensity":  { "override": true,  "value": 0.1 },
        "smoothness": { "override": true,  "value": 0.25 },
        "rounded":    { "override": false, "value": false } } }
  ]
}
```

## 9. ポストプロセス

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-PP-01 | 実行順は URP に準拠する（下の図） | | 11-18 |
| D-PP-02 | Color Grading の LUT ビルダー: White Balance から Tonemapping までを LogC 空間の 32³ の 3D LUT にコンピュートで焼く。VolumeStack のハッシュが変わったフレームだけ作り直す | ACES 2.0 のような重い変換でも毎フレームのコストが LUT 参照 1 回で済む | 11-18 |
| D-PP-03 | Tonemapping のモード: None / Neutral / ACES / ACES 2.0（OCIO でベイクした LUT）/ AgX / PBR Neutral | | 11-18 |
| D-PP-04 | Exposure オーバーライド（HDRP 相当の拡張）: Fixed / Automatic Histogram / Physical Camera。プリエクスポージャとしてライティングにも反映する | URP には無いが、物理単位のライトに必要 | 11-18 |
| D-PP-05 | URP 6.7 の 18 種のオーバーライドを、下の表の優先度ですべて作る | | 11-18 |
| D-PP-06 | Khronos PBR Neutral を M3 の暫定トーンマップに前倒しし、M4-03 の Tonemapping でも選べるようにする | マテリアルの色をできるだけそのまま出す設計なので、セルルックの色が崩れにくい | 11-19 |

実行順（D-PP-01）:

```text
[Exposure(自動露出の計測)] -> TAA/Upscale -> Depth of Field -> Motion Blur -> Panini Projection
 -> Bloom -> Screen Space Lens Flare
 -> Uber pass:  Lens Distortion -> Chromatic Aberration -> Bloom 合成(+Dirt) -> Vignette
                -> Color Grading LUT の適用（トーンマップ込み）
 -> Final pass: Film Grain -> Dither -> (FXAA) -> 出力エンコード(sRGB / PQ / scRGB)
```

オーバーライドと優先度（D-PP-05）:

| エフェクト | 主なパラメータ | 優先度 | マイルストーン |
|---|---|---|---|
| Tonemapping | Mode、HDR 出力時の Paper White / Min・Max Nits | P0（新モードは P1） | M4-03（PBR Neutral を含む）、M5-05（ACES 2.0 / AgX） |
| Color Adjustments | Post Exposure、Contrast、Color Filter、Hue Shift、Saturation | P0 | M4-03 |
| White Balance | Temperature、Tint | P0 | M4-03 |
| Bloom | Threshold、Intensity、Scatter、Tint、Clamp、High Quality Filtering、Dirt Texture / Intensity | P0 | M4-04 |
| Vignette | Color、Center、Intensity、Smoothness、Rounded | P0 | M4-04 |
| Chromatic Aberration | Intensity | P0 | M4-04 |
| Lens Distortion | Intensity、X / Y Multiplier、Center、Scale | P0 | M4-04 |
| Film Grain | Type、Intensity、Response | P0 | M4-04 |
| Exposure（拡張） | Mode、Fixed EV100、Compensation、Limit Min / Max、Adaptation Speed、Histogram Percentages | P0 | M4-05 |
| Channel Mixer | Red / Green / Blue 出力ごとの係数 | P1 | M4-06 |
| Lift Gamma Gain | Lift、Gamma、Gain | P1 | M4-06 |
| Shadows Midtones Highlights | 各色 ＋ 範囲 | P1 | M4-06 |
| Split Toning | Shadows、Highlights、Balance | P1 | M4-06 |
| Color Curves | Master / Red / Green / Blue / Hue vs Hue / Hue vs Sat / Sat vs Sat / Lum vs Sat | P1 | M4-06（カーブエディタは自作） |
| Color Lookup | Lookup Texture、Contribution | P1 | M4-06 |
| Depth of Field | Mode（Gaussian / Bokeh）、Focus Distance、Focal Length、Aperture、Blade Count ほか | P1 | M5-02 |
| Motion Blur | Mode（Camera Only / Camera and Objects）、Quality、Intensity、Clamp | P1 | M5-02 |
| Panini Projection | Distance、Crop to Fit | P1 | M5-02 |
| Screen Space Lens Flare | Intensity、Tint、Bloom Mip、各フレアの倍率、Streaks | P1 | M5-03 |

ポストプロセス以外で Volume から切り替えるオーバーライド: Screen Space Ambient Occlusion（Mode = GTAO、M5-04）、Screen Space Reflection（M5-04）、Surface Cache Global Illumination（M6）、Physically Based Sky（M3-04）。

## 10. Surface Cache GI

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-GI-01 | 方式: カメラに追従するクリップマップ上の「パッチ」（セル × 法線方向 8 方向）をハッシュで管理し、DXR 1.1 の `RayQuery`（compute）でトレースする | 実装量が中程度で、Unity SCGI と同じ操作感（Size / Sample Count / Temporal Smoothing）にできる。Lumen のカード方式はストレッチ | 11-18 |
| D-GI-02 | データ: 64bit キー、`PatchEntry` は 40 bytes、容量は 2^18（既定）〜 2^20。オープンアドレス法。64bit アトミックが使えない GPU では 32bit キー 2 本で代替 | | 11-18 |
| D-GI-03 | クリップマップの例: Size 64 m、4 段、セル 0.25 / 0.5 / 1 / 2 m | | 11-18 |
| D-GI-04 | 処理: Allocate → Schedule → Trace → Evict → Resolve → ライティングで合成。推定は E ≈ π × ΣL / N、蓄積は α = max(1 / (n + 1), 1 − TemporalSmoothing) の EMA | | 11-18 |
| D-GI-05 | オーバーライドの項目名は Unity と同じ（State / Intensity / Quality / Size / Distance Fallback / Sample Count / Warm-up Sample Multiplier / Temporal Smoothing）。拡張として Patch Budget を持つ。RenderFeature は ON / OFF だけで設定を持たない | Unity と同じ | 11-18 |
| D-GI-06 | キーとハッシュ関数は `.hlsli` と C++ の両方でコンパイルできる共通ヘッダに置く | CPU テストできるようにする | 11-18 |
| D-GI-07 | 検証: 先にリファレンス・パストレーサを作り、Cornell Box と Sponza の正解画像（間接拡散のみ）を用意する。Cornell Box の読み戻しテストで色の回り込みを数値で確かめる | デバッグしにくい機能なので正解を先に作る | 11-18 |
| D-GI-08 | 段階: v1（M6-03、キャッシュ本体）→ v2（M6-04、画面への Resolve と合成）→ v3（M7-03、SER と Async Compute）→ ストレッチ（M6-06、DXR 非対応 GPU 向けの compute フォールバック、Lumen 風カード方式の試作） | | 11-18 |
| D-GI-09 | GI のデバッグ表示は Rendering Debugger の GI パネルにまとめる。Lighting ウィンドウには状態と統計だけを置く | デバッグ表示の置き場所を 1 つにする | 11-19 |
| D-GI-10 | 透明物には適用しない。ベイク GI は持たない | Unity SCGI と同じ | 11-18 |

## 11. セルルック（MToon）とスキニング

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-TOON-01 | モデルは VRM を使い、MToon（`VRMC_materials_mtoon` 1.0）を実装の目標にする | VRM は glTF 2.0 ベースなので M1-06 の読み込みを拡張すれば読める。MToon は仕様が公開されている | 11-19 |
| D-TOON-02 | トゥーンの物体は、URP の `UniversalForwardOnly` と同じく Deferred Lighting の後に Forward+（クラスタのライトリストと影）で描く | GBuffer に乗らない光の計算をするため。URP も Deferred のときは Forward-only のマテリアルをこの位置で描く | 11-19 |
| D-TOON-03 | アウトラインは、裏面を法線方向に膨らませて描く追加パスにする（MToon の outlineWidthMode に従う） | | 11-19 |
| D-TOON-04 | 見た目は Unity（UniVRM の URP 用 MToon シェーダー）で同じモデルを表示して見比べる | 比べる相手がある | 11-19 |
| D-TOON-05 | スキニングを入れる。glTF の skin を読み、ボーンはエンティティとして Hierarchy に並べる。ポーズが変わったときだけコンピュートシェーダーで変形し、結果の頂点バッファを全パスで使う。ポーズはボーンの Transform としてシーンに保存する | 手間が小さく、ギズモでポーズを付けられる | 11-19 |
| D-TOON-06 | スキニングの検証は、GPU の結果を読み戻して CPU 参照実装と比べる。ポーズを付けたモデルの画像テストも作る | | 11-19 |
| D-TOON-07 | 入れないもの: アニメーションのブレンドとステートマシン、IK、揺れもの（spring bone）、表情（モーフ）。アニメーション再生は入れる（D-ANIM-01） | スコープを抑える | 11-19（同日に変更） |
| D-TOON-08 | M3 の直後に新しいマイルストーン（M3.5）として入れる。中身は VRM の読み込み、MToon の主な機能、アウトライン、スキニング、Rendering Debugger のトゥーン用パネル。スキニングしたメッシュの BLAS 更新は M6 で足す。アニメーション再生（D-ANIM-03）は M3.5 の最後に入れる | ライト・影・Forward+ がそろってから作る | 11-19 |
| D-TOON-09 | SH9 ができるまで、MToon の GI Equalization（FR-TOON-02）は定数の環境光で代用する。GI Equalization は「空、時刻、SH9」で SH9 ができたあとに仕上げる | 未確認事項 U-01 の決定（a）の文面。利用者がおすすめどおりと決めた | 11-21 |

アニメーションと時刻（2026-11-19 に追加。日付に「提案」とあるものは、決定から導いた案で、確認待ち）:

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-ANIM-01 | ボーンのアニメーションを再生する。再生中、ECS のシステムが毎フレーム、ボーンの Transform を更新する | 利用者の決定（「モデルを動かす」はボーンのアニメーション） | 11-19 |
| D-ANIM-02 | 範囲はクリップ 1 本のループ再生まで。ブレンド、ステートマシン、IK は入れない | スコープを抑える | 11-19（提案） |
| D-ANIM-03 | 時期は M3.5 の最後。データは VRM Animation（`.vrma`）を読む案（Q-ANIM-01） | スキニングができてから作る。モデルが VRM なので、ボーンの対応付けが決まっている | 11-19（提案） |
| D-ANIM-04 | Animator は、クリップの一覧（複数）と、今のクリップの番号を持つ。再生中にクリップを替えるときは、ブレンドなしで瞬時に差し替える。D-ANIM-02（提案）の「クリップ 1 本」は、この範囲で改める。ブレンド、ステートマシン、IK は入れないまま（D-TOON-07） | デモでアイドルと歩行の 2 本を切り替えるため。利用者の決定 | 11-20 |
| D-TOD-01 | 時刻は 0.0〜1.0 の float 1 つで表す。0.0 が 0 時、1.0 が 24 時 | 利用者の決定 | 11-19 |
| D-TOD-02 | 太陽の動き: 0.0（0 時）を真夜中、0.5（12 時）を南中とし、日の出を 0.25（6 時）、日の入りを 0.75（18 時）とする。1.0 を超えたら 0.0 に戻る。太陽の向きは、値に 360° を掛けた角度で決める | D-TOD-01 の 0 時から 24 時に、太陽の 1 周をそのまま当てる | 11-19（提案） |
| D-TOD-03 | 時刻は Time Of Day コンポーネントが持つ。システムが Sun Source の Directional Light の向きを更新し、空（D-RND-06）、影、環境光、露出がそれに従う。停止中もインスペクタのスライダーで動かせる。再生中は自動で進む | ECS に乗せる（D-ECS-01） | 11-19（提案） |

## 12. エディタ

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-EDT-01 | UI フレームワークは WPF（C#）。選ぶ基準は言語ではなく、完成度と採用実績の多さ | 内製エンジンでの採用が最も多い。RE ENGINE（ツールは WPF / MVVM。ランタイムとは別プロセスで TCP/IP 同期）、バンダイナムコスタジオ（C# + WPF + MVVM のエディタがランタイムと通信）、FINAL FANTASY XVI（C# / WPF + DevExpress）。Frostbite、Ubisoft、Larian もツール開発者に C# / WPF を求めている。次点の Qt は CRYENGINE、O3DE、Source 2 の Hammer が採用 | 11-19 |
| D-EDT-02 | ほかの候補は使わない。Dear ImGui はビューポート内とデバッグ表示に限る。Avalonia は内製エンジンでの実績がまだ少ない。Qt は LGPLv3 か商用ライセンスで、導入も重い | 大手でも Dear ImGui は制作用・デバッグ用ツールが中心 | 11-19 |
| D-EDT-03 | シーン・Undo・保存のデータはエディタ側（C#）が持つ。ランタイム（C++）は、エディタから受け取った内容で ECS のワールドを作って描く。シーンのファイルを書くのはエディタだけで、ランタイムは同じファイルを読める（ヘッドレスの画像テスト用）。Inspector は型情報から組み立てる | プロセス構成をランタイム分離にしたため（D-EDT-05）。ランタイムが落ちても編集中のデータが残る | 11-19（同日に変更。当初はエンジン側が持つ案） |
| D-EDT-04 | エディタとランタイムの間はメッセージ（コマンド・イベント・問い合わせ）だけでやり取りし、TCP/IP で送る。メッセージにはポインタを入れず、ID と値で書く | RE ENGINE と同じ形。同じ PC でも別 PC でも同じ通り道を使える | 11-19（同日に変更） |
| D-EDT-05 | プロセス構成は「ランタイム分離」（検討時の D 案）。Editor.exe と Runtime.exe の 2 プロセスで、M2 の最初からこの形で作る。まず同じ PC の中だけでつなぐ。別 PC のランタイムへの接続は時期未定 | 利用者の決定。RE ENGINE も、ツールとランタイムを別プロセスにしている | 11-19（同日に変更。当初は 1 つのプロセスで始める案） |
| D-EDT-06 | 3D ビューは、ランタイムが描いた絵をエディタの Scene View / Game View の中に出す。出し方（ランタイムのウィンドウを埋め込むか、共有テクスチャか）は Q-VP-07。どちらでも WPF の部品は上に重ねられないので、ギズモ・グリッド・Stats・アイコンはランタイム側で描く | WPF の制約（airspace） | 11-19（同日に更新） |
| D-EDT-07 | ドッキングは AvalonDock を使う。有料のコンポーネント集（DevExpress など）は使わない | WPF には標準のドッキングが無い。AvalonDock は無料で、v5 は .NET 10 に対応している | 11-19 |
| D-EDT-08 | 見た目は Unity 風のダークテーマ（下の表）。既定レイアウトは Unity と同じ配置（S-01） | | 11-18 |
| D-EDT-09 | パネル、CustomEditor、PropertyDrawer は C# の属性で自己登録する。エンジン側の VolumeComponent、RenderFeature、デバッグパネルは C++ のマクロで自己登録する | 既存ファイルを触らずに機能を足せる（D-ENV-09） | 11-19 |
| D-EDT-10 | Undo はエディタ側（C#）のコマンドで行う（D-EDT-03）。スライダーやギズモのドラッグは 1 回の Undo にまとめる | | 11-18（11-19 更新） |
| D-EDT-11 | 機能の振り分け（Phase 1 / 後で作る / 作らない）は 01_requirements.md の通り | 2026-11-19 に確認 | 11-19 |
| D-EDT-12 | 配置: メニューで作ったものは Scene View の注視点に置く。ドラッグしたモデルは、深度から求めたカーソル下の面に置く。プリミティブ（Cube / Sphere / Plane）をエンジンに内蔵する。グリッドスナップは Phase 1 に入れる（ImGuizmo の機能を使う）。Prefab、ペイントや散布による大量配置、地形は作らない（D-SCOPE-10） | | 11-19 |
| D-EDT-13 | エディタの検証は ViewModel とコマンドの単体テスト（C#）を中心にし、UI のスクリーンショット比較はしない | | 11-19 |
| D-EDT-14 | 簡易な再生を持つ。ツールバーに再生、一時停止、コマ送りを置く。再生中はランタイムの ECS のシステムが毎フレーム動く。再生中の変化はランタイムの中だけで起こし、停止したらエディタのデータを送り直して元に戻す。ゲームロジック用のスクリプトは持たない | デモ（D-SCOPE-09）でシステムを動かすため。停止時の戻し方は Unity の Play モードと同じ考え方（戻し方は提案） | 11-19（同日に変更。当初は Play モードを持たない案） |
| D-EDT-15 | ランタイムが落ちてもエディタは落とさない。エディタは切断に気づいたら Scene View に停止を表示し、ランタイムを起動し直してシーン全体を送り直す（S-15） | ランタイム分離の利点を活かす | 11-19（提案） |
| D-PLAY-01 | 再生中の入力: Game View にフォーカスがある再生中だけ、キーとマウスの入力が効く。1 キーでアイドル、2 キーで歩行のモーションに替える | デモで、再生中にモーションを切り替えて見せるため。利用者の決定 | 11-20 |
| D-PLAY-02 | 再生中のカメラ: キャラクターを中心に回る方式。右ドラッグで回転、ホイールで寄り引き | デモで、再生中にキャラクターを見回すため。利用者の決定 | 11-20 |
| D-PLAY-03 | モーションの切り替え（D-PLAY-01）とカメラの移動（D-PLAY-02）は、C++ で書く ECS のシステムで作る。スクリプトは足さない。ゲームロジック用のスクリプトを作らない決定（D-SCOPE-10）と、C# で書くのは将来の目標という位置づけ（D-SCOPE-07）は変えない | 利用者の決定 | 11-20 |

見た目（D-EDT-08）。WPF のスタイルに置き換えて使う:

| 要素 | 値 |
|---|---|
| メニュー・ツールバー / タブ列 | `#2B2B2B` / `#262626` |
| パネル / コンポーネントのヘッダ / 入力欄 | `#383838` / `#3E3E3E` / `#2A2A2A` |
| 枠線 / 区切り | `#1A1A1A` |
| 文字 / 補助・無効の文字 | `#D2D2D2` / `#A8A8A8`（パネル上でコントラスト 4.5:1 以上） |
| 選択 / ホバー | `#2C5D87` / `#4A4A4A` |
| 文字の大きさ | 本文 12〜13px |
| 余白の目安 | 入力欄の内側 4×3px、要素の間隔 6×4px、角丸 2px |

## 13. Rendering Debugger

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-DBG-01 | Rendering Debugger は優先して作る（Phase 1 から） | 描画を作りながら確かめるための道具 | 11-19 |
| D-DBG-02 | Unity と同じく、パネル（タブ）とウィジェットをコードから登録する作りにする。C++ 側で登録し、WPF が登録内容から画面を自動で組み立てる。新しいデバッグ表示は新しいファイルを書くだけで足せる | D-ENV-09 を守れる | 11-19 |
| D-DBG-03 | 作る順番は下の表の通り | 依存する機能ができた時点で足す | 11-19 |
| D-DBG-04 | Render Graph Viewer は、Unity の Render Graph Viewer と同じく、リソースとパスを並べて読み書きの種類と生存区間を示し、カリングされたパスも表示できる | | 11-19 |
| D-DBG-05 | Volume パネルは、各 Volume の重みとブレンド後の値を示す（Unity の Rendering Debugger にも Volume 用のパネルがある） | Phase 1 のゴール（Volume のブレンド）の検証に使える | 11-19 |

作る順番（D-DBG-03）:

| 時期 | 内容 |
|---|---|
| Phase 1（RenderGraph v1 とエディタの土台の直後、M2） | 登録の仕組み、フレーム時間、パスごとの GPU 時間、Render Graph Viewer、GPU メモリ |
| Phase 1（M4-02 と同時） | Volume パネル |
| M3 | Material / Lighting のデバッグ表示、PIX キャプチャボタン |
| M3.5 | トゥーン用パネル |
| M4〜M5 | 露出のヒストグラム、モーションベクトル、TAA |
| M6 | GI パネル（D-GI-09） |

## 14. フェーズとマイルストーン

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-PH-01 | フェーズは下の表の通り | | 11-18（11-19 更新） |
| D-PH-02 | Phase 1 のゴール: Hierarchy・Inspector・Scene View が動き、Global Volume のオーバーライドを追加・編集・保存できる。Rendering Debugger で、パスごとの GPU 時間・Render Graph・Volume のブレンド結果を確認できる | 最初に「見た目」まで到達する | 11-18（11-19 更新） |
| D-PH-03 | M2 は WPF 前提で作り直す。Rendering Debugger の Phase 1 分（D-DBG-03）と配置（D-EDT-12）を M2 に入れる。ランタイムとの通信（D-EDT-05）と ECS（D-ECS-01）、再生（D-EDT-14）も M2 で作る。タスク分割は Q-PLAN-01 | | 11-19 |
| D-PH-04 | Volume のコアと Inspector（M4-01、M4-02）は M3 より前の Phase 1 で作る | 早く見た目に到達するため | 11-18 |
| D-PH-05 | セルルックとスキニングは M3.5 として M3 の直後に置く（D-TOON-08） | | 11-19 |
| D-PH-06 | 旧 M7-01（Rendering Debugger）は各マイルストーンに分けて前倒ししたので無くす。M7 はアップスケーラと性能（Async Compute、Enhanced Barriers、SER） | | 11-19 |
| D-PH-07 | Phase 2 の終わりにデモ v1（空、影、露出、アニメーション）、Phase 3 の終わりにデモ v2（GI も時刻に追従）を置く。再生と時間は M2、時刻で動く太陽は M3、アニメーション再生は M3.5 で作る | デモ（D-SCOPE-09）に必要な機能を、それが依存する機能のそばに置く | 11-19（提案） |
| D-PH-08 | マイルストーンとフェーズをなくす（M0〜M7、M3a、M3b、M3.5、M4-01 などの番号、Phase 1〜4、着手順の T-1〜T4）。仕様書には時期を書かない。作る順番は、実装計画（docs/実装計画.md）の 1 か所に、節目のない並びとして持つ。前後の関係は、機能の名前で書く。D-PH-01〜07 が決めた順番（Volume のコアと Inspector を PBR ライティングより前に作る、セルルックとスキニングを PBR ライティングの直後に置く、など）は、実装計画の並びとして残す。未確認事項 U-02 の 6 つの要件（FR-HIE-03、FR-SV-02、FR-PRJ-03〜05、FR-ECS-04）は、範囲を狭めず、丸ごと Volume のあとに作る。この草案のほかの行と、ほかの草案、notes に残るマイルストーンの表記は、当時の記録として書き換えない | 利用者の決定 | 11-20 |
| D-PH-09 | 実装は、1 つのプロンプトで、実装計画の最後まで進める。(1) 動作検証とコードレビューは、実装するエージェントが、機能のまとまりごとにサブエージェント（役割とモデルは development-rules §3）を起こして行う。人に「レビューしますか」と聞かない。(2) 人の承認が要る作業（新しい golden の承認、L3 の目視）は、すべて作り終えたあとにまとめて行う。それまでは「未承認」の印を付けて先へ進む（D-TST-03 の「マイルストーンの最後」を読み替える）。(3) 未確定事項は、実装を始める前にすべて片付ける。実装中は、未確定の項目で止まらない前提にする。作業の単位は要件（ID）とし、状態は実装計画に書く。D-ENV-06〜08（タスクとセッションの単位、マイルストーン内の書き込み先）は、この決定で使わない。D-ENV-09（自己登録）は残す | 利用者の決定 | 11-20 |
| D-PH-10 | 未確定事項を、仕分けの推奨案でまとめて決めた（2026-11-21）。中身は各仕様書に書き、未確定事項から消した。実装中に測るものは「実装で確定すること」に移し、暫定値で進めて最後の人の確認で決める。利用者の判断が要った 22 件もおすすめどおり（UI 自動化は FlaUI、目視はセルルックの見比べ・デモの通し再生・HDR 表示・資材の台帳だけ、SKIP は合格に数えない、FXAA と Rendering Debugger のオーバーレイは任意、空は Physically Based Sky だけ、など） | 利用者の決定 | 11-21 |

| フェーズ | マイルストーン | 内容 |
|---|---|---|
| Phase 1 | M0 → M1 → M2 → M4-01 → M4-02 | Unity 風エディタの見た目と Rendering Debugger の土台 |
| Phase 2 | M3 → M3.5 → M4-03〜M4-06 → M5 | フォトリアルの土台、セルルック、ポストプロセス、TAA と画面空間エフェクト。デモ v1 |
| Phase 3 | M6 | Surface Cache GI。デモ v2 |
| Phase 4 | M7 | アップスケーラと性能 |

## 15. 検証

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-TST-01 | 検証は下の 4 レベルで行う | 検証はコストが高いので、安いレベルで済むように設計する | 11-18 |
| D-TST-02 | `Tests/RunTests.bat` 1 回で L0〜L2 をまとめて実行し、結果を 1 つのテキストに出す | ツールの呼び出し 1 回で検証を終える | 11-18 |
| D-TST-03 | 目視（L3）はマイルストーンの最後だけにする | | 11-18 |
| D-TST-04 | 許容値は下の表を初期値とする。変えるときは先にこの表を書き換え、下の変更履歴に理由を残してから実装とテストを直す。GPU やドライバが変わったら golden を作り直し、その記録も残す | | 11-18 |
| D-TST-05 | テストシーンは下の表の通り。新しいシーンは 01_requirements.md の FR-TST-04 | | 11-18 |
| D-TST-06 | エディタは ViewModel とコマンドの単体テスト（C#）を L1 に足す（D-EDT-13） | | 11-19 |
| D-TST-07 | セルルックは UniVRM との見比べ（L3）を行う。スキニングは GPU の結果を読み戻して CPU 参照実装と比べ、ポーズを付けたモデルの画像テストも作る | | 11-19 |

検証のレベル（D-TST-01）:

| レベル | 内容 | コスト | いつ |
|---|---|---|---|
| L0 | ビルド ＋ D3D12 Debug Layer（必要に応じて GPU-Based Validation）でエラー 0 | 低 | 毎タスク |
| L1 | 単体テスト: C++（doctest）は Volume のブレンド、Reflection / シリアライズの往復、ECS、ハッシュ関数、LUT の CPU 参照実装など。C# は ViewModel、コマンド、Undo、メッセージの往復 | 低 | 毎タスク |
| L2 | ヘッドレスの画像テスト: テストシーンを N フレーム描いて golden と比べる | 中 | 描画が変わるタスク |
| L3 | 目視と PIX キャプチャ | 高 | マイルストーンの最後だけ |

テストシーン（D-TST-05）:

| シーン | 目的 |
|---|---|
| `test_triangle` / `test_textured_quad` | RHI の基本 |
| `test_furnace` | 白い球を一様な白い環境に置き、エネルギー保存を確かめる |
| `test_cornell_box` | GI の色の回り込み、パストレーサとの比較 |
| `test_sponza` | 総合（影・IBL・GI・PP） |
| `test_volume_blend` | Global と Local の重なり、priority、blendDistance |
| `test_pp_<effect>` | エフェクト単体 |

許容値（D-TST-04。初期値）:

| テスト | 指標 | 許容値 |
|---|---|---|
| Volume のブレンド（CPU） | 期待値との差 | ≤ 1e-5 |
| シリアライズの往復 | 差分 | 完全一致 |
| LUT（GPU と CPU 参照実装） | 各チャンネルの最大誤差 | ≤ 2/255 |
| 画像テスト（決定的なパス、同じマシン） | 平均絶対誤差 / 最大誤差 | ≤ 1/255 / ≤ 8/255 |
| ホワイトファーネス | 球と背景の輝度差 | ≤ 2% |
| PBR Neutral / ACES 2.0 | 公式実装・OCIO の出力との最大誤差 | ≤ 2/255 |
| SCGI とパストレーサ（Cornell Box、間接拡散のみ、収束後） | 相対平均誤差 | ≤ 15% |
| SCGI の時間安定性（静止カメラ 60 フレーム） | 画素ごとの標準偏差の平均（相対） | ≤ 2% |
| SCGI の色の回り込み（CPU 読み戻し） | 赤い壁付近の床パッチの R/G | ≥ 1.2 |

許容値・golden の変更履歴:

| 日付 | 対象 | 変更内容 | 理由 |
|---|---|---|---|
| — | — | — | — |

## 16. 変更履歴

| 日付 | 内容 |
|---|---|
| 2026-11-18 | 計画書 v0.1（DX12_Engine_Plan.md）を作成。エディタは Dear ImGui の案 |
| 2026-11-19 | エディタを WPF に変更（D-EDT-01〜14）。Rendering Debugger を Phase 1 に前倒し（D-DBG）。配置の仕様を追加（D-EDT-12）。セルルック（MToon）とスキニングを追加（D-SCOPE-05、D-TOON）。PBR Neutral を M3 に前倒し（D-PP-06）。計画を 4 ファイルに分けた（D-DOC-01） |
| 2026-11-19 | プロセス構成を「ランタイム分離」に変更（D-EDT-03〜06、D-EDT-10、D-EDT-15）。データの持ち主がエンジンからエディタに移った。ECS ベースにすることを明記（D-ECS-01〜05）。版を v0.3 にした |
| 2026-11-19 | 到達点を「1 日の経過デモ」にした（D-SCOPE-09、D-PH-07）。簡易な再生を持つことにした（D-EDT-14）。ボーンのアニメーション再生を入れた（D-ANIM-01〜03、D-TOON-07）。時刻を 0〜1 の float で表し、0 時から 24 時に対応させることにした（D-TOD-01〜03）。概要（00_overview.md）を足した（D-DOC-03）。版を v0.5 にした |
| 2026-11-19 | 「作らない」としていたエディタの機能（Prefab、複数シーンの同時編集、プラグイン、ショートカットの変更、UI の多言語化、地形、大量配置）を「作りたいもの」に移した（D-SCOPE-10、D-EDT-12）。ゲームロジック用のスクリプトは作らないまま。「時期未定」としていた複数選択での同時編集、Inspector のロック、サムネイル、自動保存、レイアウトの切替、Preferences、矩形選択は「作らない」に移した（D-SCOPE-11）。Hierarchy と Project の検索は M2 で作ることにした（D-SCOPE-12）。残りの「時期未定」のエディタ機能（視点切替キューブ、スナップの拡張、コンポーネントのコピー / ペースト、Project Settings など）も「作らない」に移した（D-SCOPE-13）。「作りたいもの」に移した 7 項目も取りやめ、「作らない」に戻した（D-SCOPE-10） |
| 2026-11-20 | 完成の定義を草案の全範囲とした（D-SCOPE-14）。D-EDT-05（2 プロセス）は、再検討の保険なしで維持する。D-PH-04 は変更しない。04 の未確定事項は推奨案どおり決定した（決定内容は 06 §3）。版を v0.6 にした |
| 2026-11-20 | デモの資材と、再生中の操作を決めた（利用者の決定）。Animator がクリップの一覧を持ち、ブレンドなしで瞬時に差し替える（D-ANIM-04）。再生中のキー入力とカメラ（D-PLAY-01〜03）。資材は同梱し、利用は非営利。キャラクター、背景、モーションの入手元（D-AST-01〜04。§18）。行の追加だけで、既存の行は変えていない（D-ANIM-02、Q-TOON-01、Q-ANIM-01、Q-DEMO-01 の文面の書き換えは、未確認事項 U-10 の一括書き換えで行う）。版を v0.7 にした |
| 2026-11-20 | `.meta` の中身も Unity を手本にすることにした（D-ENG-11。利用者の決定） |
| 2026-11-20 | `.meta` のファイルの形式を YAML にした（D-ENG-12。利用者の決定）。YAML を読み書きするライブラリは決めていない（D-ENG-05 に無い） |
| 2026-11-20 | `.meta` は、エディタとランタイムの両方が読むことにした（D-ENG-13。利用者の決定。同じ日の「当面、エディタだけ」から変更）。C++ で YAML を読むライブラリは決めていない（D-ENG-05 に無い） |
| 2026-11-20 | システムの実行段階を 3 つにし（D-ECS-06）、段階の中の順番を前後の指定で決めることにした（D-ECS-07）。利用者の決定 |
| 2026-11-20 | エディタ側のコンポーネントのデータを、汎用の入れ物で持つことにした（D-ECS-08。利用者の決定） |
| 2026-11-20 | エンティティの GUID とアセットの GUID を、別々の表で管理することにした（D-CNV-07。利用者の決定） |
| 2026-11-20 | マイルストーンとフェーズをなくした（D-PH-08。利用者の決定）。作る順番は docs/実装計画.md に移した。仕様書の要件の表から「マイルストーン」の列を消した。未確認事項 U-02 の 6 つの要件は、範囲を狭めないことにした |
| 2026-11-20 | 1 つのプロンプトで最後まで実装する進め方にした（D-PH-09。利用者の決定）。検証とレビューはサブエージェントで行い、人の承認は最後にまとめ、未確定事項は実装の前に片付ける |
| 2026-11-21 | SH9 ができるまでの GI Equalization を決めた（D-TOON-09）。D-PH-09 に、D-ENV-06〜08 を使わないことを足した。実装計画の並びを依存に合わせて直した（利用者の決定。おすすめどおり） |
| 2026-11-21 | GUID ができるまでの Profile の指し方を決めた（D-VOL-11。利用者の決定） |
| 2026-11-21 | rapidyaml のエラーの受け方を改めた（D-ENG-14。例外で受け、`.meta` を読む関数の中だけで捕まえる）。C# の YAML のライブラリを VYaml にした（D-ENG-15）。利用者の決定 |
| 2026-11-21 | 未確定事項を推奨案でまとめて決めた（D-PH-10）。rapidyaml を足した（D-ENG-14）。アイドルの入手元を改めた（D-AST-09）。利用者の決定 |
| 2026-11-21 | 使うライブラリと資材を足した: ufbx（D-ENG-16）、FlaUI（D-ENG-17）、フォントとアイコン（D-ENG-18）。プロトコルの版は完全一致だけを許す（X-20。仕様書 21）。利用者の決定（D-PH-10） |
| 2026-11-20 | 資材の置き場所を決めた（D-AST-05〜08。利用者の決定）。`Assets/` に置き、Git LFS は使わない。アイドルは確認が済むまで置かない。歩行は自作のスクリプトで変換した（D-AST-04 の bvh2vrma を置き換える） |

## 17. 参考資料

### エディタの UI フレームワーク（D-EDT-01〜07）
- RE ENGINE での Macro（Plug-in）機能の紹介（CEDEC 2017）: https://www.docswell.com/s/CAPCOM_RandD/ZNR36R-cedec2017
- ラピッドイテレーションを実現する RE ENGINE の設計: https://www.docswell.com/s/CAPCOM_RandD/KQQWMK-2022-07-15-133419
- RE ENGINE ツールの UX 改善その後（RE:2023）: https://www.docswell.com/s/CAPCOM_RandD/5Q87JX-RE2023
- 家庭用ゲーム開発におけるゲームエディタの基礎設計と、安定かつ高速なアセット管理について（CEDEC 2019）: https://cedec.cesa.or.jp/2019/session/detail/s5c6542b7f0d86.html
- FINAL FANTASY XVI の開発環境（CGWORLD、CEDEC 2023）: https://cgworld.jp/article/202310-cedec-ff16-01.html
- Frostbite のツールエンジニア募集（C# / WPF）: https://hitmarker.net/jobs/electronic-arts-software-engineer-2614730
- Ubisoft の C# Tools Programmer 募集: https://hitmarker.net/jobs/ubisoft-c-tools-programmer-714339
- Larian Studios の Tools Programmer 募集: https://outscal.com/us/job/tools-programmer-at-larian-studios-in-quebec-canada-1
- CRYENGINE: Getting Started with Sandbox Editor Programming: https://www.cryengine.com/docs/static/engines/cryengine-5/categories/23756813/pages/26875248
- O3DE AzQtComponents: https://docs.o3de.org/docs/api/frameworks/AzQtComponents
- Valve Hammer 5: https://developer.valvesoftware.com/wiki/Hammer_5
- Ubisoft Sponsors Dear ImGui: https://montreal.ubisoft.com/en/ubisoft-sponsors-user-interface-library-for-c-dear-imgui/
- What's new in WPF（Microsoft Learn）: https://learn.microsoft.com/en-us/dotnet/desktop/wpf/whats-new
- Avalonia 12: https://avaloniaui.net/blog/avalonia-12
- Qt Licensing: https://doc.qt.io/qt-6/licensing.html
- AvalonDock: https://dirkster99.github.io/AvalonDock/
- Rider 2026.1 Release Candidate（混合モードデバッグ）: https://blog.jetbrains.com/dotnet/2026/03/20/rider-2026-1-release-candidate/

### プロセス構成と ECS（D-EDT-03〜06、D-ECS）
- RE ENGINE's Past and Future（RE:2023。ランタイムとツールを別プロセスにしている）: https://www.docswell.com/s/CAPCOM_RandD/ZGXVYD-RE2023
- Unity Entities の Baking overview（編集用のデータと実行用のデータ）: https://docs.unity3d.com/Packages/com.unity.entities@1.2/manual/baking-overview.html
- EnTT: https://github.com/skypjack/entt
- flecs: https://github.com/SanderMertens/flecs
- Bevy Remote Protocol（ECS の中身を外のツールから読み書きする仕組み）: https://docs.rs/bevy_remote

### Rendering Debugger と RenderGraph（D-DBG、D-RG）
- URP でレンダリングデバッガーにコントロールを追加する: https://docs.unity3d.com/ja/6000.0/Manual/urp/features/rendering-debugger-add-controls.html
- DebugDisplaySettingsVolume: https://docs.unity3d.com/Packages/com.unity.render-pipelines.core@17.3/api/UnityEngine.Rendering.DebugDisplaySettingsVolume.html
- Introduction to the render graph system in URP: https://docs.unity.com/en-us/engine/6000.3/manual/render-pipelines/universal-render-pipeline/customizing-urp/render-graph/introduction
- Render Graph Viewer window reference: https://docs.unity3d.com/Manual/urp/render-graph-viewer-reference.html

### セルルックとスキニング（D-TOON）
- VRM 1.0: https://vrm.dev/vrm1/
- VRMC_materials_mtoon 1.0: https://github.com/vrm-c/vrm-specification/blob/master/specification/VRMC_materials_mtoon-1.0/README.md
- UniVRM のマテリアル（URP の MToon10）: https://vrm.dev/en/univrm1/material
- URP ShaderLab Pass tags（UniversalForwardOnly）: https://docs.unity3d.com/Manual/urp/urp-shaders/urp-shaderlab-pass-tags.html
- Render passes in the Deferred rendering path in URP: https://docs.unity3d.com/Manual/urp/rendering/render-passes-deferred.html
- Blender 4.2 の Khronos PBR Neutral: https://wiki.blender.org/release_notes/4.2/rendering/
- VRM Animation（VRMC_vrm_animation 1.0）: https://github.com/vrm-c/vrm-specification/tree/master/specification/VRMC_vrm_animation-1.0

### 計画書 v0.1 からの引き継ぎ
- Surface Cache GI Preview（Unity Discussions）: https://discussions.unity.com/t/surface-cache-gi-preview/1720494
- Surface Cache GI Volume Override reference（Unity 6.7）: https://docs.unity.com/en-us/engine/6000.7/manual/lighting-overview/lighting/surface-cache-gi-volume-override-reference
- Preview of Screen Space Reflections for URP: https://discussions.unity.com/t/preview-of-screen-space-reflections-for-urp/1721494
- Preview of URP GTAO: https://discussions.unity.com/t/preview-of-urp-ground-truth-ambient-occlusion-gtao/1724061
- URP Post-processing Volume Overrides（6.7）: https://docs.unity.com/en-us/engine/6000.7/manual/post-processing-and-full-screen-effects/urp/effect-list
- DirectX 12 Agility SDK Downloads: https://devblogs.microsoft.com/directx/directx12agility/
- Shader Model 6.9 Retail: https://devblogs.microsoft.com/directx/shader-model-6-9-retail-and-more/
- Dear ImGui: https://github.com/ocornut/imgui
- ImGuizmo: https://github.com/CedricGuillemet/ImGuizmo
- D3D12 Memory Allocator: https://github.com/GPUOpen-LibrariesAndSDKs/D3D12MemoryAllocator
- EnTT: https://github.com/skypjack/entt
- Lumen（SIGGRAPH 2022 Advances）: https://advances.realtimerendering.com/s2022/SIGGRAPH2022-Advances-Lumen-Wright%20et%20al.pdf
- GIBS（EA SEED）: https://www.ea.com/seed/news/siggraph21-global-illumination-surfels
- SHARC: https://github.com/NVIDIA-RTX/SHARC
- kajiya の GI 解説: https://github.com/EmbarkStudios/kajiya/blob/main/docs/gi-overview.md
- ACES 2.0: https://docs.acescentral.com/background/about-aces-2/
- OCIO 2.5: https://opencolorio.readthedocs.io/en/latest/releases/ocio_2_5.html
- Khronos PBR Neutral: https://github.com/KhronosGroup/ToneMapping/tree/main/PBR_Neutral
- Hillaire 2020: https://sebh.github.io/publications/egsr2020.pdf
- XeGTAO: https://github.com/GameTechDev/XeGTAO
- Next Generation Post Processing in Call of Duty: Advanced Warfare: http://www.iryoku.com/next-generation-post-processing-in-call-of-duty-advanced-warfare

## 18. 資材（デモ用のモデル、モーション、背景）

2026-11-20 に追加。節を末尾に置いたのは、既存の節番号をずらさないため。資材ごとの入手元、ライセンス、確認できていないことは、[仕様書の 43_資材](../仕様書/キャラクター/43_資材.md) に書く。

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-AST-01 | デモの資材（モデル、モーション、背景）は、リポジトリにアセットとして置く（同梱する）。利用は非営利 | 利用者の決定 | 11-20 |
| D-AST-02 | キャラクターは、pixiv の公式サンプル `VRM1_Constraint_Twist_Sample.vrm`（VRM 1.0）を使う。3D モデルの自作はしない。VRoid Studio でも作らない。04 の Q-TOON-01（VRoid Studio で自作）を置き換える | 利用者の決定。meta で、再配布できることを確かめた（2026-11-20） | 11-20 |
| D-AST-03 | 背景（屋外シーン）は、KayKit の City Builder Bits と Forest Nature Pack の無料版（glTF）を使う | 利用者の決定。配布物の中のライセンスの文で、CC0 を確かめた。建物の縮尺が小さいと分かったあとも、KayKit のままにすると利用者が確認した（2026-11-20） | 11-20 |
| D-AST-04 | モーションは、アイドルと歩行の 2 本。形式は `.vrma`。アイドルは ChatVRM の `idle_loop.vrma`。歩行は Bandai Namco Research Motion Dataset の BVH（CC BY-NC 4.0）を bvh2vrma で `.vrma` に変換する | 利用者の決定。歩行の `.vrma` の配布物が見つからなかったため、変換で作る | 11-20 |
| D-AST-05 | デモの資材は、リポジトリ直下の `Assets/` に置く。置くのは使うファイルだけ（背景は glTF だけ。FBX、OBJ、zip は置かない）。資材のフォルダごとに、配布元の LICENSE をそのまま置く。`.meta` は手では作らない（書くのはエディタ。D-ENG-13）。あとで別のフォルダへ移してもよい | 利用者の決定（勧めのとおり）。エディタの図の最上位のフォルダの名前（Assets）と同じにした | 11-20 |
| D-AST-06 | 資材は Git にそのまま入れる。Git LFS は使わない。1 ファイルが 100 MB に近づくものを足すときに考え直す | 利用者の決定（勧めのとおり）。置いた合計は約 15 MB、最大は VRM の約 10.8 MB | 11-20 |
| D-AST-07 | アイドル（`idle_loop.vrma`）は、MIT License の対象かの確認が済むまで、リポジトリに置かない | 利用者の決定（勧めのとおり）。同梱できると確認できたものだけを置く（FR-AST-01） | 11-20 |
| D-AST-08 | 歩行の `.vrma` は、自作の変換スクリプトで BVH から作る。スクリプトと、元の BVH、README は `Tools/AssetConvert/` に置く（Python）。D-AST-04 の「bvh2vrma で変換する」を置き換える | 利用者の決定（勧めのとおり）。元の BVH のレストの姿勢が T ポーズではなく、bvh2vrma には T ポーズに直す処理が無いため | 11-20 |
| D-AST-09 | アイドルは、歩行と同じデータセット（CC BY-NC 4.0）から立っている区間を切り出して作る。適した区間が無ければ、ChatVRM の `idle_loop.vrma` をリポジトリ直下の MIT が及ぶと解して置く。D-AST-07 をこの範囲で改める | 未確定事項 P-43-05 の推奨。利用者の決定 | 11-21 |
