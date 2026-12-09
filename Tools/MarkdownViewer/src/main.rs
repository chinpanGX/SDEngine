//! Markdown の閲覧と公開の道具。`serve` は手元のサーバーを起こす。`build` は静的なサイトに書き出す。

use std::path::PathBuf;
use std::process::ExitCode;

use clap::{Parser, Subcommand};
use markdown_viewer::build::{BuildError, build};

/// コマンドラインの引数。
#[derive(Debug, Parser)]
#[command(
    name = "markdown-viewer",
    version,
    about = "Markdown のフォルダを閲覧し、公開用に書き出す"
)]
struct Cli {
    #[command(subcommand)]
    command: Command,
}

/// サブコマンド。
#[derive(Debug, PartialEq, Eq, Subcommand)]
enum Command {
    /// フォルダの Markdown を手元のサーバーで見せる。
    Serve {
        /// 見せるフォルダ。
        folder: PathBuf,
        /// 待ち受けるポート。
        #[arg(long, default_value_t = 3000)]
        port: u16,
    },
    /// フォルダの Markdown を静的な HTML に書き出す。
    Build {
        /// 書き出す元のフォルダ。
        folder: PathBuf,
        /// 書き出し先のフォルダ。
        #[arg(long, default_value = "./dist")]
        output: PathBuf,
        /// 公開先のパスの先頭。
        #[arg(long, default_value = "/")]
        base_path: String,
    },
}

fn main() -> ExitCode {
    let result = match Cli::parse().command {
        Command::Serve { folder, port } => tokio::runtime::Runtime::new()
            .and_then(|runtime| runtime.block_on(markdown_viewer::serve::serve(&folder, port)))
            .map_err(BuildError::Io),
        Command::Build {
            folder,
            output,
            base_path,
        } => build(&folder, &output, &base_path),
    };
    match result {
        Ok(()) => ExitCode::SUCCESS,
        Err(error) => {
            eprintln!("{error}");
            ExitCode::FAILURE
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn serve_uses_default_port() {
        let cli = Cli::try_parse_from(["markdown-viewer", "serve", "docs"]).unwrap();
        assert_eq!(
            cli.command,
            Command::Serve {
                folder: PathBuf::from("docs"),
                port: 3000
            }
        );
    }

    #[test]
    fn build_uses_default_output_and_base_path() {
        let cli = Cli::try_parse_from(["markdown-viewer", "build", "docs"]).unwrap();
        assert_eq!(
            cli.command,
            Command::Build {
                folder: PathBuf::from("docs"),
                output: PathBuf::from("./dist"),
                base_path: "/".to_string()
            }
        );
    }

    #[test]
    fn build_reads_given_options() {
        let cli = Cli::try_parse_from([
            "markdown-viewer",
            "build",
            "docs",
            "--output",
            "out",
            "--base-path",
            "/sd/",
        ])
        .unwrap();
        assert_eq!(
            cli.command,
            Command::Build {
                folder: PathBuf::from("docs"),
                output: PathBuf::from("out"),
                base_path: "/sd/".to_string()
            }
        );
    }

    #[test]
    fn missing_subcommand_is_error() {
        assert!(Cli::try_parse_from(["markdown-viewer"]).is_err());
    }
}
