# oncall-board firmware — 电脑上的编译与验证
#
# 这里只编译与硬件无关的应用层：版式、指令队列、状态机。
# 真实固件用 TuyaOpen 的构建系统编，见 README.md。

CC      ?= cc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2
CPPFLAGS = -Isrc -Iinclude
LDLIBS   = -lm
PYTHON  ?= python3

SRC     = src/ui_layout.c src/ui_core.c src/state_machine.c
TEST    = tests/test_state.c
PREVIEW = tools/render_preview.c

.PHONY: all preview test clean

all: preview test

build:
	@mkdir -p build

preview: build
	$(CC) $(CFLAGS) $(CPPFLAGS) $(PREVIEW) $(SRC) -o build/render_preview $(LDLIBS)
	./build/render_preview
	$(PYTHON) tools/pbm2bmp.py build/ambient.pbm build/ambient.bmp
	$(PYTHON) tools/pbm2bmp.py build/alert.pbm build/alert.bmp
	$(PYTHON) tools/pbm2bmp.py build/answer.pbm build/answer.bmp

test: build
	$(CC) $(CFLAGS) $(CPPFLAGS) $(TEST) $(SRC) -o build/test_state
	./build/test_state

clean:
	rm -rf build
