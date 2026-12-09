//! 手元のサーバーが、ページとファイルを返し、フォルダの外を指す要求に 404 を返すことを確かめる。

use std::fs;
use std::io::{Read, Write};
use std::net::{Ipv4Addr, SocketAddr, TcpStream};
use std::path::{Path, PathBuf};

use markdown_viewer::serve::start;
use tokio::runtime::Runtime;

/// テストごとの一時フォルダ。`site/` が見せるフォルダで、その隣に外のファイル `secret.txt` を置く。
fn make_site(name: &str, files: &[(&str, &[u8])]) -> PathBuf {
    let dir = std::env::temp_dir().join(format!(
        "markdown-viewer-serve-{}-{name}",
        std::process::id()
    ));
    let _ = fs::remove_dir_all(&dir);
    let root = dir.join("site");
    for (path, bytes) in files {
        let path = root.join(path);
        fs::create_dir_all(path.parent().unwrap()).unwrap();
        fs::write(path, bytes).unwrap();
    }
    fs::write(dir.join("secret.txt"), "SECRET").unwrap();
    root
}

/// サーバーを OS が選んだポートで起こす。返した `Runtime` を捨てるとサーバーも止まる。
fn start_server(root: &Path) -> (Runtime, SocketAddr) {
    let runtime = Runtime::new().unwrap();
    let (addr, _server) = runtime.block_on(start(root, 0)).unwrap();
    (runtime, addr)
}

/// `target` をそのまま（正規化させずに）要求の行に書いて送り、状態コード、ヘッダ、本文を返す。
fn get(addr: SocketAddr, target: &str) -> (u16, String, Vec<u8>) {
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
    let head = String::from_utf8_lossy(&response[..split]).to_lowercase();
    let status = head.split(' ').nth(1).unwrap().parse().unwrap();
    (status, head, response[split + 4..].to_vec())
}

const PNG: &[u8] = &[0x89, b'P', b'N', b'G', 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0xff];

fn sample_site(name: &str) -> PathBuf {
    make_site(
        name,
        &[
            (
                "index.md",
                "# 入口\n\n[開発](guides/development.md)\n".as_bytes(),
            ),
            ("guides/index.md", "# ガイド\n".as_bytes()),
            ("guides/development.md", "# 開発の手順\n".as_bytes()),
            ("ガイド/はじめに.md", "# はじめに\n".as_bytes()),
            ("images/a.png", PNG),
            ("images/b c.txt", b"text"),
            (".hidden.md", b"# hidden\n"),
            (".git/config", b"x"),
            ("guides/.draft.md", b"# draft\n"),
        ],
    )
}

#[test]
fn listens_on_loopback_only() {
    let root = sample_site("addr");
    let (_runtime, addr) = start_server(&root);
    assert_eq!(addr.ip(), Ipv4Addr::LOCALHOST);
    assert_ne!(addr.port(), 0);
}

#[test]
fn serves_markdown_as_pages() {
    let root = sample_site("pages");
    let (_runtime, addr) = start_server(&root);

    let (status, head, body) = get(addr, "/");
    let body = String::from_utf8(body).unwrap();
    assert_eq!(status, 200);
    assert!(
        head.contains("content-type: text/html; charset=utf-8"),
        "{head}"
    );
    assert!(body.contains("<h1"), "{body}");
    assert!(body.contains("入口"));
    assert!(body.contains("href=\"/guides/development/\""), "{body}");

    for (target, text) in [
        ("/guides/", "ガイド"),
        ("/guides/development/", "開発の手順"),
        ("/guides/development.md", "開発の手順"),
        (
            "/%E3%82%AC%E3%82%A4%E3%83%89/%E3%81%AF%E3%81%98%E3%82%81%E3%81%AB/",
            "はじめに",
        ),
        ("/?x=1", "入口"),
    ] {
        let (status, _, body) = get(addr, target);
        assert_eq!(status, 200, "{target}");
        assert!(String::from_utf8(body).unwrap().contains(text), "{target}");
    }
}

#[test]
fn serves_other_files_as_they_are() {
    let root = sample_site("files");
    let (_runtime, addr) = start_server(&root);

    let (status, head, body) = get(addr, "/images/a.png");
    assert_eq!(status, 200);
    assert!(head.contains("content-type: image/png"), "{head}");
    assert_eq!(body, PNG);

    let (status, _, body) = get(addr, "/images/b%20c.txt");
    assert_eq!(status, 200);
    assert_eq!(body, b"text");
}

#[test]
fn missing_and_dot_names_are_not_found() {
    let root = sample_site("dot");
    let (_runtime, addr) = start_server(&root);
    for target in [
        "/none/",
        "/none.png",
        "/.hidden/",
        "/.hidden.md",
        "/.git/config",
        "/guides/.draft/",
        "/guides/.draft.md",
        "/%2ehidden.md",
    ] {
        assert_eq!(get(addr, target).0, 404, "{target}");
    }
}

