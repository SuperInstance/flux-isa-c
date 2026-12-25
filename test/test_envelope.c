/* The envelope, against the vectors shared by the five FLUX versions.
   Run from the repository root: it reads test-vectors/envelope.json. */
#include "flux.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

#define EXPECT(cond, what) do { \
    if (!(cond)) { printf("  FAIL: %s (line %d)\n", (what), __LINE__); failures++; } \
} while (0)

#define MAX_BYTES 512

typedef struct {
    char    reader[8];
    char    why[16];
    size_t  len;
    uint8_t bytes[MAX_BYTES];
} vector_t;

/* The file holds one vector to a line. */
static int field(const char *line, const char *key, char *out, size_t size) {
    char pattern[24];
    snprintf(pattern, sizeof(pattern), "\"%s\": \"", key);
    const char *at = strstr(line, pattern);
    if (!at) return 0;
    at += strlen(pattern);
    size_t n = strcspn(at, "\"");
    if (n >= size) return 0;
    memcpy(out, at, n);
    out[n] = '\0';
    return 1;
}

static int load(vector_t *v, int max) {
    FILE *f = fopen("test-vectors/envelope.json", "r");
    if (!f) return 0;
    static char line[2 * MAX_BYTES + 128], hex[2 * MAX_BYTES + 1];
    int count = 0;
    while (count < max && fgets(line, sizeof(line), f)) {
        if (!field(line, "hex", hex, sizeof(hex))) continue;
        vector_t *out = &v[count];
        memset(out, 0, sizeof(*out));
        field(line, "reader", out->reader, sizeof(out->reader));
        field(line, "why", out->why, sizeof(out->why));
        out->len = strlen(hex) / 2;
        for (size_t i = 0; i < out->len; i++) {
            unsigned byte = 0;
            if (sscanf(hex + 2 * i, "%2x", &byte) != 1) { fclose(f); return 0; }
            out->bytes[i] = (uint8_t)byte;
        }
        count++;
    }
    fclose(f);
    return count;
}

/* Open an exact-size copy, so that the sanitizers catch a read past the end. */
static int open_copy(const uint8_t *bytes, size_t len, uint8_t *dialect) {
    uint8_t *copy = (uint8_t *)malloc(len ? len : 1);
    if (!copy) exit(1);
    if (len) memcpy(copy, bytes, len);
    flux_bytecode_t bc;
    int rc = flux_envelope_open(copy, len, &bc, dialect);
    if (rc != FLUX_ENVELOPE_OK)
        EXPECT(bc.instructions == NULL && bc.instruction_count == 0, "failed open leaves nothing");
    flux_bytecode_free(&bc);
    free(copy);
    return rc;
}

/* Push two numbers, add, halt. */
static void program(flux_bytecode_t *bc) {
    flux_instruction_t push = { .opcode = FLUX_PUSH, .operand_count = 2, .operands = {2.0, 3.0} };
    flux_instruction_t add = { .opcode = FLUX_ADD };
    flux_instruction_t halt = { .opcode = FLUX_HALT };
    if (flux_bytecode_init(bc, 3)) exit(1);
    flux_bytecode_push(bc, &push);
    flux_bytecode_push(bc, &add);
    flux_bytecode_push(bc, &halt);
}

static int expected(const char *why) {
    if (!strcmp(why, "magic")) return FLUX_ENVELOPE_BAD_MAGIC;
    if (!strcmp(why, "version")) return FLUX_ENVELOPE_BAD_VERSION;
    if (!strcmp(why, "dialect")) return FLUX_ENVELOPE_WRONG_DIALECT;
    if (!strcmp(why, "reserved")) return FLUX_ENVELOPE_NOT_ZERO;
    if (!strcmp(why, "too_short") || !strcmp(why, "too_long")) return FLUX_ENVELOPE_BAD_LENGTH;
    if (!strcmp(why, "crc")) return FLUX_ENVELOPE_BAD_CRC;
    return 1;
}

