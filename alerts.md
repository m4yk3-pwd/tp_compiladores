# alerts.md — Geração de Código-Alvo (Assembly)

Resumo e observações sobre a etapa de **geração de código-alvo** adicionada na
Parte II. O módulo fica em `sintatico/utils/codigo_alvo/codegen.{c,h}` e é
chamado pelo `driver.c` após as análises e o código intermediário.

---

## Como funciona (resumo)

O gerador percorre o vetor global de **quádruplas** (`quads` / `quad_count`,
definido em `codigo_intermediario/tac.c`) e, para cada uma, emite instruções do
simulador. A saída vai para o terminal e para um arquivo `<entrada>.asm`.

### Modelo de registradores (residente em memória)

Toda variável e todo temporário moram em uma **célula de memória** nomeada.
Cada quádrupla é traduzida em três passos:

1. **Carrega** os operandos em registradores (`LD`);
2. **Calcula** com uma instrução de 3 operandos; e
3. **Guarda** o resultado de volta na memória (`ST`).

Como nenhum valor é assumido como "vivo" em registrador entre quádruplas, a
tradução é correta sem precisar de alocação ótima de registradores (permitido
pelo enunciado).

| Registrador | Papel |
|-------------|-------|
| `R0` | valor de retorno de função |
| `R1`–`R3` | operandos carregados / argumentos de chamada |
| `R4`–`R6` | rascunho (inversão de comparações, normalização booleana) |
| `R7` | salvar/restaurar valores na pilha em torno de chamadas |

### Tradução das quádruplas

- **Aritmética** `t = a op b` → `LD R1,a` · `LD R2,b` · `ADD|SUB|MUL|DIV|MOD R3,R1,R2` · `ST t,R3`.
- **Relacionais** usam `SLT`/`SEQ`; `<=`, `>=` e `!=` são obtidos invertendo o
  resultado (`1 - R3`).
- **Desvios**: `goto` → `BR`; `ifFalse c goto L` → `LD R1,c` · `BEQZ R1, L`;
  `label L` → `L:`.
- **Atribuição/cópia** `x = y` → `LD R1,y` · `ST x,R1`.
- **Imediatos** são detectados e emitidos com `#` (ex.: `LD R1, #5`).

### Entrada do programa e funções

- O programa começa com `CALL main` seguido de `HALT`; **toda função termina em
  `RET`**. Assim `main` sempre roda, independentemente da ordem de declaração.
- **Argumentos** entram em `R1`–`R3`; ao entrar, a função grava cada parâmetro
  em sua célula (`ST n, R1`). O **retorno** sai em `R0`.

### Recursão (fatorial recursivo)

Como as células de memória são globais, antes de cada chamada os valores que
ainda serão usados **depois** dela são empilhados (`PUSH`) e recuperados (`POP`)
após o retorno. Uma análise de vivacidade simples decide o que salvar: um valor
só é preservado se for **lido após a chamada antes de ser reescrito**. É isso que
mantém o fatorial recursivo correto — cada nível empilha seu próprio `n` antes de
`calcularFatorial(n-1)` e o restaura para o produto `n * fat(n-1)`.

---

## Observações e decisões de projeto

- **Nomes de temporários:** `_tempN` do código intermediário vira `TempN`
  (maiúscula + minúsculas). Essa forma **não pode ser gerada pela linguagem**
  (locais são só-minúsculas, globais só-maiúsculas), então nunca colide com uma
  variável do usuário, e é um identificador válido para o simulador.

- **Não é preciso preencher a "Memória inicial":** os programas de exemplo
  atribuem as entradas no próprio código (`n = 5;`), e todo `LD` lê uma célula
  que já foi escrita por um `ST` antes. Para testar outros valores, troque o
  literal e recompile, ou remova a atribuição e defina a variável pela área
  "Memória inicial" do simulador.

- **Bug corrigido durante a implementação:** a primeira versão salvava na pilha
  todo valor lido após a chamada, incluindo um temporário que só é **escrito
  depois** da chamada — isso gerava um `LD` de célula ainda não inicializada. A
  análise passou a salvar apenas o que está realmente vivo (lido antes de ser
  reescrito).

- **Validação:** a semântica do Assembly foi conferida manualmente
  (15, 12, 120 e o recursivo 120, com a pilha preservando `n`). **O simulador do
  Moodle não foi executado neste ambiente** — recomenda-se colar os `.asm` no
  simulador e confirmar.

---

## Alertas / limitações

- **Máquina inteira (32 bits):** `float` é aceito no front-end, mas o alvo trata
  tudo como inteiro (literais reais são truncados). Os problemas exigidos são
  todos inteiros.
- **`string`** não tem representação no alvo (o simulador é numérico);
  comparações e `switch` sobre strings não produzem código-alvo útil.
- **Argumentos:** a convenção usa `R1`–`R3`, logo até **3 argumentos** por
  função (emite um comentário de aviso se exceder).
- **Imediato negativo** (`#-1`) pode surgir de `-literal`; não aparece nos 4
  programas exigidos, mas é gerado — vale confirmar que o simulador aceita.
- **Alocação de registradores** é intencionalmente não-ótima (modelo residente
  em memória).
