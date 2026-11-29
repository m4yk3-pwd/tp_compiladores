; ============================================================
; Codigo-alvo gerado automaticamente pelo compilador.
; Maquina hipotetica (simulador do Aho) - inteiros de 32 bits.
; Convencao: R0 = retorno, R1-R3 = argumentos, R7 = auxiliar.
; Temporarios em memoria nomeados TempN.
; ============================================================
    CALL main
    HALT

main:
    LD R1, #7
    ST a, R1
    LD R1, #12
    ST b, R1
    LD R1, #5
    ST c, R1
    LD R1, a
    ST maior, R1
    LD R1, b
    LD R2, maior
    SLT R3, R2, R1
    ST Temp0, R3
    LD R1, Temp0
    BEQZ R1, L0
    LD R1, b
    ST maior, R1
L0:
    LD R1, c
    LD R2, maior
    SLT R3, R2, R1
    ST Temp1, R3
    LD R1, Temp1
    BEQZ R1, L1
    LD R1, c
    ST maior, R1
L1:
    RET
