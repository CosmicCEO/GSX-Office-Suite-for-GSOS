CC ?= gcc
CFLAGS ?= -std=c99 -Wall -Wextra -pedantic -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -Wno-misleading-indentation -D_GNU_SOURCE
CORE = core/gsx_base.c core/gsx_story.c core/gsx_common.c core/gsx_word.c core/gsx_layout.c core/gsx_grid.c core/gsx_formula.c core/gsx_deck.c
TESTS = tests/test_word tests/test_grid tests/test_deck

all: $(TESTS)
tests/%: tests/%.c $(CORE) core/*.h tests/t.h
	$(CC) $(CFLAGS) -o $@ $< $(CORE) -lm
check: all
	@for t in $(TESTS); do ./$$t || exit 1; done
clean:
	rm -f $(TESTS)
