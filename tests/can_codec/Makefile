# Host-side unit test for the CAN frame codec (no HAL, no target hardware).
# On Windows this Makefile is driven by GNU Make with cmd.exe as the shell.

CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Werror -I../../App/Inc
BIN = can_codec_test
SRC = can_codec_test.c ../../App/Src/eps_can_codec.c

ifeq ($(OS),Windows_NT)
EXE = .exe
RUN = $(BIN).exe
else
EXE =
RUN = ./$(BIN)
endif

$(BIN)$(EXE): $(SRC) ../../App/Inc/eps_can_codec.h ../../App/Inc/eps_types.h
	$(CC) $(CFLAGS) $(SRC) -o $@

test: $(BIN)$(EXE)
	$(RUN)

clean:
	-rm -f $(BIN) $(BIN).exe

.PHONY: test clean
