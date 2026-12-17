# Primeiros passos

O Imp abre na **tela de boas-vindas**. Escolha um modelo para começar com algo tocando: os estilos de **Beat** (trap, boom bap, funk carioca, lo-fi, house) e de **Música com voz** (pop, balada, sertanejo, R&B, pop rock) já vêm com bateria, instrumentos e loop ligado. **Vazio** começa do zero. A tela volta em **Ajuda > Tela de boas-vindas**.

A janela tem quatro partes:

- **Barra de cima**: Play, Stop, Gravar, a posição da música, o **BPM** (andamento), Link, Loop, Punch, Metrônomo, **Arranjo / Sessão** e o medidor de CPU.
- **Navegador** (à esquerda, tecla **B**): a biblioteca de sons e as pastas do computador.
- **Arranjo**: as faixas e os clipes na linha do tempo.
- **Abas de baixo**: Piano roll, Step sequencer, Áudio, Mixer, Instrumento e efeitos, Afinação, Master e Partitura (teclas **1** a **8**). Elas mostram a faixa ou o clipe selecionado.

**Espaço** toca e para. **Cmd/Ctrl + Z** desfaz, e **Editar > Histórico de ações** volta para qualquer passo. Para aprender fazendo, abra **Ajuda > Tutoriais**.

# Faixas e clipes

**+ Faixa** (em cima da lista de faixas) cria uma faixa: instrumento (sintetizador), bateria (step sequencer), sampler, baixo 808, wavetable, granular, um dos instrumentos do Imp (piano, cordas, violão...), áudio ou retorno com reverb ou delay.

Na linha do tempo:

- **Clique duplo** numa faixa cria um clipe; arraste para mover e puxe a borda direita para mudar o tamanho. Alt desliga o ímã da grade.
- Arraste no vazio para selecionar vários clipes com um **laço**; Shift ou Cmd/Ctrl + clique soma um clipe à seleção.
- **Cmd/Ctrl + C, X, V** copiam, recortam e colam na agulha; **Cmd/Ctrl + D** duplica; **Delete** apaga; **S** divide na agulha.
- **Z** dá zoom para caber; Ctrl/Cmd + roda do mouse dá zoom.
- **Botão direito** num clipe tem o resto: renderizar em áudio, fatiar em pads, converter para MIDI, separar stems, clipe mudo e outros.

Cada faixa tem **M** (mudo), **S** (solo), **R** (armar para gravar) e **A** (automação). Botão direito no nome da faixa: congelar, agrupar, mudar a cor e apagar.

**Marcadores**: tecla **K** põe um marcador de seção na agulha (refrão, verso...). Botão direito na régua muda o andamento ou a fórmula de compasso a partir daquele ponto.

# Piano roll

O piano roll (tecla **1**) edita as notas do clipe MIDI selecionado.

- **Clique** cria uma nota; arraste para mover; a borda direita muda a duração; clique direito ou duplo apaga.
- **Shift + arrastar** no vazio seleciona várias notas; as setas movem e transpõem as notas escolhidas.
- A **grade** vai de 1/4 a 1/32, com tercinas. **Quantizar** acerta as notas na grade, com força ou swing.
- A faixa de baixo edita **velocidade**, pitch bend, modulação, sustain e outros controles. Desenhe com o mouse; botão direito apaga.
- **Escala**: escolha o tom e a escala da música e as notas de fora ficam escuras. Notas novas caem na escala.
- **Acordes**: progressões prontas (Pop, Emotivo, Jazz, Sombrio...) em qualquer tom.
- **Ferramentas**: humanizar, strum, flam, arpejar, espelhar, legato e **Gerar ideias** (ritmos e melodias na escala). Cada clique dá uma ideia nova.
- **Groove**: o clipe toca com swing ou com o balanço de um estilo, sem mexer nas notas.

O teclado embaixo da janela toca a faixa selecionada, com o mouse ou com o teclado do computador. Um teclado MIDI USB também toca a faixa selecionada.

# Bateria e step sequencer

Uma faixa de bateria tem um kit (Eletrônico, Acústico, 808 ou Lo-fi) e clipes de passos. No **Step sequencer** (tecla **2**):

