; ============================================================
; Codigo-alvo gerado automaticamente pelo compilador.
; Maquina hipotetica (simulador do Aho) - inteiros de 32 bits.
; Convencao: R0 = retorno, R1-R3 = argumentos, R7 = auxiliar.
; Temporarios em memoria nomeados TempN.
; ============================================================
    CALL main
    HALT

main:
    LD R1, #2
    ST a, R1
    LD R1, #3
    ST b, R1
    LD R1, #4
    ST c, R1
    LD R1, #5
    ST d, R1
    LD R1, a
    LD R2, b
    ADD R3, R1, R2
    ST Temp0, R3
    LD R1, Temp0
    LD R2, c
    MUL R3, R1, R2
    ST Temp1, R3
    LD R1, Temp1
    LD R2, d
    SUB R3, R1, R2
    ST Temp2, R3
    LD R1, Temp2
    ST resultado, R1
    RET
