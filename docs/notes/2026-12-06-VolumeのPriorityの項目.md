# Volume の Priority の項目（下書き）

決定ではない。「Global Volume のビジュアルテスト」FR-VT-04 の直しで、仕様書 44 §3.3 の Volume の合成のうち Priority の項目を作らずに残した経緯と、試作の中身の控え。

## 経緯

- 仕様書 44 §3.3 の Volume の合成には Priority の項目がある。Priority を確かめるには、Profile の違う Volume を 2 つ重ね、Priority の大小で前後が入れ替わることを見る。
- ビジュアルテストのハーネス（`Runtime/Runtime/TestScenes.cpp` の `RenderEcsScene`）は、`--volume-profile` で渡した Profile を 1 つしか読まない。2 つ目の Volume が別の Profile を指しても引き当てられないため、ハーネスの手戻りが要る。
- 利用者の指示（2026-12-05）:「動作検証でレッドにならない項目は docs/notes/タスク一覧.md に、まとめて別ブランチで対応したいです」。これにより、FR-VT-04 では Priority の項目を作らない。実装計画 18 の FR-VT-04 の状態は「実装済み・未検証」で、補足に「Priority の項目は未作成（ハーネスの手戻り待ち。タスク一覧）」と書く。
- 仕様書 44 と実装計画 18 は書き換えていない。Priority の項目は、今も FR-VT-04 の受け入れ条件（仕様書 44 §3.3）に入っている。この項目を作るときは、FR-VT-04 の残りとして作る。FR-VT-04 から外して別の要件（FR-VT-01 の作り直しなど）に移すなら、利用者の指示を決定記録に D- として足してから、仕様書 44 と実装計画 18 を書き換える（`docs/rules/documents.md`）。

## ハーネスの直し方

1. `RenderEcsScene` で、シーンに Volume が 2 つ以上あれば、各 Volume の `profile`（リポジトリ直下からの `.volumeprofile` のパス）も `LoadVolumeProfile` で読み、パスを鍵にした map に入れる。Volume が 1 つのシーンは、今までどおり `--volume-profile` の Profile だけを引く。
2. `extract.volume_profiles` の引き当ては、GUID なら `--volume-profile` のパスに読み替え、map から返す。
3. `Tests/Scenes/visual/volume/volume.scene` に、2 つ目の Volume（GameObject の fileID 7、Transform 71、Volume 72。既定は無効、Priority 0、Profile は `vignette.volumeprofile`）を足す。
4. `Tests/Images/Visual/manifest.json` に `volume/priority` を足す（未承認）。
5. 項目の定義 `Tests/Scenes/visual/volume/priority.json` を足す。3 つの描画は次のとおり。各描画の Profile は、ほかの項目と同じく `Build/visual/volume/<項目>/<variant>.volumeprofile` を指す。
   - off: fileID 62 の Profile を off 用に差し替える。
   - swap: 72 を有効にし、Priority を -1（打ち消しの Volume の下）にする。
   - on: 72 を有効にし、Priority を 1（打ち消しの Volume の上）にする。
6. 応答の検査は、corner の平均輝度の順を、on と off、on と swap で比べる。

## 試作の中身

試作は `Build/handoff/FR-VT-04/priority/` に置いた（Build/ は Git に入らないため、中身をここに写す）。ビルドと描画では確かめていない。

`priority.json`:

```json
{
  "scene": "Tests/Scenes/visual/volume/volume.scene",
  "args": ["--asset-root", "Material", "--volume-profile", "Tests/Scenes/visual/volume/profiles/vignette.volumeprofile"],
  "variants": [
    {"name": "off", "overrides": [{"file_id": 62, "key": "m_Profile", "value": "\"Build/visual/volume/priority/off.volumeprofile\""}]},
    {"name": "swap", "overrides": [{"file_id": 62, "key": "m_Profile", "value": "\"Build/visual/volume/priority/swap.volumeprofile\""}, {"file_id": 72, "key": "m_Enabled", "value": 1}, {"file_id": 72, "key": "m_Priority", "value": -1}]},
    {"name": "on", "overrides": [{"file_id": 62, "key": "m_Profile", "value": "\"Build/visual/volume/priority/on.volumeprofile\""}, {"file_id": 72, "key": "m_Enabled", "value": 1}, {"file_id": 72, "key": "m_Priority", "value": 1}]}
  ],
  "responses": [
    {"region": "corner", "metric": "luminance_mean", "order": ["on", "off"]},
    {"region": "corner", "metric": "luminance_mean", "order": ["on", "swap"]}
  ]
}
```

`harness.patch`（impl/18c の FR-VT-04 の時点に対する差分）:

