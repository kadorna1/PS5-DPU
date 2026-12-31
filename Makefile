.PHONY: host web-host ps5 clean

HOST_CFLAGS := $(shell pkg-config --cflags sdl2)
HOST_LIBS := $(shell pkg-config --libs sdl2)
SOURCES := src/main.c src/dpu.c src/firmware.c src/sha256.c
WEB_SOURCES := src/web_server.c src/dpu.c src/firmware.c src/sha256.c

host:
	$(CC) -O2 -Wall -Wextra -std=c11 -D_DEFAULT_SOURCE $(HOST_CFLAGS) $(SOURCES) -o PS5-DPU-host $(HOST_LIBS) -lm

web-host:
	$(CC) -O2 -Wall -Wextra -std=c11 -D_DEFAULT_SOURCE $(WEB_SOURCES) -o PS5-DPU-web-host

ps5:
	./tools/build_ps5.sh

clean:
	rm -f PS5-DPU-host PS5-DPU-web-host PS5-DPU.elf
