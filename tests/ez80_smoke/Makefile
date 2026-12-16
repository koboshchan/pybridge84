NAME = PYBSMK
DESCRIPTION = "PYBRIDGE LibLoad smoke test"
ARCHIVED = NO
COMPRESSED = NO
HAS_PRINTF = NO
CFLAGS = -Wall -Wextra -Oz -I../../include
EXTRA_LIBLOAD_LIBS = $(abspath ../../dist/libload/pybridge.lib)

CEDEV ?= $(HOME)/CEdev
export PATH := $(CEDEV)/bin:$(PATH)

include $(CEDEV)/meta/makefile.mk
