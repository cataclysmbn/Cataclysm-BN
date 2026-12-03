# ターミナルキャプチャの録画

PR でバグや修正を見せるには、curses ビルドを asciinema で録画します。録画は `just term-capture` で GIF にします。[PR #11041](https://github.com/cataclysmbn/Cataclysm-BN/pull/11041) に修正前と修正後のキャプチャがあります。

## 必要なもの

- curses ビルド: `cmake --preset linux-curses` と `cmake --build --preset linux-curses --target cataclysm-bn`（[CMake](./building/cmake.md) を参照）
- 録画用の [asciinema](https://docs.asciinema.org/)
- 録画のレンダリング用の [agg](https://github.com/asciinema/agg)
- `just term-capture` を実行する [uv](https://docs.astral.sh/uv/)

## 録画

1. ターミナルを小さくします。例えば 120 列 40 行です。ターミナルが小さいほどファイルも小さくなります。
2. セーブ、設定、録画を置くディレクトリをリポジトリの外に作ります:

   ```sh
   mkdir -p ~/bn-capture
   ```

3. リポジトリのルートで、asciinema の中でゲームを起動します:

   ```sh
   asciinema rec -c "out/build/linux-curses/src/cataclysm-bn --userdir $HOME/bn-capture/ --configdir $HOME/bn-capture/config/" ~/bn-capture/before.cast
   ```

   `--userdir` と `--configdir` を指定すると、ゲームは新しいセーブと設定を使い、普段のものは変更しません。
4. デバッグメニューで場面を用意し、バグが出る操作をします。
5. ゲームのメニューからゲームを終了します。
6. 修正したビルドで同じように `~/bn-capture/after.cast` を録画します。

## GIF を作る

`just term-capture` のコマンドはリポジトリのルートで実行します。

```sh
just term-capture render ~/bn-capture/before.cast ~/bn-capture/before.gif
```

GIF は 2 倍速で再生されます。1 秒より長い停止は 0.5 秒になります。

GIF を PR の本文かコメント欄にドラッグ＆ドロップします。GIF は 10 MB 以下にしてください。

## 字幕を入れる

ゲームの開始画面を切り取り、操作ごとに字幕を入れるには:

1. GIF の各フレームを PNG ファイルとして保存します:

   ```sh
   just term-capture frames ~/bn-capture/before.gif ~/bn-capture/before-frames/
   ```

2. 画像ビューアで PNG ファイルを開きます。操作ごとに最初のフレームを探し、残す最後のフレームも探します。フレーム番号は PNG のファイル名です。
3. 操作を `~/bn-capture/scenes.json` に書きます。`color` は省略でき、`red` か `green` を指定できます。

   ```json
   [
     { "start": 40, "caption": "enable UPS charging" },
     { "start": 67, "caption": "next turn: invalid ammo error", "color": "red" }
   ]
   ```

4. 字幕入りの GIF を作ります。残す最後のフレームの番号を `--last` で指定します:

   ```sh
   just term-capture encode ~/bn-capture/before.gif ~/bn-capture/before-captioned.gif --scenes ~/bn-capture/scenes.json --last 80
   ```

   GIF は最初の操作から始まり、`--last` のフレームで終わります。各操作の最後のフレームは 2 秒、GIF の最後のフレームは 6 秒止まります。
