// SPDX-License-Identifier: GPL-2.0-only
/*
 * tvhat: receive Japanese ISDB-T on the Raspberry Pi TV HAT (Sony CXD2880) from userspace, over spidev.
 * The demodulator setup is Sony's own CXD2880 SDK, fetched by scripts/fetch-sdk.sh. This file supplies
 * what the SDK leaves to the platform (SPI access, timing) and the transport stream reader.
 */
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include <linux/spi/spidev.h>

#include "sony_integ.h"
#include "sony_tunerdemod_isdbt.h"
#include "sony_tunerdemod_isdbt_monitor.h"
#include "sony_tunerdemod_monitor.h"
#include "smt_ew100_lna_thresh.h"

#define REG_HZ 4000000		/* register access */
#define TS_MAX_PKT 21		/* spidev's default buffer is 4096 bytes */
#define FIRST_CH 13
#define LAST_CH 52

static int fd;
static uint32_t spi_hz = REG_HZ;
static uint32_t ts_hz = 24000000;
static int early = -1;		/* 1: received data starts one bit early, 0: normal, -1: find out */
static volatile sig_atomic_t quit;

static void on_quit(int sig) { quit = 1; }

/* ---- what the SDK expects from the platform ---- */

void BrUser_delay(void *h, int ms) { usleep(ms * 1000); }

static uint32_t now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

sony_result_t sony_stopwatch_start(sony_stopwatch_t *s) { s->startTime = now_ms(); return SONY_RESULT_OK; }
sony_result_t sony_stopwatch_sleep(sony_stopwatch_t *s, uint32_t ms) { usleep(ms * 1000); return SONY_RESULT_OK; }
sony_result_t sony_stopwatch_elapsed(sony_stopwatch_t *s, uint32_t *e) { *e = now_ms() - s->startTime; return SONY_RESULT_OK; }

static int xfer(const uint8_t *tx, uint8_t *rx, uint32_t n)
{
	struct spi_ioc_transfer t = { .tx_buf = (unsigned long)tx, .rx_buf = (unsigned long)rx,
				      .len = n, .speed_hz = spi_hz, .bits_per_word = 8 };

	return ioctl(fd, SPI_IOC_MESSAGE(1), &t) == (int)n ? 0 : -1;
}

/* Send a command and read the answer in one transfer, undoing the one-bit shift where the board has it. */
static int spi_read(const uint8_t *cmd, int cn, uint8_t *out, int n)
{
	static uint8_t tx[4096], rx[4096];
	int i;

	memset(tx, 0, cn + n);
	memcpy(tx, cmd, cn);
	if (xfer(tx, rx, cn + n))
		return -1;
	for (i = 0; i < n; i++)
		out[i] = early ? ((rx[cn + i - 1] & 1) << 7) | (rx[cn + i] >> 1) : rx[cn + i];
	return 0;
}

static sony_result_t rd(sony_regio_t *r, sony_regio_target_t tgt, uint8_t sub, uint8_t *data, uint32_t size)
{
	while (size) {
		uint32_t n = size > 255 ? 255 : size;
		uint8_t cmd[6] = { tgt == SONY_REGIO_TARGET_SYSTEM ? 0x0b : 0x0a, sub, n };

		if (spi_read(cmd, 6, data, n))
			return SONY_RESULT_ERROR_IO;
		data += n;
		sub += n;
		size -= n;
	}
	return SONY_RESULT_OK;
}

static sony_result_t wr(sony_regio_t *r, sony_regio_target_t tgt, uint8_t sub, const uint8_t *data, uint32_t size)
{
	while (size) {
		uint8_t tx[260] = { 0 }, rx[260];
		uint32_t n = size > 255 ? 255 : size;

		tx[0] = tgt == SONY_REGIO_TARGET_SYSTEM ? 0x0f : 0x0e;
		tx[1] = sub;
		tx[2] = n;
		memcpy(tx + 3, data, n);
		if (xfer(tx, rx, n + (tgt == SONY_REGIO_TARGET_SYSTEM ? 4 : 3)))
			return SONY_RESULT_ERROR_IO;
		data += n;
		sub += n;
		size -= n;
	}
	return SONY_RESULT_OK;
}

static sony_result_t wr1(sony_regio_t *r, sony_regio_target_t tgt, uint8_t sub, uint8_t v)
{
	return wr(r, tgt, sub, &v, 1);
}

