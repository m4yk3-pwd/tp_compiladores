# Compilador — Trabalho Prático de Compiladores (Parte II)

Compilador completo para a linguagem definida pelo grupo: análise léxica
(Flex), sintática (Bison), semântica, geração de **código intermediário**
(quádruplas) e geração de **código-alvo (Assembly)** para o simulador da máquina
hipotética do Aho usado na disciplina.

```
Linguagem de origem → Código intermediário (quádruplas) → Código-alvo (Assembly) → Simulador
```

## Como compilar e executar

Pré-requisitos: `gcc`, `flex` e `bison` (Linux) ou `win_flex`/`win_bison` (Windows).

```bash
# Linux
make compileLinux          # gera o executável ./compilador

# Executar sobre um programa-fonte
./compilador programas/1_expressao_aritmetica.txt
```

Ao reconhecer o programa com sucesso, o compilador:

1. imprime a **tabela de símbolos**, as **quádruplas** e o **código intermediário**;
2. imprime o **código-alvo (Assembly)**; e
3. grava o Assembly em um arquivo `<entrada>.asm` ao lado do fonte
   (ex.: `programas/1_expressao_aritmetica.txt` → `programas/1_expressao_aritmetica.asm`).

Para guardar também o código intermediário em arquivo, basta redirecionar a saída:

```bash
./compilador programas/3_fatorial_iterativo.txt > programas/3_fatorial_iterativo.out
```

Em caso de erro léxico, sintático ou semântico, o compilador **não** gera
código-alvo e reporta a quantidade e a posição (linha/coluna) dos erros.

## Execução no simulador

1. Abra o simulador, cole o conteúdo do arquivo `.asm` no editor.
2. Como os programas de exemplo **atribuem as entradas no próprio código**
   (ex.: `n = 5;`), **não é preciso preencher a "Memória inicial"**.
3. Clique em **Preparar código** e depois em **Executar**.
4. O resultado fica na memória, na variável indicada na tabela de cada problema.

Para testar outros valores de entrada, basta alterar o literal atribuído no
programa-fonte (ex.: trocar `n = 5;` por `n = 4;`) e recompilar, ou remover a
atribuição e definir a variável pela área "Memória inicial" do simulador.

---

## Convenções léxicas da linguagem

As expressões regulares do Flex distinguem os identificadores pela forma:

| Categoria | Expressão regular | Exemplo |
|-----------|-------------------|---------|
| Variável **global** | `[A-Z][A-Z0-9_]*` (só maiúsculas) | `CONTADOR`, `TAXA_JUROS` |
| Variável **local**  | `[a-z][a-z0-9_]*` (só minúsculas) | `a`, `resultado`, `fat` |
| **Função**          | `[a-z]+(ar\|er\|ir\|or)[A-Z][A-Za-z0-9]*` (verbo + Termo) | `calcularFatorial`, `somarDois` |

Palavras reservadas: `int float string void if else while for return main switch
case default break`. Literais: inteiros (`123`), reais (`1.5`), strings
(`"texto"`). Comentários: `//` de linha e `/* ... */` de bloco.

---

## Estratégia de geração de código-alvo

A tradução das quádruplas está implementada em
`sintatico/utils/codigo_alvo/codegen.c`.

### Uso dos registradores (modelo "ingênuo", residente em memória)

Toda variável e todo temporário residem em uma **célula de memória** nomeada.
Cada quádrupla:

1. carrega seus operandos em registradores de rascunho (`LD`),
2. executa a operação, e
3. grava o resultado de volta na memória (`ST`).

Nenhum valor é assumido como "vivo" em registrador entre quádruplas, o que torna
a tradução correta sem exigir alocação ótima de registradores. Papel dos oito
registradores:

| Registrador | Uso |
|-------------|-----|
| `R0`        | valor de retorno de função |
| `R1`–`R3`   | operandos carregados / argumentos de chamada |
| `R4`–`R6`   | rascunho auxiliar (inversão de comparações, normalização booleana) |
| `R7`        | salvar/restaurar valores na pilha em torno de chamadas |

Os temporários `_tempN` do código intermediário são renomeados para `TempN`
(maiúscula + minúsculas) — uma forma que a linguagem-fonte **nunca** produz
(locais são só-minúsculas, globais só-maiúsculas), garantindo que não há colisão
com variáveis do usuário.

### Tradução de cada tipo de quádrupla

| Quádrupla | Código-alvo |
|-----------|-------------|
| `t = a + b` (`- * / %`) | `LD R1,a` · `LD R2,b` · `ADD R3,R1,R2` · `ST t,R3` |
| `t = a < b` | `SLT R3,R1,R2` |
| `t = a > b` | `SLT R3,R2,R1` |
| `t = a <= b` | `SLT R3,R2,R1` · `1 - R3` (via `SUB`) |
| `t = a >= b` | `SLT R3,R1,R2` · `1 - R3` |
| `t = a == b` | `SEQ R3,R1,R2` |
| `t = a != b` | `SEQ R3,R1,R2` · `1 - R3` |
| `t = -a` | `LD R2,#0` · `SUB R3,R2,R1` |
| `t = !a` | `LD R2,#0` · `SEQ R3,R1,R2` |
| `x = y` (cópia) | `LD R1,y` · `ST x,R1` |
| `label L` | `L:` |
| `goto L` | `BR L` |
| `ifFalse c goto L` | `LD R1,c` · `BEQZ R1, L` |
| `if a != b goto L` | `SEQ R3,R1,R2` · `BEQZ R3, L` |