```diff
diff --git a/Runtime/Runtime/TestScenes.cpp b/Runtime/Runtime/TestScenes.cpp
index 378c75d0..dca8d913 100644
--- a/Runtime/Runtime/TestScenes.cpp
+++ b/Runtime/Runtime/TestScenes.cpp
@@ -7,6 +7,7 @@
 #include <format>
 #include <fstream>
 #include <iterator>
+#include <map>
 #include <span>
 #include <vector>
 
@@ -75,6 +76,7 @@
 #include "Scene/TimeOfDaySystem.h"
 #include "Scene/Transform.h"
 #include "Scene/TransformSystem.h"
+#include "Scene/Volume.h"
 
 namespace SDEngine
 {
@@ -1090,12 +1092,45 @@ namespace SDEngine
                 }
                 // Volume の m_Profile はパスか GUID（エディタで保存したシーンは GUID）。表にあれば GUID でも引く。
                 const std::optional<Asset::AssetGuid> guid = registry.FindGuid(options.volume_profile);
+                // Volume が 2 つ以上あり、別の Profile をリポジトリ直下からのパスで指していれば、それも読む（Priority
+                // のように、Profile の違う Volume を重ねる項目のため）。Volume が 1 つのシーンは、今までどおり
+                // volume_profile だけを引く。
+                auto loaded = std::make_shared<std::map<std::string, RenderPipeline::VolumeProfile, std::less<>>>();
+                loaded->emplace(options.volume_profile, std::move(*profile));
+                std::vector<std::string> references;
+                scene.ForEach<Scene::Volume>(
+                    [&](Scene::Entity entity) { references.push_back(entity.Read<Scene::Volume>().profile); });
+                if (references.size() < 2)
+                {
+                    references.clear();
+                }
+                for (const std::string& reference : references)
+                {
+                    const std::filesystem::path path = data_directory.parent_path().parent_path() / reference;
+                    if (loaded->contains(reference) || !reference.ends_with(".volumeprofile") ||
+                        !std::filesystem::exists(path))
+                    {
+                        continue;
+                    }
+                    auto other = RenderPipeline::LoadVolumeProfile(path);
+                    if (!other)
+                    {
+                        LogError(std::format("Volume Profile を読めない（{} 行目）: {}", other.error().line,
+                                             other.error().message));
+                        return std::unexpected(E_FAIL);
+                    }
+                    loaded->emplace(reference, std::move(*other));
+                }
                 // extract はこの関数より長く残るので、Profile は関数に持たせる。
                 extract.volume_profiles = [reference = std::string(options.volume_profile),
                                            guid_text = guid ? guid->ToString() : std::string(),
-                                           loaded = std::make_shared<const RenderPipeline::VolumeProfile>(
-                                               std::move(*profile))](std::string_view asked) {
-                    return asked == reference || (!guid_text.empty() && asked == guid_text) ? loaded.get() : nullptr;
+                                           loaded](std::string_view asked) -> const RenderPipeline::VolumeProfile* {
+                    if (!guid_text.empty() && asked == guid_text)
+                    {
+                        asked = reference;
+                    }
+                    const auto found = loaded->find(asked);
+                    return found != loaded->end() ? &found->second : nullptr;
                 };
             }
             // 環境光は、環境光の設定が ECS に入るまでの仮の値（基準の画像を作ったときの値）。
diff --git a/Tests/Images/Visual/manifest.json b/Tests/Images/Visual/manifest.json
index bc1f53fb..a9d97950 100644
--- a/Tests/Images/Visual/manifest.json
+++ b/Tests/Images/Visual/manifest.json
@@ -100,6 +100,11 @@
       "driver_version": "32.0.16.2114",
       "gpu_name": "NVIDIA RTX Spark N1X (6144-core Blackwell RTX GPU)"
     },
+    "volume/priority": {
+      "approved": false,
+      "driver_version": "32.0.16.2114",
+      "gpu_name": "NVIDIA RTX Spark N1X (6144-core Blackwell RTX GPU)"
+    },
     "volume/screen_space_lens_flare": {
       "approved": false,
       "driver_version": "32.0.16.2114",
diff --git a/Tests/Scenes/visual/volume/volume.scene b/Tests/Scenes/visual/volume/volume.scene
index e5bce5f8..966c2132 100644
--- a/Tests/Scenes/visual/volume/volume.scene
+++ b/Tests/Scenes/visual/volume/volume.scene
@@ -680,3 +680,39 @@ MeshRenderer:
   m_Enabled: 1
   m_Materials:
   - {fileID: 2100000, guid: 6a0000000000000000000000000000a1, type: 2}
+--- !u!1 &7
+GameObject:
+  serializedVersion: 1
+  m_EntityGuid: a6000000000000000000000000000007
+  m_Name: "Priority Volume"
+  m_IsActive: 1
+  m_TagString: "Untagged"
+  m_Layer: 0
+  m_StaticEditorFlags: 0
+  m_Component:
+  - component: {fileID: 71}
+  - component: {fileID: 72}
+--- !u!4 &71
+Transform:
+  serializedVersion: 1
+  m_GameObject: {fileID: 7}
+  m_LocalPosition: {x: 0, y: 0, z: 0}
+  m_LocalRotation: {x: 0, y: 0, z: 0, w: 1}
+  m_LocalScale: {x: 1, y: 1, z: 1}
+  m_Children: []
+  m_Father: {fileID: 0}
+--- !u!114 &72
+MonoBehaviour:
+  serializedVersion: 1
+  m_GameObject: {fileID: 7}
+  m_TypeName: "Volume"
+  m_Enabled: 0
+  m_Mode: 0
+  m_Shape: 0
+  m_BlendDistance: 0
+  m_Weight: 1
+  m_Priority: 0
+  m_Profile: "Tests/Scenes/visual/volume/profiles/vignette.volumeprofile"
+  m_Center: {x: 0, y: 0, z: 0}
+  m_Size: {x: 1, y: 1, z: 1}
+  m_Radius: 0.5
```