- Clique nos quadrados para ligar os passos; arraste para pintar vários. A **roda do mouse** muda a força de um passo.
- Escolha 8, 16 ou 32 passos. **Batidas** traz ritmos prontos (pop/rock, house, trap, boom bap, funk carioca, reggaeton...).
- **Humanizar** varia um pouco a força de cada passo. **Groove** dá swing ou o balanço de um estilo.
- Arraste um som da biblioteca para uma linha para trocar o som, ou para **+ Som** para criar uma linha nova.
- Em **...** de cada linha: volume, pan, afinação, grupo de choke (o chimbal fechado corta o aberto) e se o som toca inteiro.

Para tocar a bateria num teclado, use o piano roll: cada nota é um pad (bumbo no C1, caixa no D1...).

# Biblioteca de sons

A aba **Biblioteca** do Navegador tem os sons do Imp e as pastas que você escolher.

- **Busque** por nome, categoria, BPM e tom ao mesmo tempo: "bumbo", "808 c#", "loop 90", "Am". Português e inglês funcionam, com ou sem acento.
- Filtre por **categoria** (bumbo, caixa, chimbal, 808, baixo, acordes, FX...) e por **tipo** (one-shots, loops ou MIDI).
- **Clique** num som para ouvir. Com **No andamento** ligado, os loops tocam no BPM do projeto, sem mudar o tom.
- **Arraste** para uma faixa, para um slot da Session View ou para uma linha do step sequencer. **Clique duplo** põe na faixa selecionada. Loops seguem o andamento da música.
- A **estrela** marca favoritos; o botão ★ mostra só eles.
- **+ Pasta** põe uma pasta de sons sua na biblioteca. O Imp adivinha a categoria, o BPM e o tom pelo nome dos arquivos e das pastas. Os arquivos ficam onde estão.

Os 151 sons do Imp são feitos pelo próprio app e são livres para qualquer uso (CC0). A aba **Pastas** mostra os arquivos do computador, pasta por pasta.

# Áudio

Arraste um arquivo de áudio para uma faixa ou use **Arquivo > Importar áudio ou MIDI**. Loops (com "loop" ou BPM no nome, ou com ritmo claro) passam a seguir o BPM da música sem mudar o tom.

Na aba **Áudio** (tecla **3**), com um clipe de áudio selecionado:

- BPM de origem (detectar, /2, x2), transpor, ganho, fades, repetir e tocar ao contrário.
- **Warp**: marcadores que prendem um momento do som a uma batida. Clique duplo cria um marcador; arraste para outro tempo. **Warp na grade** acerta o ritmo de uma gravação inteira.
- Arraste na forma de onda para escolher um trecho e use **Cortar**, **Silenciar**, **Normalizar** ou **Inverter**. O arquivo original nunca muda.
- **Envelope do clipe**: volume, pan ou qualquer botão dos efeitos desenhado dentro do clipe.

Botão direito num clipe de áudio: **Quantizar áudio**, **Remover silêncios**, **Fatiar em pads**, **Converter para MIDI** (melodia ou bateria), **Editar afinação** e **Separar stems (IA)**, que divide uma música em voz, bateria, baixo e o resto, no seu computador.

# Instrumentos

Selecione a faixa e abra a aba **Instrumento e efeitos** (tecla **5**).

- **4OSC**: o sintetizador básico, com 26 presets (pads, baixos, leads, plucks...).
- **Sampler**: qualquer som tocado no teclado, com nota raiz, loop, envelope e glide.
- **Wavetable**: dois osciladores com tabelas de onda que se transformam, uníssono e filtro.
- **Granular**: toca um som como uma nuvem de grãos.
- **Instrumentos do Imp**: 25 instrumentos amostrados (piano, piano elétrico, cordas, violão, guitarra, baixo, flauta, metais, coral, marimba...), feitos pelo próprio app.
- **Baixo 808**: sampler mono com glide.

Gire os botões com o mouse; clique duplo volta ao valor padrão. Botão direito num botão: MIDI learn e modular com um LFO ou um macro.

# Efeitos

**+ Efeito** na aba Instrumento e efeitos abre os efeitos por categoria: EQ e filtros, Dinâmica, Espaço, Modulação, Cor e lo-fi, Voz e Ferramentas. Arraste os cartões para mudar a ordem.

