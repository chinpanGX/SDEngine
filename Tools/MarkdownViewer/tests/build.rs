//! `build` が全ページとファイルと同梱のファイルを書き出し、危ない出力先と無い先へのリンクで
//! 終了コード 1 で終わり、本文の HTML が `serve` と同じになることを確かめる。

use std::collections::BTreeSet;
use std::fs;
use std::io::{Read, Write};
use std::net::{SocketAddr, TcpStream};
use std::path::{Path, PathBuf};
use std::process::Command;

use markdown_viewer::build::{BuildError, MARKER, build};
use markdown_viewer::serve::{RELOAD_SCRIPT, start};
use markdown_viewer::site::Site;
use tokio::runtime::Runtime;

const PNG: &[u8] = &[0x89, b'P', b'N', b'G', 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0xff];

/// テストごとの一時フォルダ。`site/` が元のフォルダで、出力先は隣の `out/` を使う。
fn make_dir(name: &str, files: &[(&str, &[u8])]) -> PathBuf {
    let dir = std::env::temp_dir().join(format!(
        "markdown-viewer-build-{}-{name}",
        std::process::id()
    ));
    let _ = fs::remove_dir_all(&dir);
    for (path, bytes) in files {
        let path = dir.join("site").join(path);
        fs::create_dir_all(path.parent().unwrap()).unwrap();
        fs::write(path, bytes).unwrap();
    }
    dir
}

fn sample(name: &str) -> PathBuf {
    make_dir(
        name,
        &[
            (
                "index.md",
                "# 入口\n\n[b](a/b.md) [a](a/index.md) ![x](img/x.png)\n".as_bytes(),
            ),
            ("a/index.md", "# A\n\n[戻る](../index.md)\n".as_bytes()),
            ("a/b.md", "# B\n\n```rust\nfn main() {}\n```\n".as_bytes()),
            ("ガイド/はじめに.md", "# はじめに\n".as_bytes()),
            ("img/x.png", PNG),
            (".hidden.md", b"# hidden\n"),
            (".git/config", b"x"),
        ],
    )
}

/// `dir` の下のファイルの相対パス（区切りは `/`）。
fn list(dir: &Path) -> BTreeSet<String> {
    fn walk(dir: &Path, prefix: &str, out: &mut BTreeSet<String>) {
        for entry in fs::read_dir(dir).unwrap() {
            let entry = entry.unwrap();
            let path = format!("{prefix}{}", entry.file_name().to_string_lossy());
            if entry.file_type().unwrap().is_dir() {
                walk(&entry.path(), &format!("{path}/"), out);
            } else {
                out.insert(path);
            }
        }
    }
    let mut out = BTreeSet::new();
    walk(dir, "", &mut out);
    out
}

/// 道具の実行ファイルで `build` を実行し、終了コードと標準エラーを返す。
fn run(dir: &Path, base: &str) -> (i32, String) {
    let output = Command::new(env!("CARGO_BIN_EXE_markdown-viewer"))
        .arg("build")
        .arg(dir.join("site"))
        .arg("--output")
        .arg(dir.join("out"))
        .arg("--base-path")
        .arg(base)
        .output()
        .unwrap();
    (
        output.status.code().unwrap(),
        String::from_utf8_lossy(&output.stderr).into_owned(),
    )
}

#[test]
fn writes_pages_files_and_vendor() {
    let dir = sample("list");
    assert_eq!(run(&dir, "/").0, 0);
    let files = list(&dir.join("out"));
    let own: BTreeSet<&str> = files
        .iter()
        .map(String::as_str)
        .filter(|path| !path.starts_with(".viewer/"))
        .collect();
    assert_eq!(
        own,
        BTreeSet::from([
            MARKER,
            "a/b/index.html",
            "a/index.html",
            "img/x.png",
            "index.html",
            "ガイド/はじめに/index.html",
        ])
    );
    assert_eq!(fs::read(dir.join("out/img/x.png")).unwrap(), PNG);
    for vendor in [
        ".viewer/vendor/highlight/highlight.min.js",
        ".viewer/vendor/katex/katex.min.css",
        ".viewer/vendor/katex/fonts/KaTeX_Main-Regular.woff2",
        ".viewer/vendor/mermaid/mermaid.min.js",
    ] {
        assert!(files.contains(vendor), "{vendor} が無い: {files:?}");
    }
}

