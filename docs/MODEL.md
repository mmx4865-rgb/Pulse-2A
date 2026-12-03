# 모델 설명: 무엇이 근거이고 무엇이 가정인가

Pulse-2A는 1960년대 진공관·광학식 레벨링 앰프(빈티지 원본)의 **회로 순서**를 그대로 따라 만든 모델입니다.
복각판·클론의 소리는 기준에서 제외했고, 빈티지 원본에 대한 공개 자료만 목표치로 썼습니다.
그 밖의 값은 가정이며, 코드(`Source/dsp/OptoLeveler.h`의 `Constants`)에 `published` / `tuned` / `assumed`로 표시되어 있습니다.

## 신호 흐름

```
입력 → 입력 트랜스 → T4 광학 감쇠기 → 진공관 1단(12AX7) ─┬→ Gain → 출력단 진공관 → 출력 트랜스 → 출력
                       ▲                                 │
                       └─ 광저항 ← EL 패널 ← 사이드체인 앰프 ← Peak Reduction ← HF Emphasis
```

- **피드백 구조**: 사이드체인은 감쇠기와 1단 진공관 **뒤**, Gain **앞**에서 신호를 받습니다.
  그래서 Gain은 출력만 바꾸고 압축량은 바꾸지 않습니다(테스트로 확인).
- **T4 셀**: 광저항 전도도가 감쇠량을 정합니다(`게인 = 1 / (1 + G)`).
  - 어택: 전도도는 로그 영역에서 상승합니다. 셀이 아주 밝아져도 한 번에 뛰지 않습니다.
  - 릴리즈: 빠른 성분(약 60ms)과 느린 성분(1~15초)으로 나뉩니다.
    셀이 오래 밝았을수록(“기억”) 느린 성분이 더 느려집니다. 이것이 프로그램 의존 릴리즈입니다.
- **COMPRESS / LIMIT**: 같은 피드백 루프 안에서 EL 패널·광저항 응답 곡선의 기울기만 바꿉니다.
  입력 피드포워드도 시험했지만, Peak Reduction이 높을 때 곡선이 꺾여 내려가서(오버컴프레션) 제외했습니다.
- **진공관**: 비대칭 tanh 스테이지로 2차 배음이 우세합니다. 출력단은 세게 밀수록 바이어스가 이동해 2차 배음이 더 늘어납니다.
- **트랜스포머**: 저역 성분만 포화됩니다(자속은 주파수가 낮을수록 커지기 때문).
  그래서 세게 밀수록 두꺼움이 **저역부터** 생기고, 고역은 완만하게 롤오프됩니다.
- **오버샘플링**: 플러그인 안에서 4배로 처리해 포화 배음의 앨리어싱을 막습니다(지연 약 4샘플, 호스트에 보고).

## 목표치와 측정 결과 (`tests/run_tests.py`)

| 항목 | 목표(출처) | 측정 |
|---|---|---|
| 어택 | 약 10ms (SOS 2016) | 9.0ms |
| 릴리즈 앞 절반 | 빠름, 약 60ms (SOS 2016) | 80ms |
| 완전 회복, 짧은 압축 후 | 1~15초 범위 (SOS 2016) | 1.5초 |
| 완전 회복, 10초 압축 후 | 길어짐 (SOS 2016) | 13초 |
| COMPRESS 레이시오 | 3:1~4:1 소프트 니 (MusicRadar 2013 / SOS 2016) | 약 3.1~3.2:1, 니 구간 1.7:1 |
| LIMIT 레이시오 | 사실상 ∞:1 (SOS 2016) | 약 15:1, 꺾여 내려가지 않음 |
| 최대 GR | 큰 값 (SOS: 최대 40dB) | 30dB(+6dBFS, PR 80) |
| Gain | 출력만 바뀜 (피드백 구조) | +21dB 설정 → +20.2dB |
| THD @ +4dBu, 1kHz | 낮음, 2차 우세 (가정) | 0.5%, H2가 H3보다 7dB 큼 |
| Gain을 밀었을 때 | 배음 증가 (SOS: 두꺼워짐) | 14% |
| 저역 먼저 포화 | SOS: 세게 밀면 두꺼움이 더 낮게 | 50Hz THD가 1kHz의 2.9배 |
| 주파수 응답 | 매끄러운 고역 (SOS) | 30Hz −0.2dB, 15kHz −0.8dB, 20kHz −1.3dB |

## 측정이 없어서 가정으로 둔 것

- 진공관과 트랜스포머의 포화 정도(THD 수치). 공개된 빈티지 실측 THD 자료를 찾지 못했습니다.
- 셀의 기억 효과가 쌓이고 사라지는 속도(4초 / 25초).
- HF Emphasis(R37)의 코너 주파수(1kHz)와 최대 효과량.
- Peak Reduction과 Gain 노브의 dB 매핑.

빈티지 실물에서 측정한 데이터(스텝 응답, 레벨별 THD)가 생기면 `Constants`의 값만 바꾸고
`tests/run_tests.py`의 목표치를 갱신하면 됩니다.

## 출처

- Sound On Sound, Alan Tubbs, “Warm Audio WA-2A” (2016): 빈티지 LA-2A와 A/B 비교한 부분만 사용.
  https://www.soundonsound.com/reviews/warm-audio-wa-2a
- MusicRadar / Computer Music, “UA Teletronix LA-2A Classic Leveler Collection” (2013): 빈티지를 모델링한 플러그인 리뷰. 레이시오 참고용(간접 근거).
  https://www.musicradar.com/reviews/tech/universal-audio-teletronix-la-2a-classic-leveler-collection-573445

## 이름에 대해

"LA-2A"와 "Teletronix"는 Universal Audio의 상표입니다. 이 플러그인의 이름(Pulse-2A)과 패널 디자인은 프로젝트 소유자가 정한 것이며, 원본 장비의 상표나 로고를 쓰지 않습니다.

## 그래프

![앞면](images/ui.png)

![뒷면 (HF Emphasis, Stereo Link)](images/ui_rear.png)

![정적 압축 곡선](images/static.png)

![어택과 릴리즈](images/timing.png)
