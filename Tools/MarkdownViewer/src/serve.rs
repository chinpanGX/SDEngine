//! 手元のサーバー。127.0.0.1 だけで待ち、`.md` を変換したページと、ほかのファイルを返す。
//! フォルダの外を指す要求と、名前が `.` で始まるものには 404 を返す。
//! フォルダの変更は `/__events`（Server-Sent Events）で知らせ、ページは自分を読み直す。

use std::convert::Infallible;
use std::fs;
use std::io;
use std::net::{Ipv4Addr, SocketAddr};
use std::path::{Path, PathBuf};
use std::sync::Arc;

use axum::Router;
use axum::extract::State;
use axum::http::header::{ALLOW, CONTENT_TYPE, X_CONTENT_TYPE_OPTIONS};
use axum::http::{Method, StatusCode, Uri};
use axum::response::sse::{Event, Sse};
use axum::response::{IntoResponse, Response};
use axum::routing::get;
use tokio::net::TcpListener;
use tokio::sync::broadcast;
use tokio::task::JoinHandle;
use tokio_stream::wrappers::BroadcastStream;
use tokio_stream::{Stream, StreamExt};

use crate::layout;
use crate::links::rewrite_links;
use crate::site::Site;
use crate::watch::watch;

/// サーバーのページにだけ足すスクリプト。知らせが続く間は待ち、止んでから 1 回だけ読み直す。
pub const RELOAD_SCRIPT: &str = r#"<script>
(() => {
  let timer;
  new EventSource("/__events").onmessage = () => {
    clearTimeout(timer);
    timer = setTimeout(() => location.reload(), 100);
  };
})();
</script>
"#;

/// 要求に答えるのに要るもの。
#[derive(Clone)]
struct App {
    /// 見せるフォルダ（リンクを解いた形）。
    root: Arc<PathBuf>,
    /// フォルダの変更の知らせの送り手。
    changes: broadcast::Sender<()>,
}

/// `root` のフォルダを 127.0.0.1 の `port` で見せ、止められるまで待つ。
pub async fn serve(root: &Path, port: u16) -> io::Result<()> {
    let (addr, server) = start(root, port).await?;
    println!("http://{addr}/");
    server.await?
}

/// `root` のフォルダを 127.0.0.1 の `port`（0 なら OS が選ぶ）で待ち始め、待つアドレスとサーバーのタスクを返す。
pub async fn start(root: &Path, port: u16) -> io::Result<(SocketAddr, JoinHandle<io::Result<()>>)> {
    // リンクを解いた形にしておき、返すファイルがこの下にあるかを比べる。
    let root = Arc::new(root.canonicalize()?);
    let listener = TcpListener::bind((Ipv4Addr::LOCALHOST, port)).await?;
    let addr = listener.local_addr()?;
    // 見張りは、待ち始める前に有効にしておく（始めた直後の変更を取りこぼさない）。
    let (watcher, changes) = watch(&root)?;
    let app = Router::new()
        .route("/__events", get(events))
        .fallback(handle)
        .with_state(App { root, changes });
    let server = tokio::spawn(async move {
        // 見張りは、サーバーが止まるまで持っておく。
        let _watcher = watcher;
        axum::serve(listener, app).await
    });
    Ok((addr, server))
}

/// 1 つの要求に答える。返せるものが無ければ 404。
async fn handle(State(app): State<App>, method: Method, uri: Uri) -> Response {
    if method != Method::GET && method != Method::HEAD {
        return (StatusCode::METHOD_NOT_ALLOWED, [(ALLOW, "GET, HEAD")]).into_response();
    }
    respond(&app.root, uri.path()).unwrap_or_else(|| StatusCode::NOT_FOUND.into_response())
}

/// フォルダの変更を、つないでいる間ずっと知らせる。
async fn events(State(app): State<App>) -> Sse<impl Stream<Item = Result<Event, Infallible>>> {
    // 受け取りが遅れて溢れた時（`Err`）も、変更があったことに変わりは無いので知らせる。
    let changes = BroadcastStream::new(app.changes.subscribe());
    Sse::new(changes.map(|_| Ok(Event::default().data("changed"))))
}

