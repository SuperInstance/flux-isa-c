/* Feeds the decoder, VM, encoder and disassembler random programs.
   Run it under the sanitizers: make sanitize. Same seed, same programs. */
#include "flux.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t state;

static uint64_t rnd(void) {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

static double operand(void) {
    static const double special[] = {
        0.0, 1.0, -1.0, 2.0, 15.0, 16.0, 0.5, -0.0, 1e30, -1e30,
        2147483647.0, -2147483649.0, 9.3e18, NAN, INFINITY, -INFINITY
    };
    uint64_t r = rnd();
    if (r % 8 == 0) { double d; uint64_t bits = rnd(); memcpy(&d, &bits, 8); return d; }
    if (r % 2 == 0) return (double)(int)(rnd() % 40) - 3.0;
    return special[rnd() % (sizeof(special) / sizeof(special[0]))];
}

static uint8_t opcode(void) {
    static const uint8_t known[] = {
        0x01, 0x02, 0x03, 0x04, 0x05, 0x10, 0x11, 0x12, 0x13, 0x20, 0x21, 0x22, 0x23, 0x24,
        0x30, 0x31, 0x32, 0x33, 0x34, 0x40, 0x41, 0x42, 0x43, 0x50, 0x51, 0x52, 0x53,
        0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x70, 0x71, 0x72, 0x73
    };
    if (rnd() % 64 == 0) return (uint8_t)rnd();
    /* PUSH often, or most programs stop at once on an empty stack. */
    if (rnd() % 4 == 0) return FLUX_PUSH;
    return known[rnd() % sizeof(known)];
}

/* A well-formed program, sometimes damaged afterwards. */
static size_t make_program(uint8_t *buf) {
    uint32_t count = (uint32_t)(rnd() % 24);
    const uint8_t head[8] = { 0x58, 0x55, 0x4C, 0x46, 1, 0, 0, 0 };
    size_t len = 12;
    memcpy(buf, head, 8);
    for (int i = 0; i < 4; i++) buf[8 + i] = (uint8_t)(count >> (8 * i));
    for (uint32_t i = 0; i < count; i++) {
        uint8_t op = opcode();
        uint8_t n = (uint8_t)(op == FLUX_PUSH ? 1 + rnd() % 4 : rnd() % 3);
        buf[len++] = op;
        buf[len++] = n;
        buf[len++] = 0;
        buf[len++] = 0;
        for (int j = 0; j < n; j++) { double d = operand(); memcpy(buf + len, &d, 8); len += 8; }
        if (rnd() % 4 == 0) for (int j = 0; j < FLUX_LABEL_SIZE; j++) buf[len++] = (uint8_t)rnd();
        else { memset(buf + len, 0, FLUX_LABEL_SIZE); len += FLUX_LABEL_SIZE; }
    }
    if (rnd() % 4 == 0) {
        for (uint64_t k = 1 + rnd() % 6; k > 0; k--) buf[rnd() % len] = (uint8_t)rnd();
        if (rnd() % 2 == 0) len = rnd() % (len + 1);
    }
    return len;
}

int main(int argc, char **argv) {
    long programs = argc > 1 ? atol(argv[1]) : 200000;
    state = argc > 2 ? strtoull(argv[2], NULL, 10) : 1;
    if (state == 0) state = 1;

    static uint8_t scratch[12 + 24 * (4 + 4 * 8 + FLUX_LABEL_SIZE)];
    long decoded = 0, finished = 0, limited = 0;
    flux_vm_t vm;
    if (flux_vm_init(&vm, 16)) return 1;
    vm.max_steps = 2000;

    for (long n = 0; n < programs; n++) {
        size_t len;
        if (rnd() % 8 == 0) { /* plain noise */
            len = rnd() % 128;
            for (size_t i = 0; i < len; i++) scratch[i] = (uint8_t)rnd();
        } else {
            len = make_program(scratch);
        }
        /* An exact-size copy, so reading one byte too far is caught. */
        uint8_t *input = (uint8_t *)malloc(len ? len : 1);
        if (!input) return 1;
        memcpy(input, scratch, len);

        flux_bytecode_t bc;
        if (flux_bytecode_decode(input, len, &bc) == 0) {
            decoded++;
            flux_result_t result;
            int rc = flux_vm_execute(&vm, &bc, &result);
            finished += rc == 0;
            limited += rc == -6;
            free(result.trace);

            char *text = flux_disassemble_all(&bc);
            free(text);
            if (bc.instruction_count > 0) {
                size_t size = 1 + rnd() % 80;
                char *line = (char *)malloc(size);
                flux_disassemble(&bc.instructions[rnd() % (uint64_t)bc.instruction_count], line, size);
                free(line);
            }
            uint8_t *encoded = NULL;
            flux_bytecode_encode(&bc, &encoded);
            free(encoded);
            flux_instruction_t extra;
            memset(&extra, 0, sizeof(extra));
            extra.opcode = FLUX_NOP;
            flux_bytecode_push(&bc, &extra);
        }
        flux_bytecode_free(&bc);
        free(input);
    }

    flux_vm_destroy(&vm);
    printf("programs=%ld decoded=%ld ran_to_end=%ld hit_step_limit=%ld\n",
           programs, decoded, finished, limited);
    return 0;
}
