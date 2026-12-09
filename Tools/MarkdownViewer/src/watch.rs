//! フォルダの変更の見張り。変更があるたびに、つないでいる全員に知らせる。

use std::io;
use std::path::Path;

use notify::{RecommendedWatcher, RecursiveMode, Watcher};
use tokio::sync::broadcast;

/// `root`（リンクを解いた形）の下を見張り始める。返した見張りを捨てると止まる。
/// 知らせは変更があったことだけを運ぶ。一覧とページは、要求のたびにサーバーが読み直す。
pub fn watch(root: &Path) -> io::Result<(RecommendedWatcher, broadcast::Sender<()>)> {
    // 受け手が遅れて溢れても「変更があった」ことは伝わるので、小さくてよい。
    let (changes, _) = broadcast::channel(16);
    let sender = changes.clone();
    let base = root.to_path_buf();
    // この関数は notify のスレッドで呼ばれる。`send` は待たないので、そのまま呼べる。
    let mut watcher = notify::recommended_watcher(move |event: notify::Result<notify::Event>| {
        let Ok(event) = event else { return };
        // 読んだだけの知らせ（Linux）で読み直すと、読み直しがまた知らせを起こす。
        if event.kind.is_access() || event.paths.iter().all(|path| is_hidden(&base, path)) {
            return;
        }
        // 受け手がいない時の失敗は捨てる。
        let _ = sender.send(());
    })
    .map_err(io::Error::other)?;
    watcher
        .watch(root, RecursiveMode::Recursive)
        .map_err(io::Error::other)?;
    Ok((watcher, changes))
}

/// `root` からの相対パスに、名前が `.` で始まる成分があれば真（サーバーが見せないもの）。
fn is_hidden(root: &Path, path: &Path) -> bool {
    path.strip_prefix(root).is_ok_and(|rel| {
        rel.components()
            .any(|part| part.as_os_str().to_string_lossy().starts_with('.'))
    })
}
