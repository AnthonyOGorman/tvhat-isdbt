# Japanese TV (ISDB-T) on the Raspberry Pi TV HAT

[日本語](README.ja.md)

The Raspberry Pi TV HAT is sold for DVB-T/T2, and Linux's `cxd2880` driver supports only those, so it is usually said
not to work in Japan. The Sony CXD2880 chip on it **can** receive ISDB-T. This project switches that on and gives you the
full-HD transport stream.

If your TV HAT finds no channels in Japan with Tvheadend, `w_scan` or `dvbv5-scan`, this is why: they use the DVB-T/T2
driver, and Japanese terrestrial TV (地デジ, chideji) is ISDB-T.

```
$ ./tvhat scan 19
ch19  509.143 MHz   -43.9 dBm  LOCKED  SNR 29.9 dB
$ ./tvhat stream 19 > tv.ts
ch19: locked, streaming
ch19: 126808 packets, 0 damaged, 0 overflows
```

## What has been tested

| | |
|---|---|
| MangoPi MQ-Quad (Allwinner H616), Linux 5.16, TV HAT rev 1, chip id 0x6a | Works: full-HD streams, no damaged packets with a good antenna |
| Raspberry Pi | **Not tested yet.** The HAT and chip are the same and the program detects the normal SPI timing, but nobody has confirmed it. Reports welcome |

It is a userspace program, not a kernel driver: there is no `/dev/dvb` device for ISDB-T, so Tvheadend and similar
programs cannot use it directly.

## Use it

You need the TV HAT, a proper UHF antenna, and SPI switched on (on a Raspberry Pi: `sudo raspi-config`, Interface
Options, SPI).

```sh
sudo apt install build-essential curl git ffmpeg
git clone https://github.com/AnthonyOGorman/tvhat-isdbt
cd tvhat-isdbt
make                              # downloads Sony's SDK files, checks them, builds ./tvhat
sudo scripts/spi-port.sh open     # take the HAT from the DVB-T/T2 driver until the next boot
./tvhat scan                      # finds your channels in a few minutes
./tvhat stream 19 > tv.ts         # use a channel it found; Ctrl+C to stop
```

`sudo scripts/spi-port.sh close` gives the HAT back. `./tvhat` alone lists the options. If streaming reports damaged
packets or overflows, try another speed with `-s`.

### See a picture

Every channel tested also carries one-seg, a small unscrambled picture for phones. List what is in your recording:

```sh
ffprobe tv.ts
```

Find the `h264 ... 320x180` video and the `aac` audio with nearly the same number, then use those two numbers:

```sh
ffmpeg -i tv.ts -map 0:i:0x881 -map 0:i:0x883 oneseg.mp4
```

### Full HD

**Scrambling:** full-HD broadcasts are scrambled, and this program passes them on as they arrive. Watching them needs
your own B-CAS card, a card reader and separate software, which are not part of this project.

**Signal:** full HD (64QAM 3/4) needs roughly 20 dB SNR. A small indoor antenna gave 5-8 dB, enough only for one-seg; a
roof antenna gave 30 dB.

## How it works

See [docs/how-it-works.md](docs/how-it-works.md), including the MangoPi's SPI fault and the kernel patch for it.

## Licence, and Sony's files

Everything in this repository is GPL-2.0-only ([LICENSE](LICENSE)).

Sony's CXD2880 SDK is **not** included. Its files carry a Sony copyright and no licence of their own that allows passing
them on. `make` downloads 39 of them from where they are already public,
[libatsc3](https://github.com/kansonkong/libatsc3), at a fixed commit, and checks each one. Please do not add them to
this repository or share built copies of `tvhat`.

Not connected with Sony or Raspberry Pi.
