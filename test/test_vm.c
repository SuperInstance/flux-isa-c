#include "flux.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static int tests_passed = 0;
static int tests_failed = 0;

#define ASSERT(cond, msg) do { \
    if (!(cond)) { \
        printf("  FAIL: %s (line %d)\n", msg, __LINE__); \
        tests_failed++; \
        return; \
    } \
} while(0)

#define TEST(name) static void name(void)
/* A test counts as passed only if it added no failure. An argument selects one test. */
static const char *only = NULL;
#define RUN(name) do { \
    if (!only || strcmp(only, #name) == 0) { \
        int failed_before = tests_failed; \
        printf("  %-40s", #name); fflush(stdout); name(); \
        if (tests_failed == failed_before) { tests_passed++; printf("PASS\n"); } \
    } \
} while(0)

static flux_instruction_t make_inst(flux_opcode_t op, const char *label,
                                     int opc, double o0, double o1, double o2, double o3) {
    flux_instruction_t i;
    memset(&i, 0, sizeof(i));
    i.opcode = op;
    i.operand_count = opc;
    i.operands[0] = o0;
    i.operands[1] = o1;
    i.operands[2] = o2;
    i.operands[3] = o3;
    if (label) strncpy(i.label, label, FLUX_LABEL_SIZE - 1);
    return i;
}

/* ─────────────────────────────────────────────────────────────────── */

TEST(test_add_sub_mul) {
    flux_bytecode_t bc;
    flux_bytecode_init(&bc, 16);
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=2, .operands={10.0, 20.0}});
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_ADD});
    /* stack: [30] */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=1, .operands={5.0}});
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_SUB});
    /* stack: [25] */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=1, .operands={4.0}});
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_MUL});
    /* stack: [100] */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_SNAP});
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_HALT});

    flux_vm_t vm;
    flux_vm_init(&vm, 0);
    flux_result_t result;
    int rc = flux_vm_execute(&vm, &bc, &result);
    ASSERT(rc == 0, "execute should succeed");
    ASSERT(result.output_count == 1, "should have 1 output");
    ASSERT(fabs(result.outputs[0] - 100.0) < 1e-9, "output should be 100");

    free(result.trace);
    flux_vm_destroy(&vm);
    flux_bytecode_free(&bc);
}

TEST(test_division_by_zero) {
    flux_bytecode_t bc;
    flux_bytecode_init(&bc, 16);
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=2, .operands={10.0, 0.0}});
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_DIV});

    flux_vm_t vm;
    flux_vm_init(&vm, 0);
    flux_result_t result;
    int rc = flux_vm_execute(&vm, &bc, &result);
    ASSERT(rc == -2, "should return -2 for division by zero");

    flux_vm_destroy(&vm);
    flux_bytecode_free(&bc);
}

TEST(test_constraint_assert_pass) {
    flux_bytecode_t bc;
    flux_bytecode_init(&bc, 16);
    /* Push 1.0 and assert it's truthy */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=1, .operands={1.0}});
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_ASSERT});
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_HALT});

    flux_vm_t vm;
    flux_vm_init(&vm, 0);
    flux_result_t result;
    int rc = flux_vm_execute(&vm, &bc, &result);
    ASSERT(rc == 0, "execute should succeed");
    ASSERT(result.constraints_satisfied == 1, "constraints should be satisfied");

    free(result.trace);
    flux_vm_destroy(&vm);
    flux_bytecode_free(&bc);
}

TEST(test_constraint_assert_fail) {
    flux_bytecode_t bc;
    flux_bytecode_init(&bc, 16);
    /* Push 0.0 and assert it's truthy → should fail */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=1, .operands={0.0}});
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_ASSERT});
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_HALT});

    flux_vm_t vm;
    flux_vm_init(&vm, 0);
    flux_result_t result;
    int rc = flux_vm_execute(&vm, &bc, &result);
    ASSERT(rc == 0, "execute should succeed (assert fail doesn't halt)");
    ASSERT(result.constraints_satisfied == 0, "constraints should NOT be satisfied");

    free(result.trace);
    flux_vm_destroy(&vm);
    flux_bytecode_free(&bc);
}

