# Novidades do Imp

## Próxima versão

### Tocar com outros
- **Ableton Link**: botão Link na barra. Andamento, batida e play/stop junto com outros apps e aparelhos na rede (Live, Bitwig, apps de celular, outro Imp).
- **Launchpad e Push**: Launchpad X, Mini MK3 e Pro MK3 e Push 2 e 3 viram lançadores de clipes da Session View, com os pads na cor da faixa, cenas, setas e o quadro do controlador desenhado na tela.

### Sons
- **Wavetable**: sintetizador de tabelas de onda com dois osciladores, 8 tabelas do Imp (ou qualquer WAV de wavetable), uníssono de até 7 vozes, filtro com envelope, LFO na posição da tabela e 9 presets. Sem aliasing nas notas agudas.
- **Granular**: sintetizador de grãos que toca qualquer som (ou um instrumento do Imp) como uma nuvem: posição, espalhar, tamanho, densidade, andar pelo som ou congelar, variação de tom e grãos ao contrário. 6 presets.
- Os dois estão em + Faixa e em Instrumento e efeitos > + Efeito > Instrumentos internos.

### Áudio
- **Separar stems com IA**: botão direito num clipe de áudio > Separar stems (IA). Voz, bateria, baixo e o resto viram faixas novas num grupo, alinhadas com o clipe, que fica mudo. Roda o Demucs (htdemucs) no próprio computador, usando vários núcleos; o modelo de 84 MB é baixado na primeira vez, com barra de progresso e cancelar.

### Web
- **Colaboração ao vivo no Imp LITE**: o botão Colaborar cria uma sala com link de convite. Todo mundo na sala edita o mesmo projeto ao mesmo tempo, sem conflitos, e cada um ouve no próprio computador. Mostra quem está na sala, o clipe que cada um está editando e onde cada um está tocando. Desfazer só desfaz as suas mudanças. Os navegadores se conectam direto (WebRTC), sem servidor.

## v0.2.0

### Comece mais rápido
- **Tela de boas-vindas** com 5 estilos de beat (trap, boom bap, funk carioca, lo-fi, house) e 5 músicas com voz (pop, balada, sertanejo, R&B, pop rock), todos tocando em loop e com a faixa de voz já tratada, além do Exemplo e do Vazio.
- **Ícone** novo do Imp no Mac, no Windows e no Linux. O pacote de Linux vem com `instalar.sh`, que põe o Imp no menu de aplicativos.

### Sons
- **25 instrumentos do Imp**, gerados pelo próprio app (sem samples de terceiros), em 6 categorias: teclas (piano, piano elétrico, órgão, cravo, sanfona), cordas (naipe, pizzicato, harpa), violões e guitarras (violão, guitarra limpa, guitarra distorcida, cavaquinho), baixos (elétrico, contrabaixo), sopros e vozes (flauta, metais, sax, coral) e percussão melódica (marimba, vibrafone, caixinha de música, kalimba, glockenspiel, steel drum, sinos).
- **26 presets** no sintetizador, entre eles baixo reese, pluck house, chiptune, pad etéreo e synth anos 80.
- **4 kits de bateria** (Eletrônico, Acústico, 808 e Lo-fi) e **12 grooves**, com funk carioca, balada, sertanejo e R&B.
- **Saturação**, **Reverb do Imp** e **equalizador com gráfico**. Os efeitos do Tracktion aparecem com nomes em português.

### Voz
- **Editor de afinação** (aba Afinação): arraste as notas cantadas, corrija tudo na escala, achate o vibrato e volte ao original quando quiser.
- **Afinador** (estilo auto-tune) e **áudio para MIDI** (melodia ou bateria).
- **Cadeia de voz pronta** (Voz pop, Voz rap, Podcast), com **de-esser** e **noise gate** do Imp.

### Master
- **Aba Master**: loudness em LUFS (integrado, curto prazo, momentâneo e pico) e espectro do que sai do master.
- **Masterizar** com um clique na meta escolhida: Spotify/YouTube (-14 LUFS), Apple Music (-16), clube (-9) ou podcast (-16).
- **Exportar mirando uma meta de loudness**, com os picos abaixo do teto.
- O fader do master não perde mais 3 dB depois do limiter, e começa em 0 dB nos projetos novos.

### Edição
- Editar trechos de áudio, remover silêncios, esticar o clipe (Cmd/Ctrl + arrastar a borda) e quantizar áudio.
- **Fatiar loops em pads**, clipe mudo e exportação sem vazamento de clipes mudos.

### Web
- **Imp LITE** (https://jpmvale.github.io/imp-daw/) agora acompanha o app: tela de boas-vindas com os 10 estilos, os 25 instrumentos do Imp gerados no navegador, os 26 presets, os 4 kits, grooves, acordes, reverb, aba Master com Masterizar e exportação na meta de loudness. Os volumes batem com os do app.
- Um projeto feito no navegador abre no app com os mesmos instrumentos, kit, voz, envios de reverb, loop e master.


## v0.1.0

Primeira versão pública: linha do tempo, piano roll, step sequencer, mixer com retornos e grupos, Session View, plugins VST3/AU, sidechain e limiter, sampler, arpejador e acordes, MIDI learn, gravação com punch, tomadas e comping, automação, marcadores e mudanças de andamento, congelar faixa, salvamento automático com recuperação, e exportação em WAV, FLAC, OGG, MP3, stems e MIDI.
