# 取扱説明書（PDF）

取扱説明書の元は Claude Doc「MINUET DAP PICO 取扱説明書」です。ここではそれを
A5 の PDF にします。

| ファイル | 内容 |
|---|---|
| `manual.md` | Doc を Markdown で書き出したもの（画像は `*Image: 説明*` の行になる） |
| `images/*.png` | 画面の画像（実機と同じ描画処理をパソコン上で動かして作ったもの） |
| `screens/make_screens.cpp` | 画面の画像を作るプログラム |
| `build_pdf.py` | Markdown → HTML → PDF（2 回作って目次にページ番号を入れる） |
| `render_pdf.js` | HTML → PDF（Playwright / Chromium、A5、ページ番号付き） |

## PDF を作り直す

1. Doc を Markdown で書き出し、`manual/manual.md` を置き換える。
2. 必要なら画面の画像を作り直す（下）。新しい画像を足したときは、`build_pdf.py` の
   `IMAGES`（画像の説明の書き出し → ファイル名）に 1 行足す。
3. 実行する（Python の `markdown`、Node の `playwright`、`pdftotext` / `pdfunite`
   （poppler-utils）、フォント Noto Sans CJK JP が要る）:

```bash
python3 manual/build_pdf.py
```

`dist/MINUET_DAP_PICO_manual_A5.pdf` ができる（`--out` で変えられる）。

## 画面の画像を作り直す

```bash
cd manual/screens
M=../../minuet_dap_pico
g++ -O1 -std=c++17 -w -I$M/ui -I$M make_screens.cpp $M/ui/ui_gfx.cpp $M/ui/ui_screens.cpp \
    $M/ui/spectrum.cpp $M/bmp_shinonome16.cpp -o /tmp/make_screens && /tmp/make_screens
```

`s_*.ppm`（240 × 240）ができる。2 倍に拡大した PNG にして `manual/images/` に置く。