TEST(test_validate_bounds) {
    flux_bytecode_t bc;
    flux_bytecode_init(&bc, 16);
    /* Push 5.0 and validate it's in [0, 10] */
    flux_instruction_t v = make_inst(FLUX_VALIDATE, NULL, 2, 0.0, 10.0, 0.0, 0.0);
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=1, .operands={5.0}});
    flux_bytecode_push(&bc, &v);
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_HALT});

    flux_vm_t vm;
    flux_vm_init(&vm, 0);
    flux_result_t result;
    int rc = flux_vm_execute(&vm, &bc, &result);
    ASSERT(rc == 0, "execute should succeed");
    ASSERT(result.constraints_satisfied == 1, "5 in [0,10] should pass");

    free(result.trace);
    flux_vm_destroy(&vm);
    flux_bytecode_free(&bc);
}

TEST(test_snap_quantize) {
    flux_bytecode_t bc;
    flux_bytecode_init(&bc, 16);
    /* Push 3.7, quantize to step 0.5 → should be 3.5, snap it */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=1, .operands={3.7}});
    flux_instruction_t q = make_inst(FLUX_QUANTIZE, NULL, 1, 0.5, 0.0, 0.0, 0.0);
    flux_bytecode_push(&bc, &q);
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_SNAP});
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_HALT});

    flux_vm_t vm;
    flux_vm_init(&vm, 0);
    flux_result_t result;
    int rc = flux_vm_execute(&vm, &bc, &result);
    ASSERT(rc == 0, "execute should succeed");
    ASSERT(result.output_count == 1, "should have 1 output");
    ASSERT(fabs(result.outputs[0] - 3.5) < 1e-9, "quantized 3.7 with step 0.5 should be 3.5");

    free(result.trace);
    flux_vm_destroy(&vm);
    flux_bytecode_free(&bc);
}

TEST(test_branch_conditional) {
    flux_bytecode_t bc;
    flux_bytecode_init(&bc, 16);
    /* Push 1 (true), branch to index 5 (the PUSH 42), else push 0 and halt */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=1, .operands={1.0}});   /* 0 */
    flux_instruction_t br = make_inst(FLUX_BRANCH, NULL, 1, 5.0, 0.0, 0.0, 0.0);
    flux_bytecode_push(&bc, &br);                                                                           /* 1 */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=1, .operands={0.0}});   /* 2 */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_SNAP});                                      /* 3 */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_HALT});                                      /* 4 */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=1, .operands={42.0}});  /* 5 */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_SNAP});                                      /* 6 */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_HALT});                                      /* 7 */

    flux_vm_t vm;
    flux_vm_init(&vm, 0);
    flux_result_t result;
    int rc = flux_vm_execute(&vm, &bc, &result);
    ASSERT(rc == 0, "execute should succeed");
    ASSERT(result.output_count == 1, "should have 1 output");
    ASSERT(fabs(result.outputs[0] - 42.0) < 1e-9, "branch should have gone to PUSH 42");

    free(result.trace);
    flux_vm_destroy(&vm);
    flux_bytecode_free(&bc);
}

TEST(test_call_return) {
    flux_bytecode_t bc;
    flux_bytecode_init(&bc, 32);
    /* Main: push 3, call func at index 3, snap, halt */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=1, .operands={3.0}});   /* 0 */
    flux_instruction_t call = make_inst(FLUX_CALL, NULL, 1, 3.0, 0.0, 0.0, 0.0);
    flux_bytecode_push(&bc, &call);                                                                           /* 1 */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_SNAP});                                       /* 2 */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_HALT});                                       /* 3 — actually unused, func starts at 3 */

    /* Func: push 2, add (3+2=5), return */
    /* But wait — we call index 3, and index 3 is HALT. Let me fix the layout. */

    /* Redo the layout */
    flux_bytecode_reset(&bc);

    /* 0: PUSH 3 */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=1, .operands={3.0}});
    /* 1: CALL 4 */
    flux_instruction_t call2 = make_inst(FLUX_CALL, NULL, 1, 4.0, 0.0, 0.0, 0.0);
    flux_bytecode_push(&bc, &call2);
    /* 2: SNAP */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_SNAP});
    /* 3: HALT */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_HALT});
    /* 4: PUSH 2 (func entry) */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=1, .operands={2.0}});
    /* 5: ADD (3 + 2 = 5) */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_ADD});
    /* 6: RETURN */
    flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_RETURN});

    flux_vm_t vm;
    flux_vm_init(&vm, 0);
    flux_result_t result;
    int rc = flux_vm_execute(&vm, &bc, &result);
    ASSERT(rc == 0, "execute should succeed");
    ASSERT(result.output_count == 1, "should have 1 output");
    ASSERT(fabs(result.outputs[0] - 5.0) < 1e-9, "call should add 2 to 3 giving 5");

    free(result.trace);
    flux_vm_destroy(&vm);
    flux_bytecode_free(&bc);
}

