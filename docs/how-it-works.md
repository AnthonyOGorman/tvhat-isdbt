# How it works

## ISDB-T on the CXD2880

- Linux's `cxd2880` driver has no ISDB-T. The first version Sony posted, in March 2017, still had
  [ISDB-T system types](https://lkml.iu.edu/hypermail/linux/kernel/1703.0/04074.html); the
  [v3 cover letter](https://lwn.net/Articles/731131/) says that code was removed.
- Sony's own CXD2880 SDK (2014-2016) has the full ISDB-T demodulator setup, and is what this project uses. The key
  setting is SYS register 0x31 = 6 (1 is DVB-T, 2 is DVB-T2).
- `src/tvhat.c` adds what the SDK leaves to the platform: SPI access, timing, and reading the transport stream.

Useful registers (demodulator side, bank/register):

| | |
|---|---|
| 0e/10 | bit 0 demodulator lock, bit 4 unlock, bit 5 transport stream lock |
| 0e/32, 13 bytes | TMCC. `3d 25 8b 4b 3f ff 25 8b 4b 3f ff ff fc` = one-seg QPSK 2/3 plus 12 segments of 64QAM 3/4 |
| 0d/10 | sequence state. 6 means OFDM sync. **5 is reached with no signal at all**, so it proves nothing |
| 00/50, 65 bytes | PID filter. `01 3f ff` drops null packets |

Settings used: 6 MHz channels, clock mode C, the SMT-EW100 module's LNA table, crystal capacitance 18, current 8.

The stream is read over SPI as in Linux's `cxd2880-spi.c`: command 0x20 gives the number of waiting packets, 0x10 reads
them, 0x03 empties the buffer. Full HD is about 17 Mbit/s, so the bus runs at 24 MHz.

## The MangoPi MQ-Quad's early bit

On this board, data from the HAT arrives one bit early on SPI1: the chip ID 0x6a reads as 0xd4, with its top bit in the
last bit of the command phase. Doing the command and the answer in one full-duplex transfer keeps that bit, and shifting
the result by one restores it. `tvhat` finds out which timing a board has from the chip ID.

With the correction, 2000 reads of 32 bytes had no errors at each speed from 4 to 33 MHz; at 48 MHz all failed.

## Kernel files (MangoPi only)

ISDB-T reception does **not** need these.

- `kernel/mq-quad-spi-early-rx.patch`: lets the normal DVB-T/T2 `cxd2880` driver attach on this board. Made for Linux
  5.16.17; apply it with `patch -p1` inside `drivers/media/dvb-frontends/cxd2880`, then load the module with
  `single_burst=1`. It limits register access to 4 MHz and does not correct the driver's own stream reads. DVB-T/T2
  reception was not tested.
- `kernel/mq-quad-tv-hat.dts`: overlay that switches on SPI1 with chip select PH5, where the HAT is wired. Its device
  has a private name, so no driver takes it by itself: run `spi-port.sh open`.