/* The chip ID (SYS bank 0, register 0xfd) is 0x62 or 0x6a, and neither can be mistaken for the other alignment. */
static int find_chip(void)
{
	static const uint8_t cmd[6] = { 0x0b, 0xfd, 1 };
	uint8_t id[2] = { 0 };
	int want = early, k;

	wr1(NULL, SONY_REGIO_TARGET_SYSTEM, 0x00, 0x00);
	usleep(10000);
	for (k = 0; k < 2; k++) {
		if (want >= 0 && want != k)
			continue;
		early = k;
		if (!spi_read(cmd, 6, &id[k], 1) && SONY_TUNERDEMOD_CHIP_ID_VALID(id[k])) {
			fprintf(stderr, "CXD2880 found, id 0x%02x, %s SPI timing\n", id[k], k ? "one-bit-early" : "normal");
			return 0;
		}
	}
	fprintf(stderr, "no CXD2880 answered (read 0x%02x, or 0x%02x if one bit early)\n", id[0], id[1]);
	return -1;
}

#define CHECK(x) do { sony_result_t e_ = (x); if (e_) { \
	fprintf(stderr, "SDK error %d at line %d\n", e_, __LINE__); return 1; } } while (0)

/* ---- tuning ---- */

static int tune(sony_tunerdemod_t *td, int ch)
{
	sony_isdbt_tune_param_t p = { .centerFreqKHz = 473143 + 6000 * (ch - 13), .bandwidth = SONY_DTV_BW_6_MHZ };

	CHECK(sony_tunerdemod_isdbt_Tune1(td, &p));
	usleep(SONY_TUNERDEMOD_WAIT_AGC_STABLE * 1000);
	CHECK(sony_tunerdemod_isdbt_Tune2(td, &p));
	return 0;
}

/* 1: transport stream locked, 0: not, -1: error. */
static int lock(sony_tunerdemod_t *td, int ch, int tries, int polls)
{
	int i;

	for (; tries > 0 && !quit; tries--) {
		if (tune(td, ch))
			return -1;
		for (i = 0; i < polls && !quit; i++) {
			uint8_t demod = 0, ts = 0, unlock = 0;

			usleep(200000);
			sony_tunerdemod_isdbt_monitor_SyncStat(td, &demod, &ts, &unlock);
			if (ts)
				return 1;
		}
	}
	return 0;
}

static int scan(sony_tunerdemod_t *td, int from, int to)
{
	int ch, found = 0;

	for (ch = from; ch <= to && !quit; ch++) {
		int locked = lock(td, ch, from == to ? 4 : 2, 10), rf = 0, snr = 0;

		if (locked < 0)
			return 1;
		sony_tunerdemod_monitor_RFLevel(td, &rf);
		printf("ch%d  %d.%03d MHz  %6.1f dBm  ", ch, 473 + 6 * (ch - 13), 143, rf / 1000.0);
		if (!locked) {
			puts("-");
			continue;
		}
		found++;
		usleep(500000);
		if (sony_tunerdemod_isdbt_monitor_SNR(td, &snr))
			puts("LOCKED");
		else
			printf("LOCKED  SNR %.1f dB\n", snr / 1000.0);
	}
	return found ? 0 : 2;
}

/* Write the channel's transport stream, without null packets, to fd out until stopped. */
static int stream(sony_tunerdemod_t *td, int ch, int out)
{
	static uint8_t buf[TS_MAX_PKT * 188];
	uint8_t flt[65] = { 0x01, 0x3f, 0xff }, clr = 0x03, inf = 0x20, info[2];
	long packets = 0, bad = 0, over = 0;
	uint32_t last;
	int i, l = lock(td, ch, 4, 25);

	if (l < 1) {
		if (!l)
			fprintf(stderr, "ch%d: no lock\n", ch);
		return l ? 1 : 2;
	}
	fprintf(stderr, "ch%d: locked, streaming\n", ch);
	CHECK(wr1(td->pRegio, SONY_REGIO_TARGET_DEMOD, 0x00, 0x00));
	CHECK(wr(td->pRegio, SONY_REGIO_TARGET_DEMOD, 0x50, flt, 65));
	xfer(&clr, info, 1);	/* empty the chip's buffer */
	spi_hz = ts_hz;
	last = now_ms();
	while (!quit && now_ms() - last < 8000) {	/* give up if the signal stays away */
		int n;

		if (spi_read(&inf, 1, info, 2))
			break;
		if (info[0] & 0x10)
			over++;
		n = ((info[0] & 7) << 8) | info[1];
		if (!n) {
			usleep(3000);
			continue;
		}
		if (n > TS_MAX_PKT)
			n = TS_MAX_PKT;
		uint8_t cmd[3] = { 0x10, n >> 8, n };
		if (spi_read(cmd, 3, buf, n * 188))
			break;
		for (i = 0; i < n; i++)
			bad += buf[i * 188] != 0x47 || (buf[i * 188 + 1] & 0x80);
		packets += n;
		if (write(out, buf, n * 188) != n * 188)
			break;
		last = now_ms();
	}
	spi_hz = REG_HZ;
	fprintf(stderr, "ch%d: %ld packets, %ld damaged, %ld overflows\n", ch, packets, bad, over);
	return 0;
}

