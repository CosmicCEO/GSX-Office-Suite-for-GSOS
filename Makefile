CC ?= gcc
CFLAGS ?= -std=c99 -Wall -Wextra -pedantic -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -Wno-misleading-indentation -D_GNU_SOURCE
CORE = core/gsx_base.c core/gsx_story.c core/gsx_common.c core/gsx_word.c core/gsx_style.c core/gsx_table.c core/gsx_tform.c core/gsx_layout.c core/gsx_sect.c core/gsx_grid.c core/gsx_formula.c core/gsx_func.c core/gsx_funcb.c core/gsx_edit.c core/gsx_ref.c core/gsx_deck.c core/gsx_deckx.c core/gsx_dtable.c
TESTS = tests/test_word tests/test_grid tests/test_deck tests/test_fuzz tests/test_f64 tests/test_layout_update tests/test_layout_same tests/test_sect tests/test_savefile

all: $(TESTS)
tests/%: tests/%.c $(CORE) core/*.h tests/t.h
	$(CC) $(CFLAGS) -o $@ $< $(CORE) -lm
check: all
	@for t in $(TESTS); do ./$$t || exit 1; done
clean:
	rm -f $(TESTS)

build/gsxconv: tools/gsxconv.c $(CORE) core/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ tools/gsxconv.c $(CORE) -lm

# ---- host bridge, disk image ----
build/samples/WELCOME.gsx: disk/samples/welcome.gsxt build/gsxconv
	@mkdir -p build/samples && build/gsxconv import $< $@
build/samples/BUDGET.gsx: disk/samples/budget.gsxt build/gsxconv
	@mkdir -p build/samples && build/gsxconv import $< $@
build/samples/INTRO.gsx: disk/samples/intro.gsxt build/gsxconv
	@mkdir -p build/samples && build/gsxconv import $< $@

build/samples/PLAN.gsx: disk/samples/kestrelune/plan.gsxt build/gsxconv
	@mkdir -p build/samples && build/gsxconv import $< $@
build/samples/CASE.gsx: disk/samples/kestrelune/case.gsxt build/gsxconv
	@mkdir -p build/samples && build/gsxconv import $< $@
build/samples/PITCH.gsx: disk/samples/kestrelune/pitch.gsxt build/gsxconv
	@mkdir -p build/samples && build/gsxconv import $< $@

SAMPLES = build/samples/WELCOME.gsx build/samples/BUDGET.gsx build/samples/INTRO.gsx build/samples/PLAN.gsx build/samples/CASE.gsx build/samples/PITCH.gsx
disk: $(SAMPLES) disk/manifest.txt
	python3 tools/mkprodos.py --volume GSX.OFFICE --size 32M --manifest disk/manifest.txt --out build/gsx-office.po --2mg build/gsx-office.2mg
	python3 tools/mkprodos.py --verify build/gsx-office.po --list

check-host: build/gsxconv
	python3 tests/test_prodos.py
	python3 tests/test_bridge.py

.PHONY: disk check-host
