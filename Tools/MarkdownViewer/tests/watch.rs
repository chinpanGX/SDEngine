//! 手元のサーバーが、フォルダの変更を見張って知らせ、足した `.md` を木の一覧に入れることを確かめる。

use std::fs;
use std::io::{ErrorKind, Read, Write};
use std::net::{SocketAddr, TcpStream};
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

use markdown_viewer::serve::start;
use tokio::runtime::Runtime;

/// テストごとの一時フォルダに `index.md` だけを置く。
fn make_site(name: &str) -> PathBuf {
    let root = std::env::temp_dir().join(format!(
        "markdown-viewer-watch-{}-{name}",
        std::process::id()
    ));
    let _ = fs::remove_dir_all(&root);
    fs::create_dir_all(root.join(".git")).unwrap();
    fs::write(root.join("index.md"), "# 入口\n").unwrap();
    root
}

/// サーバーを OS が選んだポートで起こす。返した `Runtime` を捨てるとサーバーも止まる。
fn start_server(root: &Path) -> (Runtime, SocketAddr) {
    let runtime = Runtime::new().unwrap();
    let (addr, _server) = runtime.block_on(start(root, 0)).unwrap();
    (runtime, addr)
}

/// `/__events` につなぎ、応答のヘッダが届くまで待つ（届いた時には、もう変更を受け取れる）。
fn open_events(addr: SocketAddr) -> TcpStream {
    let mut stream = TcpStream::connect(addr).unwrap();
    write!(stream, "GET /__events HTTP/1.1\r\nHost: localhost\r\n\r\n").unwrap();
    let head =
        read_until(&mut stream, "\r\n\r\n", Duration::from_secs(2)).expect("ヘッダが届かない");
    let head = head.to_lowercase();
    assert!(head.starts_with("http/1.1 200"), "{head}");
    assert!(head.contains("content-type: text/event-stream"), "{head}");
    stream
}

/// `needle` が届くまで読む。`limit` のうちに届かなければ `None`。
fn read_until(stream: &mut TcpStream, needle: &str, limit: Duration) -> Option<String> {
    let end = Instant::now() + limit;
    let mut text = String::new();
    let mut buffer = [0u8; 1024];
    while !text.contains(needle) {
        let rest = end.checked_duration_since(Instant::now())?;
        stream
            .set_read_timeout(Some(rest.max(Duration::from_millis(1))))
            .unwrap();
        match stream.read(&mut buffer) {
            Ok(0) => return None,
            Ok(n) => text.push_str(&String::from_utf8_lossy(&buffer[..n])),
            Err(e) if matches!(e.kind(), ErrorKind::WouldBlock | ErrorKind::TimedOut) => {
                return None;
            }
            Err(e) => panic!("{e}"),
        }
    }
    Some(text)
}

/// ページを取り、本文を返す。
fn get_page(addr: SocketAddr, target: &str) -> String {
    let mut stream = TcpStream::connect(addr).unwrap();
    write!(
        stream,
        "GET {target} HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"
    )
    .unwrap();
    let mut response = String::new();
    stream.read_to_string(&mut response).unwrap();
    assert!(response.starts_with("HTTP/1.1 200"), "{response}");
    response
}

#[test]
fn changed_markdown_is_notified_within_two_seconds() {
    let root = make_site("changed");
    let (_runtime, addr) = start_server(&root);
    let mut events = open_events(addr);

    fs::write(root.join("index.md"), "# 書き換えた\n").unwrap();

    let event = read_until(&mut events, "data:", Duration::from_secs(2));
    assert!(event.is_some(), "2 秒以内にイベントが届かない");
}

#[test]
fn hidden_names_are_not_notified() {
    let root = make_site("hidden");
    let (_runtime, addr) = start_server(&root);
    let mut events = open_events(addr);

    fs::write(root.join(".git/config"), "x").unwrap();
    fs::write(root.join(".draft.md"), "# 下書き\n").unwrap();

    let event = read_until(&mut events, "data:", Duration::from_millis(500));
    assert_eq!(event, None);
}

#[test]
fn added_markdown_appears_in_the_tree() {
    let root = make_site("added");
    let (_runtime, addr) = start_server(&root);
    assert!(!get_page(addr, "/").contains("guides/added"));
    let mut events = open_events(addr);

    fs::create_dir_all(root.join("guides")).unwrap();
    fs::write(root.join("guides/added.md"), "# 足したページ\n").unwrap();

    let event = read_until(&mut events, "data:", Duration::from_secs(2));
    assert!(event.is_some(), "2 秒以内にイベントが届かない");
    // ブラウザが読み直すのと同じに、サーバーを起こし直さずにページを取り直す。
    let page = get_page(addr, "/");
    assert!(page.contains("guides/added"), "{page}");
    assert!(page.contains("足したページ"), "{page}");
}

#[test]
fn pages_reload_themselves_on_events() {
    let root = make_site("script");
    let (_runtime, addr) = start_server(&root);

    let page = get_page(addr, "/");

    assert!(page.contains(r#"new EventSource("/__events")"#), "{page}");
    assert!(page.contains("location.reload()"), "{page}");
}
