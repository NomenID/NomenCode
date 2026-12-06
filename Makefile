# SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only
CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -D_POSIX_C_SOURCE=200809L
SRC := $(wildcard src/*.c)
HEADERS := $(wildcard src/*.h)
BIN := nomencode
LDLIBS :=

ifeq ($(OS),Windows_NT)
BIN := nomencode.exe
LDLIBS += -lws2_32
else
UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
CFLAGS += -D_DARWIN_C_SOURCE
endif
LDLIBS += -pthread
endif

all: $(BIN)

$(BIN): $(SRC) $(HEADERS)
	$(CC) $(CFLAGS) -o $@ $(SRC) $(LDLIBS)

clean:
	rm -f $(BIN) build/*.obj build/*.exe

.PHONY: all clean
