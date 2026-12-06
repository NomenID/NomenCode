CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -D_POSIX_C_SOURCE=200809L
SRC := $(wildcard src/*.c)
HEADERS := $(wildcard src/*.h)
BIN := nomencode
LDLIBS :=

ifeq ($(OS),Windows_NT)
BIN := nomencode.exe
LDLIBS += -lws2_32
endif

all: $(BIN)

$(BIN): $(SRC) $(HEADERS)
	$(CC) $(CFLAGS) -o $@ $(SRC) $(LDLIBS)

clean:
	rm -f $(BIN) build/*.obj build/*.exe

.PHONY: all clean
