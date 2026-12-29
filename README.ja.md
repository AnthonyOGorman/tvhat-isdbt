# Raspberry Pi TV HATで日本の地デジ（ISDB-T）を受信する

[English](README.md)

Raspberry Pi TV HATはDVB-T/T2用の製品で、Linuxの`cxd2880`ドライバーも対応しているのはDVB-T/T2だけです。そのため日本では
使えないと言われてきましたが、搭載されているソニー製チップCXD2880は**ISDB-Tを受信できます**。このプログラムはその機能を
有効にし、フルセグのトランスポートストリーム（TS）を取り出します。

Tvheadend、`w_scan`、`dvbv5-scan`で日本のチャンネルが見つからないのは、これらが使うドライバーがDVB-T/T2専用で、日本の
地上デジタル放送（地デジ）がISDB-Tだからです。

## 動作確認

| | |
|---|---|
| MangoPi MQ-Quad（Allwinner H616）、Linux 5.16、TV HAT rev 1、チップID 0x6a | 動作確認済み。良好なアンテナでフルセグをパケットの破損なしで受信 |
| Raspberry Pi | **未確認。** HATとチップは同じで、通常のSPIタイミングも自動判別しますが、実機ではまだ試していません。報告をお待ちしています |

カーネルドライバーではなく通常のプログラムです。ISDB-T用の`/dev/dvb`は作られないため、Tvheadendなどから直接は使えません。

## 使い方

TV HATとUHFアンテナを用意し、SPIを有効にしてください（Raspberry Piでは`sudo raspi-config`の「Interface Options」→「SPI」）。

```sh
sudo apt install build-essential curl git ffmpeg
git clone https://github.com/AnthonyOGorman/tvhat-isdbt
cd tvhat-isdbt
make                              # ソニーのSDKファイルをダウンロードして検証し、./tvhatを作成
sudo scripts/spi-port.sh open     # 次の起動まで、HATをDVB-T/T2ドライバーから切り離す
./tvhat scan                      # 受信できるチャンネルを検索（数分）
./tvhat stream 19 > tv.ts         # 見つかったチャンネルを指定。Ctrl+Cで停止
```

`sudo scripts/spi-port.sh close`でHATを元のドライバーに戻します。`./tvhat`だけで実行するとオプションを表示します。
パケットの破損やオーバーフローが出る場合は、`-s`で別の速度を試してください。

### 映像を見る

確認したすべてのチャンネルに、スクランブルのないワンセグの映像も含まれていました。まず、録画の中身を表示します。

```sh
ffprobe tv.ts
```

`h264 ... 320x180`の映像と、番号が近い`aac`の音声を探し、その2つの番号を指定します。

```sh
ffmpeg -i tv.ts -map 0:i:0x881 -map 0:i:0x883 oneseg.mp4
```

### フルセグ

**スクランブル：** フルセグ放送はスクランブルされており、このプログラムは受信したまま出力します。視聴にはご自身のB-CASカード、
カードリーダー、別のソフトウェアが必要で、このプロジェクトには含まれません。

**電波：** フルセグ（64QAM 3/4）にはおよそ20 dBのSNRが必要です。小型の室内アンテナでは5〜8 dBでワンセグのみ、屋根のアンテナでは
30 dBでした。

## ライセンスとソニーのファイル

このリポジトリの内容はすべてGPL-2.0-onlyです。ソニーのCXD2880 SDKは再配布を認めるライセンスが見当たらないため、
**含まれていません**。`make`が、すでに公開されている[libatsc3](https://github.com/kansonkong/libatsc3)から取得して検証します。
SDKのファイルや、ビルドした`tvhat`は再配布しないでください。

ソニーおよびRaspberry Piとは関係ありません。
