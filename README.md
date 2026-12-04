# Pulse-2A

빈티지 진공관·광학식 레벨링 앰프(1960년대 원본)의 회로 순서를 따라 만든 컴프레서/리미터 플러그인입니다.
모델의 근거와 가정은 [docs/MODEL.md](docs/MODEL.md)에 정리되어 있습니다.

## 포맷과 DAW

| DAW | 쓸 포맷 | Windows | macOS | Linux |
|---|---|:-:|:-:|:-:|
| Reaper | CLAP 또는 VST3 (macOS는 AU도) | ✓ | ✓ | ✓ (LV2도) |
| Ableton Live | VST3 (macOS는 AU도) | ✓ | ✓ | |
| FL Studio | VST3 또는 CLAP | ✓ | ✓ | |
| Cubase / Nuendo | VST3 | ✓ | ✓ | |
| Studio One | VST3 또는 CLAP (macOS는 AU도) | ✓ | ✓ | |
| Bitwig Studio | CLAP 또는 VST3 | ✓ | ✓ | ✓ |
| Logic Pro / GarageBand | AU | | ✓ | |
| Cakewalk / Sonar | VST3 | ✓ | | |
| Ardour / Mixbus | LV2 또는 VST3 | ✓ | ✓ | ✓ |
| Audacity | VST3 (macOS는 AU, Linux는 LV2도) | ✓ | ✓ | ✓ |
| Pro Tools | AAX | 아래 참고 | 아래 참고 | |
| DAW 없이 | Standalone 앱 | ✓ | ✓ | ✓ |

macOS 빌드는 Apple Silicon과 Intel을 함께 지원하는 유니버설 바이너리입니다.

### DAW마다 다른 동작에 대한 대비

- **채널 구성**: 모노→모노, 스테레오→스테레오, 모노→스테레오를 지원합니다. 모노→스테레오는 Logic, Pro Tools, Cubase에서 모노 트랙에 스테레오 이펙트를 걸 때 쓰는 구성입니다.
- **호스트 바이패스**: DAW의 바이패스 버튼이 플러그인의 Bypass 파라미터와 연결됩니다. 바이패스 중에도 지연(6샘플)을 유지하므로 타이밍이 튀지 않고, 20ms 크로스페이드로 클릭도 나지 않습니다.
- **블록 크기**: 호스트가 처음 알린 크기보다 큰 블록이 와도 나눠서 처리합니다. 빈 블록도 처리합니다. 샘플레이트는 22.05kHz부터 384kHz까지 테스트했습니다.
- **지연 보고**: 4배 오버샘플링에서 생기는 지연(6샘플)을 호스트에 보고하므로 DAW가 자동으로 보정합니다. 소수점 이하 지연까지 정수 샘플로 맞춰서, 보정 후 타이밍 오차가 남지 않습니다.
- **Windows 런타임**: C++ 런타임을 정적으로 링크해서, Visual C++ 재배포 패키지가 없는 PC에서도 로드됩니다.

### 지원하지 않는 것

- **VST2**: Steinberg가 2018년에 VST2 SDK 배포를 중단했고, 새로 라이선스를 받을 수 없습니다. 현재 판매되는 DAW는 모두 VST3, AU, CLAP 중 하나를 지원합니다.
- **서라운드(5.1 등)**: 원본이 모노/스테레오 장비라서 지원하지 않습니다.

## 조작부

| 컨트롤 | 하는 일 |
|---|---|
| **PEAK REDUCTION** | 압축량(사이드체인 게인). 돌릴수록 더 많이 누릅니다 |
| **GAIN** | 출력 메이크업 게인. 50 = 0dB, 한 칸에 0.8dB, 100 = +40dB(원본과 같은 약 40dB 범위)이고 압축량은 바뀌지 않습니다. 출력은 설정한 dB만큼 정확히(0.1% 이내) 바뀌고, 올릴수록 출력단 진공관과 트랜스포머의 배음이 늘어 색채가 짙어집니다 |
| **LIMIT** | 끄면 COMPRESS(3:1, 소프트 니), 켜면 LIMIT(약 140:1, 입력 10dB당 출력 0.07dB) |
| **HF EMPHASIS** | 사이드체인의 저역을 줄여서 고역에 더 민감하게 반응합니다(원본 뒷면 R37 트림) |
| **STEREO LINK** | 두 채널이 같은 광학 셀을 공유합니다 |
| Bypass | DAW의 바이패스 버튼과 연결됩니다(지연 유지, 클릭 없음) |
| 미터 | Gain Reduction / Output +4 / Output +10 (VU 탄도). Gain Reduction은 실제로 들리는 감소량을 표시합니다(오차 0.1% 이내) |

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

결과물은 `build/Pulse2A_artefacts/Release/` 아래 포맷별 폴더에 생깁니다. 이것을 각 OS의 플러그인 폴더에 복사하면 됩니다.

- Windows: VST3 → `C:\Program Files\Common Files\VST3`, CLAP → `C:\Program Files\Common Files\CLAP`
- macOS: VST3 → `~/Library/Audio/Plug-Ins/VST3`, AU → `~/Library/Audio/Plug-Ins/Components`, CLAP → `~/Library/Audio/Plug-Ins/CLAP`
- Linux: VST3 → `~/.vst3`, LV2 → `~/.lv2`, CLAP → `~/.clap`

GitHub에 올리면 `.github/workflows/build.yml`이 Windows, macOS, Linux에서 자동으로 빌드하고 테스트합니다. macOS에서는 Apple `auval` 검사도 실행합니다. 빌드 결과물은 Actions의 Artifacts에서 받을 수 있습니다.

### Pro Tools (AAX)

AAX는 Avid의 개발자 프로그램에 가입해 AAX SDK를 받아야 빌드할 수 있습니다.
SDK 경로를 `-DPULSE_AAX_SDK_PATH=/path/to/aax-sdk`로 넘기면 AAX도 함께 빌드됩니다.
Pro Tools 정식판에서 로드하려면 PACE(iLok) 서명도 필요합니다.

### 배포 시 서명

- macOS: 다른 컴퓨터에 배포하려면 Apple Developer ID로 서명하고 공증(notarize)해야 Gatekeeper 경고가 나지 않습니다.
- Windows: 서명하지 않아도 동작하지만, 배포할 때는 코드 서명을 권장합니다.

## 테스트

```bash
cmake --build build --target pulse_measure
```

```bash
mkdir -p build/meas && build/pulse_measure build/meas && python3 tests/run_tests.py build/meas
```

- `tests/measure.cpp` + `tests/run_tests.py`: 어택, 릴리즈, 레이시오, THD, 주파수 응답을 측정하고, 원본의 공개 수치와 비교한 뒤 그래프(`build/meas/*.png`)를 그립니다.
- `tests/host_test.cpp`: 빌드된 VST3/LV2 파일을 DAW처럼 로드해서 검사합니다. 여러 샘플레이트와 블록 크기, 채널 구성 협상, 호스트 바이패스, 자동화, 상태 저장·복원, 지연 보고, 무음 처리, 에디터 열기를 확인합니다.
- `tests/processor_test.cpp`: 처리기를 직접 호출해서, 규격을 벗어난 호스트 동작(알린 것보다 큰 블록, 빈 블록, 해제 없이 샘플레이트 변경)과 모노→스테레오 출력, 바이패스 정렬과 클릭 여부를 검사합니다.
- macOS CI에서는 Apple의 `auval`로 AU를 검사합니다. Logic이 플러그인을 받아들일 때 쓰는 것과 같은 검사입니다.
