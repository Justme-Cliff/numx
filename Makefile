CC      ?= cc
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra -Wpedantic
LDLIBS   = -lm

SRC = src/nx_bigint.c src/nx_num.c src/nx_dmath.c src/nx_ntheory.c src/nx_safeint.c
OBJ = $(SRC:.c=.o)
HDR = include/numx.h src/nx_internal.h

all: libnumx.a demo

libnumx.a: $(OBJ)
	ar rcs $@ $(OBJ)

%.o: %.c $(HDR)
	$(CC) $(CFLAGS) -c $< -o $@

test_all: tests/test_all.c libnumx.a
	$(CC) $(CFLAGS) tests/test_all.c libnumx.a $(LDLIBS) -o $@

demo: examples/demo.c libnumx.a
	$(CC) $(CFLAGS) examples/demo.c libnumx.a $(LDLIBS) -o $@

test: test_all
	./test_all

clean:
	rm -f $(OBJ) libnumx.a test_all demo

.PHONY: all test clean
