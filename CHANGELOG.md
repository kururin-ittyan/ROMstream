# Changelog

## 0.1.0 (未公開・開発中)

- Stream シリーズ統括リポジトリの Phase 2 最小プロトタイプ（`prototypes/ROMstream`、`ROMSTREAM_VERSION "0.1.0-prototype"`）を、個別ライブラリとして開発する形（taskwith）に切り出した最初の版。機能・意味論・レコードフォーマットはプロトタイプから変更なし。
- Standardstream は独立ライブラリ化せず、ROMstream に内包する位置づけを明記（`src/Standardstream.h`、`STANDARDSTREAM_VERSION` も `0.1.0` に統一）。
- バージョン表記を `0.1.0` に統一（`library.properties` / README 日英 / `ROMSTREAM_VERSION` / ホストテスト期待値）。
- `library.properties` / `keywords.txt` / `LICENSE`（Low Copyright Custom License v2.4、名前のみ ROMstream に置換）/ README 英語版 / CI（ホストテスト・Nano 実コンパイル）/ コンパイル失敗確認（容量超過・非 trivially copyable）を追加。
- 実装済みバックエンドは AVR 内蔵 EEPROM のみ。実機確認は未実施。
