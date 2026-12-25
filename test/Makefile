# Savestate and frontend interface regression test: "make check" builds the core's sources into a
# test program and runs it. Works on Linux and on Windows (MSYS2 MINGW64).
CC       ?= gcc
CORE_DIR := ..
EMULIB   := $(CORE_DIR)/EMULib
FMSXDIR  := $(CORE_DIR)/fMSX
LIBZ80   := $(CORE_DIR)/Z80
NUKEYKT  := $(CORE_DIR)/NukeYKT
PATCH_Z80 := 1

include $(CORE_DIR)/Makefile.common

CFLAGS ?= -O2
TARGET := savestate_test

ifneq ($(SANITIZER),)
CFLAGS += -g -fsanitize=$(SANITIZER)
endif
ifeq ($(OS),Windows_NT)
TARGET := savestate_test.exe
endif

all: $(TARGET)

$(TARGET): savestate_test.c $(SOURCES_C)
	$(CC) -w $(CFLAGS) -D__LIBRETRO__ $(COREDEFINES) $(INCFLAGS) -o $@ $^ $(LDFLAGS)

check: $(TARGET)
	./$(TARGET)

clean:
	rm -f $(TARGET) MSX2.ROM MSX2EXT.ROM MSX.ROM test.rom test.sav test.cas test.m3u a.dsk b.dsk

.PHONY: all check clean
