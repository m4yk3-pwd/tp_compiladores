; ============================================================
; Codigo-alvo gerado automaticamente pelo compilador.
; Maquina hipotetica (simulador do Aho) - inteiros de 32 bits.
; Convencao: R0 = retorno, R1-R3 = argumentos, R7 = auxiliar.
; Temporarios em memoria nomeados TempN.
; ============================================================
    CALL main
    HALT

calcularFatorial:
    ST n, R1
    LD R1, n
    LD R2, #1
    SLT R3, R2, R1
    LD R4, #1
    SUB R3, R4, R3
    ST Temp0, R3
    LD R1, Temp0
    BEQZ R1, L0
    LD R0, #1
    RET
L0:
    LD R1, n
    LD R2, #1
    SUB R3, R1, R2
    ST Temp1, R3
    LD R7, n
    PUSH R7
    LD R1, Temp1
    CALL calcularFatorial
    ST Temp2, R0
    POP R7
    ST n, R7
    LD R1, n
    LD R2, Temp2
    MUL R3, R1, R2
    ST Temp3, R3
    LD R0, Temp3
    RET
    RET

main:
    LD R1, #5
    CALL calcularFatorial
    ST Temp4, R0
    LD R1, Temp4
    ST r, R1
    RET
