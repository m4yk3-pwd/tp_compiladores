; ============================================================
; Codigo-alvo gerado automaticamente pelo compilador.
; Maquina hipotetica (simulador do Aho) - inteiros de 32 bits.
; Convencao: R0 = retorno, R1-R3 = argumentos, R7 = auxiliar.
; Temporarios em memoria nomeados TempN.
; ============================================================
    CALL main
    HALT

somarNum:
    ST num1, R1
    ST num2, R2
    LD R1, num1
    LD R2, num2
    ADD R3, R1, R2
    ST Temp0, R3
    LD R0, Temp0
    RET
    RET

main:
    LD R1, #4
    ST NUM, R1
    LD R1, NUM
    LD R2, #4
    ADD R3, R1, R2
    ST Temp1, R3
    LD R1, Temp1
    ST soma, R1
    LD R1, NUM
    LD R2, #4
    CALL somarNum
    ST Temp2, R0
    LD R1, Temp2
    ST retorno_funcao, R1
    RET
