# Lumen Leveler

빈티지 진공관·광학식 레벨링 앰프(1960년대 원본)의 회로 순서를 따라 만든 컴프레서/리미터 플러그인입니다.
모델의 근거와 가정은 [docs/MODEL.md](docs/MODEL.md)에 정리되어 있습니다.

## 포맷과 DAW

| 포맷 | 쓰는 DAW (예) | 빌드 |
|---|---|---|
| VST3 | Cubase, Nuendo, Ableton Live, FL Studio, Studio One, Reaper, Bitwig, Cakewalk | Windows, macOS, Linux |
| AU | Logic Pro, GarageBand, (macOS의) Live·Reaper 등 | macOS |
| CLAP | Bitwig, Reaper, FL Studio, Studio One | Windows, macOS, Linux |
| LV2 | Ardour, Mixbus, Reaper(Linux), Carla | Linux |
| AAX | Pro Tools | Avid AAX SDK와 서명이 있어야 함 (아래 참고) |
| Standalone | DAW 없이 단독 실행 | 모두 |

macOS 빌드는 Apple Silicon과 Intel을 함께 지원하는 유니버설 바이너리입니다.

## 조작부

| 컨트롤 | 하는 일 |
|---|---|
| **PEAK REDUCTION** | 압축량(사이드체인 게인). 돌릴수록 더 많이 누릅니다 |
| **GAIN** | 출력 메이크업 게인. 50 = 0dB이고 압축량은 바뀌지 않습니다. 올릴수록 출력단 진공관과 트랜스포머가 더 구동되어 색채가 짙어집니다 |
| **LIMIT** | 끄면 COMPRESS(약 3:1, 소프트 니), 켜면 LIMIT(약 15:1) |
| **HF EMPHASIS** | 사이드체인의 저역을 줄여서 고역에 더 민감하게 반응합니다(원본 뒷면 R37 트림) |
| **STEREO LINK** | 두 채널이 같은 광학 셀을 공유합니다 |
| 미터 | Gain Reduction / Output +4 / Output +10 (VU 탄도) |

레벨 기준은 **−18 dBFS = +4 dBu(0 VU)** 입니다. 이 레벨 근처로 넣으면 원본과 같은 동작 영역에 들어갑니다.

## 빌드

필요한 것: CMake 3.22 이상, C++17 컴파일러(Windows는 Visual Studio 2022, macOS는 Xcode),
Linux에서는 `libasound2-dev libxrandr-dev libxinerama-dev libxcursor-dev libgl1-mesa-dev libfreetype-dev libfontconfig1-dev`.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build --config Release
```

결과물은 `build/LumenLeveler_artefacts/Release/` 아래 포맷별 폴더에 생깁니다. 이것을 각 OS의 플러그인 폴더에 복사하면 됩니다.

- Windows: VST3 → `C:\Program Files\Common Files\VST3`, CLAP → `C:\Program Files\Common Files\CLAP`
- macOS: VST3 → `~/Library/Audio/Plug-Ins/VST3`, AU → `~/Library/Audio/Plug-Ins/Components`, CLAP → `~/Library/Audio/Plug-Ins/CLAP`
- Linux: VST3 → `~/.vst3`, LV2 → `~/.lv2`, CLAP → `~/.clap`

GitHub에 올리면 `.github/workflows/build.yml`이 Windows, macOS, Linux에서 자동으로 빌드하고 테스트합니다. macOS에서는 Apple `auval` 검사도 실행합니다. 빌드 결과물은 Actions의 Artifacts에서 받을 수 있습니다.

### Pro Tools (AAX)

AAX는 Avid의 개발자 프로그램에 가입해 AAX SDK를 받아야 빌드할 수 있습니다.
SDK 경로를 `-DLUMEN_AAX_SDK_PATH=/path/to/aax-sdk`로 넘기면 AAX도 함께 빌드됩니다.
Pro Tools 정식판에서 로드하려면 PACE(iLok) 서명도 필요합니다.

### 배포 시 서명

- macOS: 다른 컴퓨터에 배포하려면 Apple Developer ID로 서명하고 공증(notarize)해야 Gatekeeper 경고가 나지 않습니다.
- Windows: 서명하지 않아도 동작하지만, 배포할 때는 코드 서명을 권장합니다.

## 테스트

```bash
cmake --build build --target lumen_measure
```

```bash
mkdir -p build/meas && build/lumen_measure build/meas && python3 tests/run_tests.py build/meas
```

- `tests/measure.cpp` + `tests/run_tests.py`: 어택, 릴리즈, 레이시오, THD, 주파수 응답을 측정하고, 원본의 공개 수치와 비교한 뒤 그래프(`build/meas/*.png`)를 그립니다.
- `tests/host_test.cpp`: 빌드된 VST3/LV2 파일을 DAW처럼 로드해서 검사합니다. 여러 샘플레이트와 블록 크기, 모노·스테레오, 자동화, 상태 저장·복원, 지연 보고, 무음 처리, 에디터 열기를 확인합니다.