static int usage(void)
{
	fprintf(stderr,
		"usage: tvhat [options] scan [channel]   look for stations (UHF %d-%d, or one channel)\n"
		"       tvhat [options] stream channel   write its MPEG-TS to standard output\n"
		"options: -d device   spidev device (/dev/spidev0.0)\n"
		"         -s MHz      SPI speed for the stream (24)\n"
		"         -e 0|1      force normal or one-bit-early SPI timing (default: detect)\n", FIRST_CH, LAST_CH);
	return 64;
}

int main(int argc, char **argv)
{
	static sony_tunerdemod_t td;
	static sony_regio_t regio = { .ReadRegister = rd, .WriteRegister = wr, .WriteOneRegister = wr1 };
	sony_tunerdemod_create_param_t cp = { .tsOutputIF = SONY_TUNERDEMOD_TSOUT_IF_SPI,
		.enableInternalLDO = 1, .xtalShareType = SONY_TUNERDEMOD_XTAL_SHARE_NONE,
		.xosc_cap = 18, .xosc_i = 8 };
	const char *dev = "/dev/spidev0.0";
	uint8_t mode = SPI_MODE_0;
	int o, ch = 0, streaming, ret;

	while ((o = getopt(argc, argv, "d:s:e:")) != -1) {
		if (o == 'd')
			dev = optarg;
		else if (o == 's' && atoi(optarg) >= 1 && atoi(optarg) <= 60)
			ts_hz = atoi(optarg) * 1000000;
		else if (o == 'e' && (!strcmp(optarg, "0") || !strcmp(optarg, "1")))
			early = atoi(optarg);
		else
			return usage();
	}
	argc -= optind;
	argv += optind;
	if (argc < 1 || argc > 2)
		return usage();
	streaming = !strcmp(argv[0], "stream");
	if ((!streaming && strcmp(argv[0], "scan")) || (streaming && argc != 2))
		return usage();
	if (argc == 2 && ((ch = atoi(argv[1])) < FIRST_CH || ch > LAST_CH))
		return usage();
	if (streaming && isatty(1)) {
		fprintf(stderr, "send the stream to a file or another program, for example: tvhat stream %d > tv.ts\n", ch);
		return 64;
	}

	signal(SIGTERM, on_quit);
	signal(SIGINT, on_quit);
	signal(SIGPIPE, SIG_IGN);
	setvbuf(stdout, NULL, _IOLBF, 0);
	fd = open(dev, O_RDWR);
	if (fd < 0 || flock(fd, LOCK_EX | LOCK_NB) || ioctl(fd, SPI_IOC_WR_MODE, &mode)) {
		perror(dev);
		return 1;
	}
	if (find_chip())
		return 1;
	CHECK(sony_tunerdemod_Create(&td, &regio, &cp));
	CHECK(sony_integ_Initialize(&td));
	CHECK(sony_tunerdemod_SetConfig(&td, SONY_TUNERDEMOD_CONFIG_TSPIN_CURRENT, 0));
	CHECK(sony_tunerdemod_SetLNAThreshold(&td, &SMT_EW100_AIR_LNA_THRESH, NULL));
	/* Clock mode C gave the steadiest lock for 6 MHz ISDB-T. */
	CHECK(sony_tunerdemod_SetConfig(&td, SONY_TUNERDEMOD_CONFIG_FIXED_CLOCKMODE, SONY_TUNERDEMOD_CLOCKMODE_C));

	ret = streaming ? stream(&td, ch, 1) : scan(&td, ch ? ch : FIRST_CH, ch ? ch : LAST_CH);
	sony_tunerdemod_Sleep(&td);
	return ret;
}