int main(void) {
    static vector_t vectors[64];
    int count = load(vectors, 64);
    const vector_t *mine = NULL;
    int others = 0, damaged = 0;

    printf("FLUX envelope tests\n");
    EXPECT(count == 40, "5 programs and 35 damaged vectors");
    for (int i = 0; i < count; i++)
        if (!vectors[i].why[0] && !strcmp(vectors[i].reader, "c")) mine = &vectors[i];
    if (!mine) { printf("no vector for c\n"); return 1; }

    /* Seals to exactly the vector, opens again and runs. */
    flux_bytecode_t bc, opened;
    program(&bc);
    uint8_t *sealed = NULL;
    size_t len = flux_envelope_seal(&bc, &sealed);
    EXPECT(len == mine->len && !memcmp(sealed, mine->bytes, len), "seal gives the vector");
    free(sealed);
    EXPECT(flux_envelope_open(mine->bytes, mine->len, &opened, NULL) == FLUX_ENVELOPE_OK, "opens");
    EXPECT(opened.instruction_count == 3, "three instructions");
    flux_vm_t vm;
    flux_result_t result;
    if (flux_vm_init(&vm, 0)) return 1;
    EXPECT(flux_vm_execute(&vm, &opened, &result) == 0, "runs");
    EXPECT(vm.sp == 1 && vm.stack[0] == 5.0, "2 + 3");
    free(result.trace);
    flux_vm_destroy(&vm);
    flux_bytecode_free(&opened);

    /* Refuses the other four and says which, and every damaged one. */
    for (int i = 0; i < count; i++) {
        const vector_t *v = &vectors[i];
        uint8_t dialect = 0;
        int rc = v == mine ? 1 : open_copy(v->bytes, v->len, &dialect);
        if (v == mine) continue;
        EXPECT(rc < 0, "refused");
        if (!v->why[0]) {
            others++;
            EXPECT(rc == FLUX_ENVELOPE_WRONG_DIALECT && dialect == v->bytes[5], "wrong dialect");
            EXPECT(!strcmp(flux_dialect_name(dialect), v->reader), "dialect name");
        } else if (!strcmp(v->reader, "c")) {
            damaged++;
            EXPECT(rc == expected(v->why), v->why);
        }
    }
    EXPECT(others == 4 && damaged == 7, "all vectors seen");

    /* Every single flipped bit. */
    for (size_t bit = 0; bit < mine->len * 8; bit++) {
        uint8_t bad[MAX_BYTES];
        memcpy(bad, mine->bytes, mine->len);
        bad[bit / 8] ^= (uint8_t)(1u << (bit % 8));
        EXPECT(open_copy(bad, mine->len, NULL) != FLUX_ENVELOPE_OK, "bit flip");
    }

    /* Every shorter prefix, and never the bare form. */
    for (size_t n = 0; n < mine->len; n++)
        EXPECT(open_copy(mine->bytes, n, NULL) != FLUX_ENVELOPE_OK, "prefix");
    uint8_t *bare = NULL;
    size_t bare_len = flux_bytecode_encode(&bc, &bare);
    EXPECT(open_copy(bare, bare_len, NULL) != FLUX_ENVELOPE_OK, "bare program");
    free(bare);
    flux_bytecode_free(&bc);

    /* A sound envelope around a payload with a byte left over. The CRC-32 is
       zlib's, worked out outside this library. */
    {
        static const uint8_t left_over[] = {
            0x89, 0x46, 0x4C, 0x58, 1, 4, 0, 0, 13, 0, 0, 0, 0, 0, 0, 0,
            0x58, 0x55, 0x4C, 0x46, 1, 0, 0, 0, 0, 0, 0, 0, 0
        };
        uint8_t bytes[sizeof(left_over)];
        memcpy(bytes, left_over, sizeof(left_over));
        const uint32_t crc = 0x2D512FD2u;
        for (int i = 0; i < 4; i++) bytes[12 + i] = (uint8_t)(crc >> (8 * i));
        EXPECT(open_copy(bytes, sizeof(bytes), NULL) == FLUX_ENVELOPE_BAD_PAYLOAD, "left over");
    }

    /* Random bytes, half of them after a good start. */
    uint64_t state = 1;
    for (long n = 0; n < 100000; n++) {
        uint8_t junk[96];
        size_t size = 0;
        state ^= state << 13; state ^= state >> 7; state ^= state << 17;
        if (n % 2) {
            size = state % 17;
            memcpy(junk, mine->bytes, size);
        }
        for (size_t more = (state >> 8) % 64; more > 0; more--) {
            state ^= state << 13; state ^= state >> 7; state ^= state << 17;
            junk[size++] = (uint8_t)state;
        }
        EXPECT(open_copy(junk, size, NULL) != FLUX_ENVELOPE_OK, "random bytes");
    }

    printf("%s\n", failures ? "envelope: FAILED" : "envelope: passed");
    return failures != 0;
}