- **Equalizador**: arraste os pontos do gráfico; **Espectro** mostra o som por trás da curva.
- **Compressor**, **Multibanda (OTT)**, **Transientes**, **Limiter**, **Noise gate** e **De-esser**.
- **Reverb do Imp**, **Reverb de convolução** (salas reais), **Delay**, **Chorus**, **Phaser**, **Auto-filtro**, **Auto-pan**, **Saturação**, **Lo-fi** e **Vocoder**.
- **Cadeia de voz pronta**: voz pop, voz rap ou podcast, já ajustadas.
- **Sidechain**: o compressor abaixa uma faixa quando outra toca (o bumbo abaixando o baixo).
- **Racks**: várias cadeias lado a lado, com 8 macros.
- **+ LFO**: move qualquer botão da faixa no ritmo da música.

**Automação**: o botão **A** da faixa abre uma linha onde se desenha a curva de volume, pan ou de qualquer botão. Clique cria um ponto, arraste move, clique duplo apaga.

# Gravar

1. Escolha a entrada em **Arquivo > Configurações de áudio e MIDI** (no Windows, prefira ASIO).
2. Numa faixa de áudio, escolha a entrada no botão **→ entrada** embaixo do nome.
3. Arme a faixa com **R** e aperte **Gravar** (tecla **R**).

Para MIDI, arme uma faixa de instrumento e toque no teclado MIDI. O **▾** ao lado de Gravar tem a **contagem** (1 ou 2 compassos) e o modo de MIDI (substituir ou somar).

Com **Punch** (tecla **P**) só o trecho marcado na régua é gravado. Gravando com o loop ligado, cada volta vira uma **tomada**: escolha a melhor no menu do clipe, ou divida o clipe (**S**) e escolha uma tomada para cada pedaço.

Para corrigir a afinação da voz, use o efeito **Afinador (voz)** ou a aba **Afinação**, onde cada nota cantada vira um bloco que dá para arrastar.

# Session View

**Tab** (ou o botão **Sessão**) alterna entre o arranjo e a Session View, a grade de clipes estilo Ableton: uma coluna por faixa e uma linha por cena.

- O **triângulo** de um slot toca o clipe; ele começa no próximo compasso.
- O botão da **cena** toca a linha inteira.
- Clique duplo num slot vazio cria um clipe; arraste para mover (Alt copia).
- Botão direito no slot > **Depois de tocar**: o que vem depois (o próximo clipe, um qualquer, parar...).
- **Voltar ao arranjo** para os clipes da sessão.

Launchpad e Push viram lançadores de clipes quando conectados.

# Mixer e master

Na aba **Mixer** (tecla **4**) cada faixa tem volume, pan, mudo, solo, medidor e o uso de CPU. **+ Retorno** cria uma faixa de retorno (reverb, delay ou chorus) e cada faixa ganha um envio para ela.

**Grupos**: botão direito no nome da faixa > Agrupar com a faixa de baixo. O grupo soma as faixas com volume e efeitos próprios.

Na aba **Master** (tecla **7**):

- O **loudness** como os serviços de streaming medem (LUFS) e o espectro do que sai.
- **Masterizar** ajusta o master (EQ, compressor e limiter) até a meta: Spotify/YouTube (-14 LUFS), Apple Music (-16), clube (-9) ou podcast.
- **Formato**: estéreo, 5.1, 7.1 ou 7.1.4 (Dolby Atmos), com um panner surround por faixa.

# Exportar

**Arquivo > Exportar (áudio, stems ou MIDI)** (Cmd/Ctrl + E):

- **WAV** ou **FLAC** (24 bits), **OGG** ou **MP3** (com o LAME instalado).
- **Meta de loudness**: o Imp mede e ajusta até chegar nela, com os picos abaixo do teto.
- **Stems**: uma faixa por arquivo, para mixar em outro lugar.
- **MIDI**: uma faixa MIDI por instrumento.

**Exportar só o trecho do loop** exporta o que está marcado na régua. Em projetos surround, **Exportar master Dolby Atmos** gera um arquivo ADM BWF.

**Arquivo > Salvar com todos os sons** copia para junto do projeto os sons que estavam em outras pastas, para mandar o projeto para outra pessoa.

# Plugins

**Plugins > Procurar plugins VST3/AU** encontra os plugins instalados no computador. Depois, eles aparecem em **+ Efeito** e no menu de instrumentos.

Cada plugin de terceiros roda **isolado**, no seu próprio processo: se ele travar, só ele para, o Imp continua tocando e o cartão do plugin mostra **Recarregar**. Botão direito no título do cartão liga ou desliga o isolamento de cada plugin.

