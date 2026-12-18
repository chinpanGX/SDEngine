#pragma once

// エンジンの DLL（SDEngine.dll）の境界をまたぐ宣言に付ける。
// SDENGINE_EXPORTS は、DLL に入る層の静的ライブラリと DLL 本体のビルドだけが定義する。
// exe とスクリプトの DLL は定義しないので、同じヘッダが import になる。
//
// .cpp に定義がある関数は、DLL のビルドがまとめて export する。そのため、付けなくてもリンクできる。
// 付ける必要があるのは、ヘッダに実体があって、プロセスに 1 つだけにしたい状態。
// 付けないと、exe と DLL が別々の実体を持つ。
//   - 関数の中の static を持つ inline 関数
//   - DLL の外から読み書きする変数
//   - 状態を持つクラステンプレートの実体化（下の SDENGINE_IMPORT_TEMPLATE）
// クラスの全体には付けない。標準ライブラリの型のメンバーがあると、警告 C4251 が出るため。
#if defined(SDENGINE_EXPORTS)
#define SDENGINE_API __declspec(dllexport)
#else
#define SDENGINE_API __declspec(dllimport)
#endif

// クラステンプレートの実体化を、DLL の 1 つにそろえる。
// ヘッダに SDENGINE_IMPORT_TEMPLATE(AutoRegistry<Entry>); を書く。
// DLL に入る .cpp の 1 つに template class SDENGINE_API AutoRegistry<Entry>; を書く。
// 作る側では空にする。作る側のヘッダに extern template があると、.cpp の実体化が export されないため。
#if defined(SDENGINE_EXPORTS)
#define SDENGINE_IMPORT_TEMPLATE(...)
#else
#define SDENGINE_IMPORT_TEMPLATE(...) extern template class SDENGINE_API __VA_ARGS__
#endif
