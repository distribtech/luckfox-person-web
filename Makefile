CC ?= gcc
CFLAGS ?= -O2 -Wall -Wextra -pedantic -pthread
LDFLAGS ?=

OUT_DIR := out
NATIVE_DIR := $(OUT_DIR)/native
ARM_DIR := $(OUT_DIR)/arm

SRC := src/person_webd.c
NATIVE_BIN := $(NATIVE_DIR)/person-webd
ARM_BIN := $(ARM_DIR)/person-webd

.PHONY: all native cross test clean

all: native

native: $(NATIVE_BIN)

cross: $(ARM_BIN)

test: native
	./tests/test_integration.sh $(NATIVE_BIN)

$(NATIVE_BIN): $(SRC)
	mkdir -p $(NATIVE_DIR)
	$(CC) $(CFLAGS) $< -o $@ $(LDFLAGS)

$(ARM_BIN): $(SRC)
	mkdir -p $(ARM_DIR)
	$(CROSS_COMPILE)gcc $(CFLAGS) $< -o $@ $(LDFLAGS)

clean:
	rm -rf $(OUT_DIR)