/// HTML の `href` と `src` の値。
fn urls(html: &str) -> Vec<String> {
    let mut out = Vec::new();
    for attr in ["href=\"", "src=\""] {
        for (start, _) in html.match_indices(attr) {
            let rest = &html[start + attr.len()..];
            out.push(rest[..rest.find('"').unwrap()].to_string());
        }
    }
    out
}

#[test]
fn base_path_prefixes_every_link() {
    let dir = sample("base");
    assert_eq!(run(&dir, "/sd/").0, 0);
    let html = fs::read_to_string(dir.join("out/index.html")).unwrap();
    assert!(html.contains("href=\"/sd/a/b/\""), "{html}");
    assert!(html.contains("href=\"/sd/a/\""), "{html}");
    assert!(html.contains("src=\"/sd/img/x.png\""), "{html}");
    assert!(html.contains("/sd/.viewer/vendor/"), "{html}");
    for page in ["index.html", "a/index.html", "a/b/index.html"] {
        let html = fs::read_to_string(dir.join("out").join(page)).unwrap();
        for url in urls(&html).iter().filter(|url| url.starts_with('/')) {
            assert!(url.starts_with("/sd/"), "{page}: {url}");
        }
    }
}

#[test]
fn refuses_unrelated_folder_and_deletes_nothing() {
    let dir = sample("unrelated");
    fs::create_dir_all(dir.join("out/keep")).unwrap();
    fs::write(dir.join("out/keep/note.txt"), "keep").unwrap();
    let (code, stderr) = run(&dir, "/");
    assert_eq!(code, 1, "{stderr}");
    assert_eq!(
        list(&dir.join("out")),
        BTreeSet::from(["keep/note.txt".to_string()])
    );
}

#[test]
fn rebuilds_over_marker() {
    let dir = sample("marker");
    assert_eq!(run(&dir, "/").0, 0);
    fs::write(dir.join("out/stale.html"), "old").unwrap();
    assert_eq!(run(&dir, "/").0, 0);
    assert!(!dir.join("out/stale.html").exists());
    assert!(dir.join("out/index.html").exists());
}

#[test]
fn refuses_output_inside_source() {
    let dir = sample("inside");
    let site = dir.join("site");
    assert!(matches!(
        build(&site, &site.join("dist"), "/"),
        Err(BuildError::Overlap)
    ));
    assert!(matches!(build(&site, &dir, "/"), Err(BuildError::Overlap)));
    assert!(!site.join("dist").exists());
}

#[test]
fn broken_link_fails_with_file_and_line() {
    let dir = make_dir(
        "broken",
        &[
            ("index.md", "# 入口\n\n[無い](missing.md)\n".as_bytes()),
            ("a.md", "# A\n".as_bytes()),
        ],
    );
    let (code, stderr) = run(&dir, "/");
    assert_eq!(code, 1, "{stderr}");
    assert!(stderr.contains("index.md:3: missing.md"), "{stderr}");
    assert!(!dir.join("out").exists());
}

/// `target` を要求し、本文を返す。
fn get(addr: SocketAddr, target: &str) -> String {
    let mut stream = TcpStream::connect(addr).unwrap();
    write!(
        stream,
        "GET {target} HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"
    )
    .unwrap();
    let mut response = Vec::new();
    stream.read_to_end(&mut response).unwrap();
    let split = response
        .windows(4)
        .position(|w| w == b"\r\n\r\n")
        .expect("ヘッダの終わりが無い");
    assert!(response.starts_with(b"HTTP/1.1 200"), "{target}");
    String::from_utf8(response[split + 4..].to_vec()).unwrap()
}

#[test]
fn page_html_matches_serve() {
    let dir = sample("serve");
    let root = dir.join("site").canonicalize().unwrap();
    build(&root, &dir.join("out"), "/").unwrap();
    let runtime = Runtime::new().unwrap();
    let (addr, _server) = runtime.block_on(start(&root, 0)).unwrap();
    let site = Site::load(&root, "/").unwrap();
    let pages: Vec<&str> = site.files().filter(|path| path.ends_with(".md")).collect();
    assert_eq!(pages.len(), 4);
    for page in pages {
        let served = get(addr, &site.url_of(page)).replacen(RELOAD_SCRIPT, "", 1);
        let written = page.strip_suffix(".md").unwrap();
        let written = match written.strip_suffix("index") {
            Some(dir) => format!("{dir}index.html"),
            None => format!("{written}/index.html"),
        };
        let built = fs::read_to_string(dir.join("out").join(&written)).unwrap();
        assert_eq!(built, served, "{page}");
    }
}
