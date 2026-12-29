# Melody Code: visual novo e ideias (proposta, 28/12)

Telas: `melody-2-0-tela.png` (tela principal), `melody-2-0-fx.png` (aba FX, v2) e `melody-2-0-detalhes.png` (LINK, aba MIX · FX, conjunto de plugins). Fontes HTML em `fonte/`.
Nada disso está implementado ainda. É pra o Ed escolher o que entra.

## Visual (mesma base do Chord Code 2.0)

1. **Mesma grade do Chord 2.0**: editor à esquerda, inspetor de 360 px à direita, knobs embaixo, GERAR no canto, faixa de ajuda fixa no pé. Só a cor muda (turquesa → roxo).
2. **Topo igual**: Tom, Escala, Estilo, Clima como chips; ícones de Teclado MIDI e Histórico; pills LINK, SYNC, MIDI OUT e engrenagem.
3. **Transporte embaixo do roll**: play grande, stop, loop, posição, mini-mapa da melodia com cursor, duração e volume. Espaço = play/stop, como no Chord.
4. **Faixa de acordes em cima do roll**, com grau e cor por função (tônica turquesa, subdominante lilás, dominante rosa). Com LINK ligado, mostra os acordes que vêm do Chord Code.
5. **Notas fortes e passagens diferentes**: nota cheia = cai no acorde que está tocando; nota vazada = passagem da escala. Ajuda a entender por que a melodia "encaixa".
6. **Frases marcadas no roll** (Pergunta, Resposta...). Clicar numa frase seleciona e abre o inspetor.
7. **Faixa GRAVE** separada embaixo, com indicação "→ BASS" quando o grave vai pro Bass Code.
8. **Visão** Melodia | Acordes | Grave | Tudo e tamanho 2 | 4 | 8 no topo do editor (já existe, só muda de lugar).

## Inspetor da frase (no lugar do inspetor do acorde)

9. **Papel da frase**: Pergunta, Resposta, Gancho, Final (substitui o seletor Função de hoje, só que por frase).
9b. **Rota da frase editável** (v2): a linha do contorno tem um ponto por nota. Arrastar um ponto pra cima ou pra baixo move a nota no roll, sempre presa na escala, e nos tempos fortes puxa pra nota do acorde. A rota antiga fica tracejada até soltar. Atalhos de forma: Sobe, Desce, Arco, Vale, Reta (redesenham a rota mantendo o ritmo).
10. **Termina em**: Tônica, 3ª, 5ª ou Aberto. **Oitava** −1, 0, +1.
11. **Trocar por**: Mesmo ritmo (outras notas), Mais simples, Eco da frase 1 (vira gancho), Mais aguda.
12. **Regerar e cadeado por frase**: regera só aquela frase e trava a que ficou boa. Obs.: em out/25 o Ed decidiu "sem cadeado de acorde por compasso" no Melody; aqui o cadeado é da frase da melodia, não do acorde. Confirmar se pode.
13. Pé do inspetor: **Levada** (Reto, Swing, Tercina) e **Timbre** com setas, igual a Groove e Som de prévia do Chord.

## Knobs de 5 níveis (no lugar dos botões segmentados)

14. **Densidade** (Vazia → Máxima), **Registro** (Grave → Alto), **Saltos** (Liso → Pulos), **Repetição** (Sempre nova → Mantra), **Humanizar** (Off → Ao vivo). Cada nível com nome, como no Chord.
15. Regra da família: mexer em knob nunca gera melodia nova; só o GERAR. Knob pode "recolorir" o que já existe (ex.: Registro sobe a oitava, Humanizar mexe no tempo e na força).

## LINK com o Chord Code

16. Pill LINK com Desligado / Canal 1–4 e ponto verde quando chega sinal. No menu: o que seguir do Chord (tom e escala, acordes, tamanho do loop, estilo e clima).
17. Tom e Escala ficam travados com ícone de corrente quando seguem o Chord.
18. Chord mudou → aviso "Acordes novos do Chord Code, aperte GERAR". A melodia nunca troca sozinha.

## Aba FX (v2, no molde da aba FX do Chord Code)

- Aba MELODIA | FX no topo, ao lado do logo, igual ao Chord.
- Linha de preset: o Clima vira o preset (Limpo, Sonhador, Sombrio, Fita lo-fi, Espacial) com setas e ZERAR.
- Diferença do Chord: "Aplicar em" Tudo, Melodia, Acordes ou Grave, porque o Melody tem 3 partes.
- Os mesmos 6 módulos do Chord, com liga/desliga e gráfico: Filtro, Saturação (Fita/Válvula/Bit), Compressor, Estéreo, Delay (1/4, 1/8., 1/8, 1/16, ping-pong) e Reverb (Sala, Hall, Plate, Espaço).
- Rodapé: play, posição, mixer das 3 partes (volume, M/S, Grave → Bass Code) e MASTER com medidor.

## Mix (v1, o que entrou no rodapé da aba FX)

19. Um canal por parte (Melodia, Acordes, Grave): volume com medidor, M/S, timbre e canal MIDI.
20. **MIDI em faixas separadas**: o Melody já manda MIDI nos canais 1, 2 e 3 e já segue a posição da DAW. O visual só deixa isso à mostra e configurável.
21. Grave com opção "→ Bass Code": o grave sai mudo no Melody e o Bass Code toca.
22. Clima vira preset de FX (Limpo, Sonhador, Sombrio, Fita lo-fi, Espacial) com ajuste fino: Reverb, Delay, Fita, Brilho, Largura e MASTER.

## Conjunto Audio Makers

23. Chord Code manda acordes (LINK) → Melody Code escreve a melodia → Bass Code recebe o baixo → cada um manda MIDI pra sua faixa na DAW.
24. Depois: manual PDF na configuração e kit visual, como no Chord 2.0.
