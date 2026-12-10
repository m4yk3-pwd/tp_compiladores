#ifndef UTILS_CODEGEN_H
#define UTILS_CODEGEN_H

/*
 * Target-code generation for the course's hypothetical machine (the "Aho"
 * simulator). Walks the quadruples produced by the intermediate-code phase and
 * emits assembly compatible with the simulator's instruction set.
 *
 * Register strategy (naive, memory-resident model):
 *   - Every variable and temporary lives in a named memory cell. Locals and
 *     parameters are qualified by function (calcularFat_n), globals are not.
 *   - Each quadruple loads its operands into scratch registers, computes, and
 *     stores the result back to memory, so no value is assumed to survive
 *     across quadruples (no register-allocation problem for straight-line code).
 *   - R0 holds function return values, R1-R3 pass arguments, R7 is the
 *     save/restore scratch register, R4-R6 are extra scratch for comparisons.
 *
 * Calling convention:
 *   - Program entry is "CALL main" followed by "HALT"; every function body ends
 *     in RET. CALL pushes the return address, RET pops it.
 *   - Before a call, the private cells live afterwards (data-flow liveness over
 *     the function's control-flow graph) are pushed on the
 *     stack and popped back after it, which keeps recursion correct even though
 *     memory cells are global.
 */

/* Generates the target assembly from the global quadruple array.
 * - out_path: file to write the assembly to (NULL skips the file).
 * - echo:     when nonzero, also prints the assembly to stdout. */
void generate_target_code(const char *out_path, int echo);

#endif /* UTILS_CODEGEN_H */
