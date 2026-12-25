/* The envelope around a program that says which FLUX version it is for.
   The five versions use the same opcode numbers for different things.
   Specification:
   https://github.com/SuperInstance/flux-isa/blob/main/docs/ENVELOPE.md

   0  89 46 4C 58
   4  envelope version: 1
   5  dialect
   6  two zero bytes
   8  payload length, little-endian
   12 CRC-32 of bytes 4 to 11 and the payload, little-endian
   16 payload: what flux_bytecode_encode gives

   The CRC finds accidents, not attackers. */
#include "flux.h"
#include <stdlib.h>
#include <string.h>

static const uint8_t MAGIC[4] = { 0x89, 0x46, 0x4C, 0x58 };

/* The zlib CRC-32. Start with 0xFFFFFFFF and invert the last result. */
static uint32_t crc32_add(uint32_t crc, const uint8_t *p, size_t n) {
    while (n--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return crc;
}

static uint32_t envelope_crc(const uint8_t *envelope, size_t payload_len) {
    uint32_t crc = crc32_add(0xFFFFFFFFu, envelope + 4, 8);
    return ~crc32_add(crc, envelope + FLUX_ENVELOPE_HEADER, payload_len);
}

static void put_u32(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static uint32_t get_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

const char *flux_dialect_name(uint8_t dialect) {
    static const char *const names[] = { "python", "std", "edge", "c", "mini" };
    return dialect >= 1 && dialect <= 5 ? names[dialect - 1] : "unknown";
}

const char *flux_envelope_strerror(int code) {
    switch (code) {
    case FLUX_ENVELOPE_OK:            return "no error";
    case FLUX_ENVELOPE_BAD_ARGUMENT:  return "null argument";
    case FLUX_ENVELOPE_BAD_MAGIC:     return "not a FLUX envelope";
    case FLUX_ENVELOPE_BAD_VERSION:   return "unsupported envelope version";
    case FLUX_ENVELOPE_NOT_ZERO:      return "bytes 6 and 7 of the envelope are not zero";
    case FLUX_ENVELOPE_WRONG_DIALECT: return "program is for another FLUX version";
    case FLUX_ENVELOPE_BAD_LENGTH:    return "wrong length";
    case FLUX_ENVELOPE_BAD_CRC:       return "CRC does not match: the program is damaged";
    case FLUX_ENVELOPE_BAD_PAYLOAD:   return "bad program in a sound envelope";
    default:                          return "unknown error";
    }
}

size_t flux_envelope_seal(const flux_bytecode_t *bc, uint8_t **out_buf) {
    if (!bc || !out_buf) return 0;

    uint8_t *payload = NULL;
    size_t len = flux_bytecode_encode(bc, &payload);
    if (len == 0 || len > UINT32_MAX || len > SIZE_MAX - FLUX_ENVELOPE_HEADER) {
        free(payload);
        return 0;
    }
    uint8_t *buf = (uint8_t *)malloc(FLUX_ENVELOPE_HEADER + len);
    if (buf) {
        memcpy(buf, MAGIC, 4);
        buf[4] = FLUX_ENVELOPE_VERSION;
        buf[5] = FLUX_DIALECT;
        buf[6] = buf[7] = 0;
        put_u32(buf + 8, (uint32_t)len);
        memcpy(buf + FLUX_ENVELOPE_HEADER, payload, len);
        put_u32(buf + 12, envelope_crc(buf, len));
        *out_buf = buf;
    }
    free(payload);
    return buf ? FLUX_ENVELOPE_HEADER + len : 0;
}

int flux_envelope_open(const uint8_t *buf, size_t len, flux_bytecode_t *bc,
                       uint8_t *dialect) {
    if (dialect) *dialect = 0;
    if (!bc) return FLUX_ENVELOPE_BAD_ARGUMENT;
    /* Leave *bc safe to free whatever happens below. */
    bc->instructions = NULL;
    bc->instruction_count = 0;
    bc->capacity = 0;
    if (!buf) return FLUX_ENVELOPE_BAD_ARGUMENT;

    if (len < FLUX_ENVELOPE_HEADER) return FLUX_ENVELOPE_BAD_LENGTH;
    if (memcmp(buf, MAGIC, 4) != 0) return FLUX_ENVELOPE_BAD_MAGIC;
    if (buf[4] != FLUX_ENVELOPE_VERSION) return FLUX_ENVELOPE_BAD_VERSION;
    if (buf[6] != 0 || buf[7] != 0) return FLUX_ENVELOPE_NOT_ZERO;
    if (dialect) *dialect = buf[5];
    if (buf[5] != FLUX_DIALECT) return FLUX_ENVELOPE_WRONG_DIALECT;

    size_t payload_len = len - FLUX_ENVELOPE_HEADER;
    if (get_u32(buf + 8) != payload_len) return FLUX_ENVELOPE_BAD_LENGTH;
    if (get_u32(buf + 12) != envelope_crc(buf, payload_len)) return FLUX_ENVELOPE_BAD_CRC;

    if (flux_bytecode_decode(buf + FLUX_ENVELOPE_HEADER, payload_len, bc))
        return FLUX_ENVELOPE_BAD_PAYLOAD;

    /* The decoder ignores bytes after the last instruction. They are not part
       of any program, so refuse them here. */
    size_t used = 12;
    for (int i = 0; i < bc->instruction_count; i++)
        used += 4 + (size_t)bc->instructions[i].operand_count * 8 + FLUX_LABEL_SIZE;
    if (used != payload_len) {
        flux_bytecode_free(bc);
        return FLUX_ENVELOPE_BAD_PAYLOAD;
    }
    return FLUX_ENVELOPE_OK;
}
