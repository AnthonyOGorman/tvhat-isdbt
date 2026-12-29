# make: download the SDK if needed, then build ./tvhat. Cross-build with CC=aarch64-linux-gnu-gcc LDFLAGS=-static.
CFLAGS ?= -O2
tvhat: src/tvhat.c src/brUser.h sdk/.ok
	$(CC) $(CFLAGS) -std=gnu11 -Isrc -Isdk src/tvhat.c sdk/*.c $(LDFLAGS) -o $@

sdk/.ok: scripts/fetch-sdk.sh scripts/sdk.sha256
	sh scripts/fetch-sdk.sh
	touch $@

clean:
	rm -f tvhat

.PHONY: clean
