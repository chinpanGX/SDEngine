//! 1,000 個の `.md` のフォルダで、`build` の時間と、`serve` の最初のページの応答の時間を測る。
//! 時間がかかるので通常の `cargo test` では飛ばし、`--release --test perf -- --ignored` で回す。

use std::fs;
use std::io::{Read, Write};
use std::net::{SocketAddr, TcpStream};
use std::path::PathBuf;
use std::sync::Mutex;
use std::time::{Duration, Instant};

use markdown_viewer::build::build;
use markdown_viewer::serve::start;
use tokio::runtime::Runtime;

const DIRS: usize = 20;
const FILES_PER_DIR: usize = 50;
const FILE_BYTES: usize = 10 * 1024;
const BUILD_LIMIT: Duration = Duration::from_secs(10);
const FIRST_PAGE_LIMIT: Duration = Duration::from_millis(200);

/// 2 つの計測が同時に走って CPU を取り合わないよう、1 つずつ回す。
static SERIAL: Mutex<()> = Mutex::new(());

/// 一時フォルダの `site/` に、`dN/fM.md`（各 10 KB ほど）を 1,000 個と `index.md` を作り、フォルダを返す。
/// リンクは同じフォルダの次のファイルを指し、無い先へのリンクにならない。
fn make_large_site(name: &str) -> PathBuf {
    let dir = std::env::temp_dir().join(format!(
        "markdown-viewer-perf-{}-{name}",
        std::process::id()
    ));
    let _ = fs::remove_dir_all(&dir);
    let root = dir.join("site");
    let mut index = String::from("# 入口\n\n");
    for d in 0..DIRS {
        let folder = root.join(format!("d{d}"));
        fs::create_dir_all(&folder).unwrap();
        index.push_str(&format!("- [d{d}](d{d}/f0.md)\n"));
        for f in 0..FILES_PER_DIR {
            let next = (f + 1) % FILES_PER_DIR;
            let mut text = format!("# ページ {d}-{f}\n\n[次のページ](f{next}.md)\n\n");
            let mut section = 0;
            while text.len() < FILE_BYTES {
                section += 1;
                text.push_str(&format!(
                    "## 節 {section}\n\n本文の段落。**太字**と`コード`と[次](f{next}.md)を含む。\
                     Lorem ipsum dolor sit amet, consectetur adipiscing elit.\n\n\
                     - 項目 A\n- 項目 B\n\n```rust\nfn main() {{}}\n```\n\n"
                ));
            }
            fs::write(folder.join(format!("f{f}.md")), text).unwrap();
        }
    }
    fs::write(root.join("index.md"), index).unwrap();
    dir
}

/// `target` を要求し、状態コードを返す。本文は最後まで読む。
fn get_status(addr: SocketAddr, target: &str) -> u16 {
    let mut stream = TcpStream::connect(addr).unwrap();
    write!(
        stream,
        "GET {target} HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"
    )
    .unwrap();
    let mut response = Vec::new();
    stream.read_to_end(&mut response).unwrap();
    let head = String::from_utf8_lossy(&response[..response.len().min(64)]).into_owned();
    head.split(' ').nth(1).unwrap().parse().unwrap()
}

#[test]
#[ignore]
fn build_of_thousand_pages_is_fast() {
    let _serial = SERIAL.lock().unwrap_or_else(|e| e.into_inner());
    let dir = make_large_site("build");
    let started = Instant::now();
    build(&dir.join("site"), &dir.join("out"), "/").unwrap();
    let elapsed = started.elapsed();
    let _ = fs::remove_dir_all(&dir);
    println!("build: {elapsed:?}");
    assert!(elapsed < BUILD_LIMIT, "build が {elapsed:?} かかった");
}

#[test]
#[ignore]
fn first_page_of_thousand_pages_is_fast() {
    let _serial = SERIAL.lock().unwrap_or_else(|e| e.into_inner());
    let dir = make_large_site("serve");
    let runtime = Runtime::new().unwrap();
    let (addr, _server) = runtime.block_on(start(&dir.join("site"), 0)).unwrap();
    // 起動直後の 1 回目を測る（温めない）。
    let started = Instant::now();
    let status = get_status(addr, "/");
    let elapsed = started.elapsed();
    drop(runtime);
    let _ = fs::remove_dir_all(&dir);
    println!("first page: {elapsed:?}");
    assert_eq!(status, 200);
    assert!(
        elapsed < FIRST_PAGE_LIMIT,
        "最初のページに {elapsed:?} かかった"
    );
}
