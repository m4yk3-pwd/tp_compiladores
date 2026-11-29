; ============================================================
; Codigo-alvo gerado automaticamente pelo compilador.
; Maquina hipotetica (simulador do Aho) - inteiros de 32 bits.
; Convencao: R0 = retorno, R1-R3 = argumentos, R7 = auxiliar.
; Temporarios em memoria nomeados TempN.
; ============================================================
    CALL main
    HALT

main:
    LD R1, #5
    ST n, R1
    LD R1, #1
    ST fat, R1
    LD R1, #1
    ST i, R1
L0:
    LD R1, i
    LD R2, n
    SLT R3, R2, R1
    LD R4, #1
    SUB R3, R4, R3
    ST Temp0, R3
    LD R1, Temp0
    BEQZ R1, L1
    LD R1, fat
    LD R2, i
    MUL R3, R1, R2
    ST Temp1, R3
    LD R1, Temp1
    ST fat, R1
    LD R1, i
    LD R2, #1
    ADD R3, R1, R2
    ST Temp2, R3
    LD R1, Temp2
    ST i, R1
    BR L0
L1:
    RET