#[test]
fn parent_folder_requests_are_not_found() {
    let root = sample_site("dotdot");
    let (_runtime, addr) = start_server(&root);
    for target in [
        "/../secret.txt",
        "/guides/../../secret.txt",
        "/images/..\\..\\secret.txt",
        "/..",
    ] {
        let (status, _, body) = get(addr, target);
        assert_eq!(status, 404, "{target}");
        assert!(!body.windows(6).any(|w| w == b"SECRET"), "{target}");
    }
}

#[test]
fn percent_encoded_parent_folder_requests_are_not_found() {
    let root = sample_site("encoded");
    let (_runtime, addr) = start_server(&root);
    for target in [
        "/%2e%2e/secret.txt",
        "/%2E%2E/secret.txt",
        "/.%2e/secret.txt",
        "/%2e%2e%2fsecret.txt",
        "/images/%2e%2e%5c%2e%2e%5csecret.txt",
        "/%252e%252e/secret.txt",
    ] {
        let (status, _, body) = get(addr, target);
        assert_eq!(status, 404, "{target}");
        assert!(!body.windows(6).any(|w| w == b"SECRET"), "{target}");
    }
}

#[test]
fn absolute_path_requests_are_not_found() {
    let root = sample_site("absolute");
    let (_runtime, addr) = start_server(&root);
    let secret = root.parent().unwrap().join("secret.txt");
    let secret = secret.to_string_lossy().replace('\\', "/");
    let encoded = secret.replace(':', "%3A").replace('/', "%2F");
    for target in [
        format!("/{secret}"),
        format!("//{secret}"),
        format!("/{encoded}"),
        format!("/%2F{encoded}"),
    ] {
        let (status, _, body) = get(addr, &target);
        assert_eq!(status, 404, "{target}");
        assert!(!body.windows(6).any(|w| w == b"SECRET"), "{target}");
    }
}

/// `link` に、`target` を指すシンボリックリンクを作る。作れなければ偽。
fn symlink(target: &Path, link: &Path, dir: bool) -> bool {
    #[cfg(windows)]
    let made = if dir {
        std::os::windows::fs::symlink_dir(target, link)
    } else {
        std::os::windows::fs::symlink_file(target, link)
    };
    #[cfg(unix)]
    let made = {
        let _ = dir;
        std::os::unix::fs::symlink(target, link)
    };
    made.is_ok()
}

/// `link` に、フォルダ `target` を指すリンクを作る。シンボリックリンクを作れない Windows では、
/// 権限の要らないジャンクションにする。
fn link_dir(target: &Path, link: &Path) -> bool {
    if symlink(target, link, true) {
        return true;
    }
    #[cfg(windows)]
    return std::process::Command::new("cmd")
        .args(["/c", "mklink", "/J"])
        .arg(link)
        .arg(target)
        .output()
        .is_ok_and(|out| out.status.success());
    #[cfg(not(windows))]
    false
}

#[test]
fn symlinks_pointing_outside_are_not_found() {
    let root = sample_site("symlink");
    let outside = root.parent().unwrap().to_path_buf();
    fs::write(outside.join("outside.md"), "# SECRET\n").unwrap();
    // フォルダのリンクは権限が無くても作れる。作れなければ、確かめずに成功にはしない。
    assert!(
        link_dir(&outside, &root.join("linkdir")),
        "外を指すフォルダのリンクを作れない"
    );
    // Windows では、開発者モードか管理者の権限が無いとファイルのシンボリックリンクを作れない。
    let files = symlink(&outside.join("secret.txt"), &root.join("link.txt"), false)
        && symlink(&outside.join("outside.md"), &root.join("link.md"), false)
        && symlink(&root.join("images/a.png"), &root.join("inside.png"), false);
    let (_runtime, addr) = start_server(&root);
    let mut targets = vec!["/linkdir/secret.txt", "/linkdir/outside/"];
    if files {
        targets.extend(["/link.txt", "/link/", "/link.md"]);
    } else {
        eprintln!(
            "SKIP: ファイルのシンボリックリンクを作れないので、/link.txt、/link/、/link.md、/inside.png は確かめていない"
        );
    }
    for target in targets {
        let (status, _, body) = get(addr, target);
        assert_eq!(status, 404, "{target}");
        assert!(!body.windows(6).any(|w| w == b"SECRET"), "{target}");
    }
    if files {
        // フォルダの中を指すリンクは返す。
        let (status, _, body) = get(addr, "/inside.png");
        assert_eq!(status, 200);
        assert_eq!(body, PNG);
    }
}
