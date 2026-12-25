# conductor 独自ファーム

conductor(40キー、トラックボール付き分割キーボード)向けの自作 ZMK ファームです。
ハードウェアの設定は、公式ファーム v1.1.0 の uf2 を読み取った結果に合わせています。

> **非公式のファームです。** conductor の開発元・販売元とは関係ありません。このファームについて公式に問い合わせないでください。
> 書き込みは自己責任でお願いします。

> **実機での確認は一部だけです。** 製品版で、レイヤー別LEDの点灯と conductor studio からの色の変更を確認しました。
> Bluetooth での入力、自動電源オフからの復帰は未確認です。書き込む前に、公式の左右の uf2 を手元に用意してください。

## ピン配置(左右共通、括弧は片側だけ)

| 用途 | ピン |
|---|---|
| 行(入力) | P0.03, P0.28, P0.29, P1.11 |
| 列(出力) | P1.15, P1.14, P1.13, P1.12, P0.10 (左のみ P0.09) |
| トラックボール(右) | SCK P0.05 / SDIO P0.04 / CS P0.09 / IRQ P0.02 |
| LED(LOWで点灯) | 赤 P0.26 / 緑 P0.30 / 青 P0.06 |
| 充電状態(LOWで充電中) | P0.17 |
| 電池電圧 | AIN7、測定時に P0.14 を LOW、分圧 510k / 1510k |

## 構成

| 場所 | 内容 |
|---|---|
| `config/conductor.keymap` | キーマップ(US配列基準の仮のもの) |
| `config/layers.h` | レイヤー番号 |
| `config/west.yml` | 使うソースをコミット単位で固定 |
| `boards/shields/conductor/` | ハードウェアの定義 |
| `src/leds.c` | 充電中、低残量、レイヤーのLED表示 |
| `src/layer_color.c` | レイヤー別LED色の保存と左手への送信 |
| `src/umacro.c` | Studio で編集するマクロ |
| `src/auto_sleep.c`, `src/power_off.c` | 無操作で左右の電源を切る |

GitHub に push すると Actions で左右と reset の uf2 をビルドします。

## 書き込み

1. `reset_conductor_custom.uf2` を左右それぞれに書き込む(設定とペアリングが消えます)
2. `L_conductor_custom.uf2` を左、`R_conductor_custom.uf2` を右に書き込む
3. PC 側の古い conductor の登録を消して、「conductor」とペアリングする

ブートローダーに入るには、本体のリセットボタンを素早く2回押します。

## 公式に戻す

左右に `reset_conductor_custom.uf2`(公式の reset でも可)を書き込み、続けて公式の左右の uf2 を書き込みます。

## conductor studio への対応

公式 v1.1.0 の通信仕様に合わせています。`config/layers.h` のレイヤー番号は Studio が前提にしているので変えないでください。

ない機能: Pinch Zoom(`zoom_mode`)、`mt_shift`、`enc_key_press`。
公式のキーマップにこれらが含まれていると、その位置は引き継げません。

公式の Studio に更新を勧められて公式ファームを書き込むと、このファームは上書きされます。

## ライセンス

このリポジトリのファイルは MIT ライセンスです([LICENSE](LICENSE))。
ビルド時に取得する ZMK 本体、Studio の通信仕様、トラックボールのドライバには、それぞれの配布元の条件が適用されます。
