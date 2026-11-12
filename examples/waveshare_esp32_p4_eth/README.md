# Waveshare ESP32-P4-ETH / SLMP TCP

ESP-IDF の独立プロジェクトです。オンボード RJ45 から PLC の D100 を約1秒間隔で
読み出して USB シリアルへ表示します。PLC への書込みは行いません。
親リポジトリの `src` を直接ビルドするため、このフォルダーだけを移動しないでください。

## 接続と設定

1. ボードの Type-C を PC に接続し、RJ45 を PLC と同じネットワークへ接続します。
2. PLC 側で SLMP/MC プロトコル、**TCP・バイナリ**の接続を設定してください。
   ポート番号は PLC の実際の設定に合わせます。
3. `main/ethernet.c` のボード側 IP と `main/main.cpp` の PLC 側設定を編集します。

| 定数 | 初期値 | 用途 |
| --- | --- | --- |
| `kLocalIp` | `192.168.250.201` | ボードの固定 IPv4（未使用のアドレスに変更） |
| `kNetmask` | `255.255.255.0` | サブネットマスク |
| `kGateway` | `192.168.250.1` | ゲートウェイ |
| `kPlcIp` | `192.168.250.100` | PLC の IPv4 リテラル（DNS 名は非対応） |
| `kPlcPort` | `1025` | PLC の TCP 待受ポート |
| `kProfile` | `slmp::PlcProfile::IqR` | 接続する PLC のプロファイル |
| `kDAddress` | `100` | 読み出す D デバイスの10進アドレス |

機種変更時は `kProfile` も変更してください。フレーム形式・サブコマンドは
ライブラリがプロファイルに合わせます。設定一覧は
[PLC profiles](../../docsrc/user/PROFILES.md) を参照してください。

Ethernet はメーカーの標準サンプルに合わせ、IP101、MDC=GPIO31、MDIO=GPIO52、
RESET=GPIO51、標準 RMII ピン配置／GPIO50 の外部クロック入力を使用します。
PHY アドレスは自動検出します。異なる基板リビジョンでは回路図と照合してください。

## ビルド・書込み

ESP-IDF 環境を有効にしたターミナルで、以下を実行します。
メーカー推奨は ESP-IDF 5.5.4。本サンプルは 5.5 系／6.0 系を対象とし、
6.0 系では分離された `espressif/ip101` コンポーネントを自動取得します。

```powershell
cd D:\PLC_Lib\plc-comm-slmp-cpp-minimal\examples\waveshare_esp32_p4_eth
idf.py set-target esp32p4
idf.py menuconfig
idf.py build
idf.py -p COM5 flash monitor
```

`COM5` は実際のポートへ変更してください。`menuconfig` で実機のチップリビジョンに
合う設定を選びます。初期設定は利用する ESP-IDF のデフォルトです。
旧 rev 0.x/1.x と rev 3.x 以降では設定が異なります。書込み時のリビジョン不一致を
`--force` で回避せず、[メーカーのリビジョン設定手順](https://docs.waveshare.com/ESP32-P4-ETH/ESP-IDF)
に従って再ビルドしてください。PSRAM は使用しません。
モニター終了は `Ctrl+]` です。

## 動作確認

正常時のログ例（値は PLC の内容によります）:

```text
I (...) slmp: Ethernet ready: 192.168.250.201
I (...) slmp: Connecting to 192.168.250.100:1025
I (...) slmp: PLC connected
I (...) slmp: D100=1234
```

- PLC のモニター表示と D100 の値が一致することを確認します。
- LAN を抜くと `Ethernet link lost`、戻すと IP 通知後に再接続します。
- PLC 停止／ポート違いでは接続失敗、応答なしでは約1秒で読出しタイムアウトします。
  接続試行は最大3秒、失敗後は3秒待って再試行します。
- PLC の異常応答は `Read failed` と SLMP エンドコードを表示します。

TCP アダプターは非ブロッキング送受信と30秒アイドルの keepalive を使用します。
エラー時は古い接続を閉じ、次回は新しい接続で読み出します。

## 参照

- [ボード仕様](https://docs.waveshare.com/ESP32-P4-ETH)
- [メーカー ESP-IDF 手順](https://docs.waveshare.com/ESP32-P4-ETH/ESP-IDF)
- [メーカー Ethernet サンプル](https://github.com/waveshareteam/ESP32-P4-Platform/tree/main/examples/esp-idf/11_ethernetbasic)

## 検証状況

- ESP-IDF 6.0 / target `esp32p4` でファームウェア生成を確認済み。
- ホストの CMake/CTest で既存テストと TCP アダプターの追加テストを確認済み。
  追加テストはソケットを模擬し、部分送信、応答待ち、タイムアウト、切断、接続失敗を検証します。
- ESP-IDF 5.5 系のビルド、実機の書込み・PLC 接続・ケーブル抜差し試験は未実施です。

リポジトリのルートでホストテストを実行できます。

```text
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```