TEST(test_encode_decode_roundtrip) {
    flux_bytecode_t bc;
    flux_bytecode_init(&bc, 16);
    flux_instruction_t i1 = make_inst(FLUX_PUSH, "start", 2, 1.0, 2.0, 0.0, 0.0);
    flux_instruction_t i2 = make_inst(FLUX_ADD, "", 0, 0, 0, 0, 0);
    flux_instruction_t i3 = make_inst(FLUX_SNAP, "result", 0, 0, 0, 0, 0);
    flux_instruction_t i4 = make_inst(FLUX_HALT, "", 0, 0, 0, 0, 0);
    flux_bytecode_push(&bc, &i1);
    flux_bytecode_push(&bc, &i2);
    flux_bytecode_push(&bc, &i3);
    flux_bytecode_push(&bc, &i4);

    uint8_t *buf = NULL;
    size_t len = flux_bytecode_encode(&bc, &buf);
    ASSERT(buf != NULL, "encode should produce a buffer");
    ASSERT(len > 0, "encoded length should be > 0");

    flux_bytecode_t bc2;
    int rc = flux_bytecode_decode(buf, len, &bc2);
    ASSERT(rc == 0, "decode should succeed");
    ASSERT(bc2.instruction_count == 4, "should have 4 instructions");
    ASSERT(bc2.instructions[0].opcode == FLUX_PUSH, "inst 0 should be PUSH");
    ASSERT(bc2.instructions[0].operand_count == 2, "inst 0 should have 2 operands");
    ASSERT(fabs(bc2.instructions[0].operands[0] - 1.0) < 1e-9, "operand 0 should be 1.0");
    ASSERT(fabs(bc2.instructions[0].operands[1] - 2.0) < 1e-9, "operand 1 should be 2.0");
    ASSERT(strcmp(bc2.instructions[0].label, "start") == 0, "label should be 'start'");
    ASSERT(bc2.instructions[1].opcode == FLUX_ADD, "inst 1 should be ADD");
    ASSERT(bc2.instructions[2].opcode == FLUX_SNAP, "inst 2 should be SNAP");
    ASSERT(strcmp(bc2.instructions[2].label, "result") == 0, "inst 2 label should be 'result'");
    ASSERT(bc2.instructions[3].opcode == FLUX_HALT, "inst 3 should be HALT");

    /* Execute the decoded bytecode */
    flux_vm_t vm;
    flux_vm_init(&vm, 0);
    flux_result_t result;
    rc = flux_vm_execute(&vm, &bc2, &result);
    ASSERT(rc == 0, "execute decoded bytecode should succeed");
    ASSERT(result.output_count == 1, "should have 1 output");
    ASSERT(fabs(result.outputs[0] - 3.0) < 1e-9, "1+2 should be 3");

    free(result.trace);
    flux_vm_destroy(&vm);
    flux_bytecode_free(&bc2);
    flux_bytecode_free(&bc);
    free(buf);
}

TEST(test_disassemble) {
    flux_bytecode_t bc;
    flux_bytecode_init(&bc, 16);
    flux_instruction_t i1 = make_inst(FLUX_PUSH, "entry", 2, 42.0, 7.0, 0.0, 0.0);
    flux_instruction_t i2 = make_inst(FLUX_ADD, "", 0, 0, 0, 0, 0);
    flux_instruction_t i3 = make_inst(FLUX_HALT, "", 0, 0, 0, 0, 0);
    flux_bytecode_push(&bc, &i1);
    flux_bytecode_push(&bc, &i2);
    flux_bytecode_push(&bc, &i3);

    char *disasm = flux_disassemble_all(&bc);
    ASSERT(disasm != NULL, "disassemble should return non-null");
    ASSERT(strstr(disasm, "entry") != NULL, "should contain 'entry' label");
    ASSERT(strstr(disasm, "PUSH") != NULL, "should contain 'PUSH'");
    ASSERT(strstr(disasm, "ADD") != NULL, "should contain 'ADD'");
    ASSERT(strstr(disasm, "HALT") != NULL, "should contain 'HALT'");
    ASSERT(strstr(disasm, "42") != NULL, "should contain operand 42");

    printf("\n%s", disasm);
    free(disasm);
    flux_bytecode_free(&bc);
}

/* ── Malformed programs ───────────────────────────────────────────── */

