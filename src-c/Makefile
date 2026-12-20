CC ?= cc

LANETK_C_DIR ?= ../LaneTK/src-c

SRC := lib/greetd.c lib/greeter.c
TK_SRC := $(LANETK_C_DIR)/lib/xwin.c $(LANETK_C_DIR)/lib/draw.c $(LANETK_C_DIR)/lib/widget.c $(LANETK_C_DIR)/lib/entry.c $(LANETK_C_DIR)/lib/xsessions.c $(LANETK_C_DIR)/lib/golden.c $(LANETK_C_DIR)/lib/log.c $(LANETK_C_DIR)/lib/loop.c $(LANETK_C_DIR)/lib/arena.c $(LANETK_C_DIR)/lib/strbuf.c $(LANETK_C_DIR)/lib/pathbuf.c $(LANETK_C_DIR)/lib/fdutil.c $(LANETK_C_DIR)/lib/ipc.c

CFLAGS ?= -std=c11 -D_GNU_SOURCE -O1 -g -Wall -Wextra -Werror -fanalyzer \
	-fstack-protector-strong -D_FORTIFY_SOURCE=2
PC_CFLAGS := $(shell pkg-config --cflags pangocairo)
PC_LIBS := $(shell pkg-config --libs pangocairo)
SAN ?= -fsanitize=address,undefined
INC := -Iinclude -I$(LANETK_C_DIR)/include
LDLIBS := -lxcb $(PC_LIBS)

BINS := build/test_greetd build/test_ui build/lefty

all: $(BINS)

build/test_greetd: tests/test_greetd.c $(SRC) $(TK_SRC)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SAN) $(PC_CFLAGS) $(INC) $< $(SRC) $(TK_SRC) $(LDLIBS) -o $@

build/test_ui: tests/test_ui.c $(SRC) $(TK_SRC)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SAN) $(PC_CFLAGS) $(INC) $< $(SRC) $(TK_SRC) $(LDLIBS) -o $@

build/lefty: tools/lefty_main.c $(SRC) $(TK_SRC)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SAN) $(PC_CFLAGS) $(INC) $< $(SRC) $(TK_SRC) $(LDLIBS) -lxkbcommon -o $@

test: all
	ASAN_OPTIONS=detect_leaks=0 ./build/test_greetd
	@if command -v xvfb-run >/dev/null 2>&1; then \
		ASAN_OPTIONS=detect_leaks=0 xvfb-run -a ./build/test_ui; \
	else \
		ASAN_OPTIONS=detect_leaks=0 ./build/test_ui; \
	fi

clean:
	rm -rf build

.PHONY: all test clean