/// URL のパス（デコードする前）が指すページかファイルを返す。
fn respond(root: &Path, url_path: &str) -> Option<Response> {
    let decoded = percent_decode(url_path.strip_prefix('/')?)?;
    // 一覧は要求のたびに読み直す。名前が `.` で始まるものは一覧に無い。
    let site = Site::load(root, "/").ok()?;
    let rel = candidates(&decoded)
        .into_iter()
        .find(|rel| site.contains(rel))?;
    // 一覧にあっても、シンボリックリンクがフォルダの外を指していれば返さない。
    let file = root.join(&rel).canonicalize().ok()?;
    if !file.starts_with(root) {
        return None;
    }
    if rel.ends_with(".md") {
        let titles = layout::load_titles(root, &site).ok()?;
        let md = fs::read_to_string(&file).ok()?;
        let (rendered, _) = rewrite_links(&site, &rel, &md);
        let html = layout::page(&site, &titles, &rel, &rendered);
        // `build` の静的サイトには要らないので、ここで足す。
        let html = html.replacen("</body>", &format!("{RELOAD_SCRIPT}</body>"), 1);
        return Some(([(CONTENT_TYPE, "text/html; charset=utf-8")], html).into_response());
    }
    let bytes = fs::read(&file).ok()?;
    let headers = [
        (CONTENT_TYPE, content_type(&rel)),
        (X_CONTENT_TYPE_OPTIONS, "nosniff"),
    ];
    Some((headers, bytes).into_response())
}

/// デコードした URL のパスから、返すファイルの相対パスの候補を作る（`site::url_of` の逆）。
/// `..`、空の成分（`//`）、`\`、ドライブの `:` を含むパスには候補が無い。
fn candidates(decoded: &str) -> Vec<String> {
    let Some(dir) = decoded
        .strip_suffix('/')
        .or(decoded.is_empty().then_some(""))
    else {
        return if is_inside(decoded) {
            vec![decoded.to_string()]
        } else {
            Vec::new()
        };
    };
    if dir.is_empty() {
        vec!["index.md".to_string()]
    } else if is_inside(dir) {
        vec![format!("{dir}/index.md"), format!("{dir}.md")]
    } else {
        Vec::new()
    }
}

/// 相対パスのどの成分も、フォルダの外や隠したものを指さなければ真。
fn is_inside(rel: &str) -> bool {
    !rel.contains(['\\', ':', '\0'])
        && rel
            .split('/')
            .all(|part| !part.is_empty() && !part.starts_with('.'))
}

/// `%XX` を 1 回だけ元のバイトに戻す。形が崩れているか、UTF-8 でなければ `None`。
fn percent_decode(text: &str) -> Option<String> {
    let mut bytes = Vec::with_capacity(text.len());
    let mut rest = text.as_bytes();
    while let Some((&byte, tail)) = rest.split_first() {
        if byte == b'%' {
            let hex = std::str::from_utf8(tail.get(..2)?).ok()?;
            bytes.push(u8::from_str_radix(hex, 16).ok()?);
            rest = &tail[2..];
        } else {
            bytes.push(byte);
            rest = tail;
        }
    }
    String::from_utf8(bytes).ok()
}

/// 拡張子から `Content-Type` を決める。知らない拡張子はバイト列として返す。
fn content_type(path: &str) -> &'static str {
    let extension = path.rsplit_once('.').map_or("", |(_, e)| e);
    match extension.to_ascii_lowercase().as_str() {
        "png" => "image/png",
        "jpg" | "jpeg" => "image/jpeg",
        "gif" => "image/gif",
        "webp" => "image/webp",
        "svg" => "image/svg+xml",
        "css" => "text/css; charset=utf-8",
        "js" => "text/javascript; charset=utf-8",
        "json" => "application/json",
        "txt" => "text/plain; charset=utf-8",
        "html" | "htm" => "text/html; charset=utf-8",
        "pdf" => "application/pdf",
        _ => "application/octet-stream",
    }
}