Operandos imediatos são reconhecidos e emitidos com `#` (ex.: `LD R1, #5`).

### Convenção de chamadas e uso da pilha (recursão)

- A entrada do programa é `CALL main` seguido de `HALT`; **toda função termina
  em `RET`**. `CALL` empilha o endereço de retorno e `RET` o recupera.
- **Argumentos** são passados em `R1`–`R3`; a função, ao entrar, guarda cada
  parâmetro da convenção (`R1`, `R2`, …) em sua célula de memória (`ST n, R1`).
- O **valor de retorno** sai em `R0`.
- Como as células de memória são globais, antes de cada chamada os valores que
  ainda serão usados **depois** dela (vivos através da chamada) são empilhados
  com `PUSH` e recuperados com `POP` logo após o retorno. Uma análise de
  vivacidade simples (um valor é preservado apenas se for **lido após a chamada
  antes de ser reescrito**) evita salvar valores desnecessários.

Isso é o que mantém o **fatorial recursivo** correto: cada nível da recursão
empilha seu próprio `n` antes de chamar `calcularFatorial(n-1)` e o restaura
depois, preservando o valor para o produto `n * fat(n-1)`.

---

## Programas obrigatórios e casos de teste

Os fontes estão em `programas/` e o Assembly correspondente em `programas/*.asm`.

### 1. Expressão aritmética — `resultado = (a + b) * c - d`
Arquivo: `programas/1_expressao_aritmetica.txt` · resultado em `resultado`.

| a | b | c | d | Esperado |
|---|---|---|---|----------|
| 2 | 3 | 4 | 5 | **15** |
| 0 | 0 | 0 | 0 | 0 (fronteira) |
| 10 | 5 | 2 | 30 | 0 |

### 2. Maior de três números
Arquivo: `programas/2_maior_de_tres.txt` · resultado em `maior`.

| a | b | c | Esperado |
|---|---|---|----------|
| 7 | 12 | 5 | **12** |
| 9 | 9 | 9 | 9 (todos iguais) |
| 4 | 4 | 8 | 8 (dois iguais) |

### 3. Fatorial iterativo (while)
Arquivo: `programas/3_fatorial_iterativo.txt` · resultado em `fat`.

| n | Esperado |
|---|----------|
| 5 | **120** |
| 0 | 1 (fronteira — laço não executa) |
| 1 | 1 (fronteira) |

### Extra. Fatorial recursivo (`CALL`/`RET`/`PUSH`/`POP`)
Arquivo: `programas/4_fatorial_recursivo.txt` · resultado em `r`.

| n | Esperado |
|---|----------|
| 0 | 1 |
| 1 | 1 |
| 4 | 24 |
| 5 | **120** |

---

## Exemplo de fluxo completo (Problema 1)

**Fonte:**
```c
int main() {
    int a; int b; int c; int d; int resultado;
    a = 2; b = 3; c = 4; d = 5;
    resultado = (a + b) * c - d;
}
```
**Código intermediário:**
```
main:
    a = 2
    b = 3
    c = 4
    d = 5
    _temp0 = a + b
    _temp1 = _temp0 * c
    _temp2 = _temp1 - d
    resultado = _temp2
end main
```
**Código-alvo (trecho):**
```asm
    CALL main
    HALT
main:
    LD R1, #2
    ST a, R1
    ...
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
```
Execução no simulador: `resultado = 15`.

---

## Tratamento de erros

O compilador reporta erros léxicos, sintáticos e semânticos com linha e coluna e
**não gera** código-alvo quando há qualquer erro. Exemplos em
`testes/testeInvalidos/`:

```
$ ./compilador testes/testeInvalidos/1.txt
Erro semantico (linha 5, coluna 19): tipo incompativel na inicializacao de
'result': esperado 'string', recebido 'int'
Foram encontrados 0 erro(s) lexico(s), 0 erro(s) sintatico(s) e 1 erro(s) semantico(s).
```

---

## Limitações conhecidas

- **Máquina inteira:** o simulador opera com inteiros de 32 bits. O tipo `float`
  é aceito pelo front-end, mas o código-alvo trata valores como inteiros
  (literais reais são truncados). Os problemas exigidos são todos inteiros.
- **`string`** é suportada no front-end, mas não há representação no código-alvo
  (o simulador é numérico); comparações/`switch` sobre strings não geram alvo.
- **Argumentos de função:** a convenção usa `R1`–`R3`, portanto até **3
  argumentos** por função.
- **Alocação de registradores** é intencionalmente não-ótima (modelo residente
  em memória), conforme permitido pelo enunciado.
- A preservação de valores vivos na pilha usa uma análise de vivacidade linear,
  suficiente para as construções da linguagem e os problemas exigidos.