/* Run a program of instructions and return the execute() code. */
static int run_program(const flux_instruction_t *insts, int n) {
    flux_bytecode_t bc = { .instruction_count = n, .capacity = n,
                           .instructions = (flux_instruction_t *)insts };
    flux_vm_t vm;
    flux_vm_init(&vm, 4);
    flux_result_t result;
    int rc = flux_vm_execute(&vm, &bc, &result);
    free(result.trace);
    flux_vm_destroy(&vm);
    return rc;
}

static int run_one(flux_opcode_t op, int count, double operand) {
    flux_instruction_t insts[2];
    insts[0] = make_inst(FLUX_PUSH, NULL, 1, 1.0, 0, 0, 0);
    insts[1] = make_inst(op, NULL, count, operand, 0, 0, 0);
    return run_program(insts, 2);
}

TEST(test_jump_target_out_of_range) {
    const double bad[] = { -5.0, -1.0, 3.0, 1e30, -1e30, NAN, INFINITY };
    const flux_opcode_t ops[] = { FLUX_JUMP, FLUX_BRANCH, FLUX_CALL };
    for (size_t o = 0; o < sizeof(ops) / sizeof(ops[0]); o++)
        for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
            ASSERT(run_one(ops[o], 1, bad[i]) == -1, "bad target is rejected");
    ASSERT(run_one(FLUX_JUMP, 1, 2.0) == 0, "jumping to the end stops the program");
}

TEST(test_register_index_not_a_number) {
    ASSERT(run_one(FLUX_LOAD, 1, NAN) == -1, "LOAD NaN is rejected");
    ASSERT(run_one(FLUX_STORE, 1, 1e30) == -1, "STORE 1e30 is rejected");
}

TEST(test_cast_of_huge_values) {
    const double values[] = { 1e30, -1e30, NAN, INFINITY, -2.7, -0.5 };
    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
        flux_instruction_t insts[2];
        insts[0] = make_inst(FLUX_PUSH, NULL, 1, values[i], 0, 0, 0);
        insts[1] = make_inst(FLUX_CAST, NULL, 0, 0, 0, 0, 0);
        ASSERT(run_program(insts, 2) == 0, "CAST runs");
    }
}

TEST(test_endless_loop_hits_step_limit) {
    flux_instruction_t loop = make_inst(FLUX_JUMP, NULL, 1, 0.0, 0, 0, 0);
    ASSERT(run_program(&loop, 1) == -6, "step limit returns -6");
}

TEST(test_operand_count_out_of_range) {
    ASSERT(run_one(FLUX_PUSH, 200, 1.0) == -1, "execute rejects 200 operands");
    ASSERT(run_one(FLUX_PUSH, -1, 1.0) == -1, "execute rejects -1 operands");

    flux_instruction_t bad = make_inst(FLUX_PUSH, NULL, 200, 1.0, 0, 0, 0);
    flux_bytecode_t bc = { .instruction_count = 1, .capacity = 1, .instructions = &bad };
    uint8_t *buf = NULL;
    ASSERT(flux_bytecode_encode(&bc, &buf) == 0 && buf == NULL, "encode rejects it");
    char *text = flux_disassemble_all(&bc);
    ASSERT(text != NULL, "disassembly stays inside the instruction");
    free(text);
}

TEST(test_disassemble_into_small_buffer) {
    flux_instruction_t inst = make_inst(FLUX_PUSH, "a-fairly-long-label", 4, 1, 2, 3, 4);
    for (size_t size = 1; size < 64; size++) {
        char *dst = (char *)malloc(size);
        flux_disassemble(&inst, dst, size);
        ASSERT(memchr(dst, '\0', size) != NULL, "output is terminated");
        free(dst);
    }
}

TEST(test_disassemble_unterminated_label) {
    flux_instruction_t *inst = (flux_instruction_t *)calloc(1, sizeof(*inst));
    inst->opcode = FLUX_NOP;
    memset(inst->label, 'x', FLUX_LABEL_SIZE);
    char line[256];
    flux_disassemble(inst, line, sizeof(line));
    ASSERT(strstr(line, "NOP") != NULL, "opcode name follows the label");
    ASSERT(strspn(line, "x") <= FLUX_LABEL_SIZE, "label stops at its field");
    free(inst);
}

static void put_header(uint8_t *buf, uint32_t count) {
    const uint8_t head[8] = { 0x58, 0x55, 0x4C, 0x46, 1, 0, 0, 0 };
    memcpy(buf, head, 8);
    for (int i = 0; i < 4; i++) buf[8 + i] = (uint8_t)(count >> (8 * i));
}

