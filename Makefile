CC      ?= gcc
CFLAGS  := -std=c99 -O2 -Wall -Wextra -Werror -fPIC -Iinclude
LDFLAGS := -lm

SRCDIR  := src
OBJDIR  := obj
SRCS    := $(SRCDIR)/vm.c $(SRCDIR)/bytecode.c $(SRCDIR)/disassemble.c $(SRCDIR)/envelope.c
OBJS    := $(patsubst $(SRCDIR)/%.c,$(OBJDIR)/%.o,$(SRCS))

SANFLAGS := -std=c99 -g -O1 -Wall -Wextra -Werror -Iinclude \
            -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all
FUZZ_PROGRAMS ?= 300000
FUZZ_SEED     ?= 1

.PHONY: all clean test sanitize

all: libflux.a libflux.so

$(OBJDIR)/%.o: $(SRCDIR)/%.c include/flux.h | $(OBJDIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJDIR):
	mkdir -p $(OBJDIR)

libflux.a: $(OBJS)
	ar rcs $@ $^

libflux.so: $(OBJS)
	$(CC) -shared -o $@ $^ $(LDFLAGS)

# Link the static library by name: -lflux would pick libflux.so when it exists,
# and the test program could not find it at run time.
test: libflux.a
	$(CC) -std=c99 -Wall -Wextra -Werror -Iinclude -o test_runner test/test_vm.c libflux.a $(LDFLAGS)
	./test_runner
	$(CC) -std=c99 -Wall -Wextra -Werror -Iinclude -o envelope_runner test/test_envelope.c libflux.a $(LDFLAGS)
	./envelope_runner

# Unit tests and the fuzzer under AddressSanitizer and UndefinedBehaviorSanitizer.
sanitize:
	mkdir -p build
	$(CC) $(SANFLAGS) -o build/test_san test/test_vm.c $(SRCS) $(LDFLAGS)
	$(CC) $(SANFLAGS) -o build/envelope_san test/test_envelope.c $(SRCS) $(LDFLAGS)
	$(CC) $(SANFLAGS) -o build/fuzz test/fuzz.c $(SRCS) $(LDFLAGS)
	ASAN_OPTIONS=max_allocation_size_mb=64 ./build/test_san
	./build/envelope_san
	./build/fuzz $(FUZZ_PROGRAMS) $(FUZZ_SEED)

clean:
	rm -rf $(OBJDIR) build libflux.a libflux.so test_runner envelope_runner
