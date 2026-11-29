# 터미널 캡처 녹화하기

PR에서 버그나 수정 결과를 보여 주려면 curses 빌드를 asciinema로 녹화합니다. 녹화본은 `just term-capture`로 GIF로 만듭니다. [PR #11041](https://github.com/cataclysmbn/Cataclysm-BN/pull/11041)에 수정 전후 캡처가 있습니다.

## 필요한 것

- curses 빌드: `cmake --preset linux-curses`와 `cmake --build --preset linux-curses --target cataclysm-bn` ([CMake](./building/cmake.md) 참고)
- 녹화용 [asciinema](https://docs.asciinema.org/)
- 녹화본 렌더링용 [agg](https://github.com/asciinema/agg)
- `just term-capture`를 실행할 [uv](https://docs.astral.sh/uv/)

## 녹화

1. 터미널을 작게 만듭니다. 예를 들어 120열 40행입니다. 터미널이 작을수록 파일이 작아집니다.
2. 세이브, 설정, 녹화본을 둘 디렉터리를 저장소 밖에 만듭니다:

   ```sh
   mkdir -p ~/bn-capture
   ```

3. 저장소 루트에서 asciinema로 게임을 실행합니다:

   ```sh
   asciinema rec -c "out/build/linux-curses/src/cataclysm-bn --userdir $HOME/bn-capture/ --configdir $HOME/bn-capture/config/" ~/bn-capture/before.cast
   ```

   `--userdir`와 `--configdir`를 주면 게임이 새 세이브와 설정을 쓰고 기존 것은 건드리지 않습니다.
4. 디버그 메뉴로 장면을 준비하고 버그가 나오는 조작을 합니다.
5. 게임 메뉴에서 게임을 끝냅니다.
6. 수정된 빌드로 같은 방법으로 `~/bn-capture/after.cast`를 녹화합니다.

## GIF 만들기

`just term-capture` 명령은 저장소 루트에서 실행합니다.

```sh
just term-capture render ~/bn-capture/before.cast ~/bn-capture/before.gif
```

GIF는 2배속으로 재생됩니다. 1초보다 긴 정지는 0.5초가 됩니다.

GIF를 PR 본문이나 댓글 창에 끌어다 놓습니다. GIF는 10 MB 이하여야 합니다.

## 자막 넣기

게임 시작 화면을 잘라 내고 조작마다 자막을 넣으려면:

1. GIF의 각 프레임을 PNG 파일로 저장합니다:

   ```sh
   just term-capture frames ~/bn-capture/before.gif ~/bn-capture/before-frames/
   ```

2. 이미지 뷰어로 PNG 파일을 엽니다. 조작마다 첫 프레임을 찾고, 남길 마지막 프레임을 찾습니다. 프레임 번호는 PNG 파일 이름입니다.
3. 조작을 `~/bn-capture/scenes.json`에 적습니다. `color`는 빼도 되고, `red`나 `green`을 쓸 수 있습니다.

   ```json
   [
     { "start": 40, "caption": "enable UPS charging" },
     { "start": 67, "caption": "next turn: invalid ammo error", "color": "red" }
   ]
   ```

4. 자막을 넣은 GIF를 만듭니다. 남길 마지막 프레임 번호는 `--last`로 줍니다:

   ```sh
   just term-capture encode ~/bn-capture/before.gif ~/bn-capture/before-captioned.gif --scenes ~/bn-capture/scenes.json --last 80
   ```

   GIF는 첫 조작에서 시작해 `--last` 프레임에서 끝납니다. 조작마다 마지막 프레임은 2초, GIF의 마지막 프레임은 6초 동안 멈춥니다.