TEST(test_decode_rejects_impossible_count) {
    const uint32_t counts[] = { 1u, 1000000u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu };
    for (size_t i = 0; i < sizeof(counts) / sizeof(counts[0]); i++) {
        uint8_t buf[12];
        put_header(buf, counts[i]);
        flux_bytecode_t bc;
        ASSERT(flux_bytecode_decode(buf, sizeof(buf), &bc) == -1, "count exceeds the data");
    }
}

TEST(test_failed_decode_leaves_empty_bytecode) {
    const uint8_t junk[4] = { 1, 2, 3, 4 };
    flux_bytecode_t bc;
    memset(&bc, 0xAA, sizeof(bc));
    ASSERT(flux_bytecode_decode(junk, sizeof(junk), &bc) == -2, "bad magic");
    ASSERT(bc.instructions == NULL && bc.instruction_count == 0, "nothing to free");
    flux_bytecode_free(&bc);
}

TEST(test_push_after_decoding_empty_program) {
    uint8_t buf[12];
    put_header(buf, 0);
    flux_bytecode_t bc;
    ASSERT(flux_bytecode_decode(buf, sizeof(buf), &bc) == 0, "empty program decodes");
    flux_instruction_t inst = make_inst(FLUX_HALT, NULL, 0, 0, 0, 0, 0);
    ASSERT(flux_bytecode_push(&bc, &inst) == 0, "push works");
    ASSERT(bc.instruction_count == 1, "one instruction");
    flux_bytecode_free(&bc);
    ASSERT(flux_bytecode_push(&bc, &inst) == 0, "push after free works");
    flux_bytecode_free(&bc);
}

/* A broken sensor gives "not a number". No constraint may call that met. */
TEST(test_not_a_number_meets_no_constraint) {
    flux_opcode_t ops[] = {FLUX_ASSERT, FLUX_CHECK, FLUX_VALIDATE, FLUX_REJECT};
    for (int i = 0; i < 4; i++) {
        flux_bytecode_t bc;
        flux_bytecode_init(&bc, 4);
        flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=1, .operands={NAN}});
        flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=ops[i], .operand_count=2, .operands={0.0, 10.0}});
        flux_vm_t vm;
        flux_vm_init(&vm, 0);
        flux_result_t result;
        ASSERT(flux_vm_execute(&vm, &bc, &result) == 0, "runs");
        ASSERT(result.constraints_satisfied == 0, "NaN is not satisfied");
        free(result.trace);
        flux_vm_destroy(&vm);
        flux_bytecode_free(&bc);
    }
}

TEST(test_push_on_a_full_stack_is_an_error) {
    flux_bytecode_t bc;
    flux_bytecode_init(&bc, 4);
    for (int i = 0; i <= FLUX_STACK_SIZE; i++)
        flux_bytecode_push(&bc, &(flux_instruction_t){.opcode=FLUX_PUSH, .operand_count=1, .operands={1.0}});
    flux_vm_t vm;
    flux_vm_init(&vm, 0);
    flux_result_t result;
    ASSERT(flux_vm_execute(&vm, &bc, &result) == -7, "a value that does not fit is not dropped in silence");
    free(result.trace);
    flux_vm_destroy(&vm);
    flux_bytecode_free(&bc);
}

/* ─────────────────────────────────────────────────────────────────── */

int main(int argc, char **argv) {
    if (argc > 1) only = argv[1];
    printf("FLUX ISA VM Tests\n");
    printf("=================\n");

    RUN(test_add_sub_mul);
    RUN(test_division_by_zero);
    RUN(test_constraint_assert_pass);
    RUN(test_constraint_assert_fail);
    RUN(test_validate_bounds);
    RUN(test_snap_quantize);
    RUN(test_branch_conditional);
    RUN(test_call_return);
    RUN(test_encode_decode_roundtrip);
    RUN(test_disassemble);
    RUN(test_jump_target_out_of_range);
    RUN(test_register_index_not_a_number);
    RUN(test_cast_of_huge_values);
    RUN(test_endless_loop_hits_step_limit);
    RUN(test_operand_count_out_of_range);
    RUN(test_disassemble_into_small_buffer);
    RUN(test_disassemble_unterminated_label);
    RUN(test_decode_rejects_impossible_count);
    RUN(test_failed_decode_leaves_empty_bytecode);
    RUN(test_push_after_decoding_empty_program);
    RUN(test_not_a_number_meets_no_constraint);
    RUN(test_push_on_a_full_stack_is_an_error);

    printf("\n=================\n");
    printf("Results: %d passed, %d failed\n", tests_passed, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