Um plugin que fez o Imp fechar ao carregar fica desligado; **Plugins > Plugins desligados** liga de novo.

# Assistente de produção (IA)

O assistente é um chat com o **Claude**, da Anthropic, que lê e muda o projeto aberto. Ele é opcional e usa a **sua chave da API** da Anthropic: cada pedido é cobrado na sua conta.

## Começar

1. Abra **Ajuda > Assistente de produção (IA)** (Cmd/Ctrl + Shift + A).
2. Clique em **Criar uma chave no site da Anthropic**, crie a chave e cole no campo da janela.
3. Clique em **Salvar a chave**. Ela fica salva só neste computador.

## O que pedir

- "Faça uma batida de hip-hop a 90 BPM": ele cria a faixa de bateria e programa o padrão.
- "Escreva uma linha de baixo para os acordes do sintetizador": ele lê as notas e escreve um clipe MIDI novo.
- "Coloque reverb no baixo e abaixe a bateria 3 dB": ele mexe nos efeitos e no mixer.
- "Ache um loop de bateria a 90 BPM": ele busca na biblioteca e coloca o som no arranjo.
- "Como faço sidechain?": ele responde com o que está neste manual.

Tudo o que o assistente muda numa resposta vira **um passo de desfazer**: Cmd/Ctrl + Z volta tudo de uma vez. Cada mudança aparece na conversa com um ✓.

## Privacidade

O que você escreve vai para a Anthropic junto com o que o assistente lê do projeto: nomes das faixas, notas, efeitos e nomes dos sons. O áudio não é enviado. **Nova conversa** começa do zero, e abrir outro projeto também.

# Atalhos

| Tecla | Ação |
| --- | --- |
| Espaço | Tocar / parar |
| Home | Voltar ao início |
| R | Gravar |
| P | Punch in/out |
| L | Loop |
| M | Metrônomo |
| K | Marcador na agulha |
| B | Mostrar ou esconder o navegador |
| Tab | Arranjo / Session View |
| 1 a 8 | Abas de baixo |
| Z | Zoom para caber |
| S | Dividir na agulha |
| Cmd/Ctrl + Z | Desfazer (Shift refaz) |
| Cmd/Ctrl + C, X, V, D | Copiar, recortar, colar, duplicar |
| Cmd/Ctrl + S, O, N | Salvar, abrir, novo |
| Cmd/Ctrl + E | Exportar |
| Cmd/Ctrl + B | Renderizar em áudio |
| F1 | Manual |
| Cmd/Ctrl + Shift + A | Assistente de produção |

**Ajuda > Atalhos do teclado** muda qualquer atalho: clique no atalho e aperte a tecla nova.

# Problemas comuns

**Sem som**: confira a saída em **Arquivo > Configurações de áudio e MIDI** e se a faixa não está muda (M) ou com outra em solo (S).

**Atraso ao tocar ou gravar**: diminua o buffer nas configurações de áudio. No Windows, use ASIO (ou ASIO4ALL).

**Estalos e falhas**: o botão **CPU** mostra os plugins mais pesados. Congele faixas (botão direito no nome) ou ligue o **modo econômico** no botão CPU.

**O Imp fechou**: na próxima abertura ele oferece recuperar o trabalho (ele guarda uma cópia a cada minuto). Depois mostra o relatório do travamento (a versão, o sistema e onde aconteceu no código, sem suas músicas nem seus arquivos) e onde ele ficou guardado. Nada é enviado: se quiser ajudar a corrigir, mande o arquivo por onde preferir (**Mostrar o arquivo** abre a pasta, **Copiar o texto** copia o relatório). **Ajuda > Mostrar o relatório depois de um travamento** liga ou desliga o aviso, e **Ajuda > Abrir a pasta dos relatórios de travamento** mostra os últimos.

**Versão nova**: ao abrir, o Imp vê se saiu uma versão nova (no máximo uma vez por dia) e mostra as novidades. **Atualizar e reabrir** baixa, confere e troca o Imp, e abre de novo com a sua música. **Ajuda > Procurar atualizações** procura na hora; a caixa **Procurar versão nova ao abrir o Imp** desliga a busca automática.

**Um plugin travou**: clique em **Recarregar** no cartão dele.

**Mudar a língua**: **Arquivo > Idioma / Language**; vale na próxima vez que o Imp abrir.
