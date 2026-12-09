//! フォルダの Markdown を静的なサイトに書き出す。本文は `serve` と同じ処理で作る。

use std::fmt;
use std::fs;
use std::io;
use std::path::{Path, PathBuf};

use crate::layout::{self, ASSET_URL_DIR};
use crate::links::{BrokenLink, rewrite_links};
use crate::site::Site;

/// 同梱のファイル（コードの色付け、KaTeX、Mermaid）のフォルダ。枠の CSS と JS はページに埋め込み済み。
// shortcut: 道具をビルドしたリポジトリの中のフォルダを実行時に読む、道具をリポジトリの外へ配るときは実行ファイルに埋め込む
const VENDOR_DIR: &str = concat!(env!("CARGO_MANIFEST_DIR"), "/assets/vendor");

/// 前の `build` が出力先に置く印のファイルの名前。これがある出力先だけ、中身を消して書き直す。
pub const MARKER: &str = ".markdown-viewer";

/// 書き出せなかった理由。
#[derive(Debug)]
pub enum BuildError {
    /// 出力先が空でも、印のファイルがある所でもない。
    NotEmpty(PathBuf),
    /// 出力先と元のフォルダが重なる。
    Overlap,
    /// 指す先が無いリンクがある。
    BrokenLinks(Vec<BrokenLink>),
    /// 読み書きの失敗。
    Io(io::Error),
}

impl fmt::Display for BuildError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            BuildError::NotEmpty(output) => write!(
                f,
                "出力先 {} が空でなく、印のファイル {MARKER} もないので書き出さない",
                output.display()
            ),
            BuildError::Overlap => write!(f, "出力先と元のフォルダが重なるので書き出さない"),
            BuildError::BrokenLinks(links) => {
                writeln!(f, "指す先が無いリンクがある:")?;
                for link in links {
                    writeln!(f, "{}:{}: {}", link.source, link.line, link.target)?;
                }
                Ok(())
            }
            BuildError::Io(error) => write!(f, "{error}"),
        }
    }
}

impl From<io::Error> for BuildError {
    fn from(error: io::Error) -> Self {
        BuildError::Io(error)
    }
}

/// `root` の Markdown を `output` に書き出す。`base` は `--base-path` の値。
/// 出力先を確かめ、全ページを作ってリンクを確かめてから、出力先の中身を消して書く。
pub fn build(root: &Path, output: &Path, base: &str) -> Result<(), BuildError> {
    check_output(root, output)?;
    let site = Site::load(root, base)?;
    let titles = layout::load_titles(root, &site)?;
    let mut pages = Vec::new();
    let mut broken = Vec::new();
    for rel in site.files().filter(|path| path.ends_with(".md")) {
        let md = fs::read_to_string(root.join(rel))?;
        let (rendered, links) = rewrite_links(&site, rel, &md);
        broken.extend(links);
        pages.push((page_file(rel), layout::page(&site, &titles, rel, &rendered)));
    }
    if !broken.is_empty() {
        return Err(BuildError::BrokenLinks(broken));
    }
    if output.exists() {
        fs::remove_dir_all(output)?;
    }
    for (file, html) in pages {
        write(&output.join(file), html.as_bytes())?;
    }
    for rel in site.files().filter(|path| !path.ends_with(".md")) {
        write(&output.join(rel), &fs::read(root.join(rel))?)?;
    }
    copy_dir(
        Path::new(VENDOR_DIR),
        &output.join(ASSET_URL_DIR).join("vendor"),
    )?;
    fs::write(output.join(MARKER), "")?;
    Ok(())
}

/// ページの `.md` の相対パスから、書き出す HTML の相対パスを決める（`site::url_of` と同じ規則）。
fn page_file(rel: &str) -> String {
    let stem = rel.strip_suffix(".md").unwrap_or(rel);
    match stem.strip_suffix("index") {
        Some(dir) if dir.is_empty() || dir.ends_with('/') => format!("{dir}index.html"),
        _ => format!("{stem}/index.html"),
    }
}

/// 出力先が元のフォルダと重ならず、無いか空か印のファイルがあることを確かめる。
fn check_output(root: &Path, output: &Path) -> Result<(), BuildError> {
    let (root, resolved) = (resolve(root)?, resolve(output)?);
    if root.starts_with(&resolved) || resolved.starts_with(&root) {
        return Err(BuildError::Overlap);
    }
    if !output.exists() || output.join(MARKER).is_file() || fs::read_dir(output)?.next().is_none() {
        return Ok(());
    }
    Err(BuildError::NotEmpty(output.to_path_buf()))
}

/// まだ無いパスも比べられるように、あるところまでを正規化し、残りを足す。
fn resolve(path: &Path) -> io::Result<PathBuf> {
    let absolute = std::path::absolute(path)?;
    let mut existing = absolute.as_path();
    let mut rest = Vec::new();
    while !existing.exists() {
        let (Some(name), Some(parent)) = (existing.file_name(), existing.parent()) else {
            break;
        };
        rest.push(name);
        existing = parent;
    }
    let mut resolved = existing.canonicalize()?;
    resolved.extend(rest.into_iter().rev());
    Ok(resolved)
}

/// フォルダを作ってからファイルを書く。
fn write(path: &Path, bytes: &[u8]) -> io::Result<()> {
    fs::create_dir_all(path.parent().unwrap_or(path))?;
    fs::write(path, bytes)
}

/// `from` の下を `to` の下へ写す。
fn copy_dir(from: &Path, to: &Path) -> io::Result<()> {
    fs::create_dir_all(to)?;
    for entry in fs::read_dir(from)? {
        let entry = entry?;
        if entry.file_type()?.is_dir() {
            copy_dir(&entry.path(), &to.join(entry.file_name()))?;
        } else {
            fs::copy(entry.path(), to.join(entry.file_name()))?;
        }
    }
    Ok(())
}
