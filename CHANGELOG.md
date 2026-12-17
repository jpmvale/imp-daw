# Novidades do Imp

## v0.3.0

### Bateria
- **Os sons do kit tocam inteiros**: antes cada som parava no fim do passo (o chimbal aberto nunca abria e bumbos longos eram cortados). Agora cada pad toca até o fim, como numa bateria eletrônica. Projetos antigos já abrem assim.
- **Grupos de choke**: o chimbal fechado corta o aberto, já ligado nos kits. Em "..." de qualquer linha, escolha um grupo (1 a 4) para que um som corte os outros do mesmo grupo.
- **Um sample por linha, do seu jeito**: arraste um sample do Navegador ou do computador para uma linha para trocar o som, ou para "+ Som" para criar uma linha nova. Em "...": volume, pan, afinação (até uma oitava), grupo de choke, "Tocar o som inteiro" ou parar no fim do passo, e remover a linha.
- **Humanizar** no step sequencer varia um pouco a força de cada passo.
- O botão de batidas prontas agora se chama **Batidas**.

### Groove
- **Groove em clipes MIDI e de bateria** (botão Groove no piano roll e no step sequencer): o clipe toca com swing (54% a 71%, em 1/16 ou 1/8) ou com o balanço de um estilo (boom bap, lo-fi, funk carioca, house, reggaeton, trap), sem mexer nas notas.
- **Intensidade dos grooves** para a música inteira, de 0% a 100%.
- **Tirar o groove de um clipe tocado** e usar em outros: o atraso e a força de cada semicolcheia viram um groove da música, salvo no projeto.
- **Fixar o groove nas notas**, com os acentos do groove; nos clipes de bateria, os acentos vão para a força dos passos.

### Ferramentas no piano roll
- Botão **Ferramentas**, nas notas selecionadas (ou em todas): **humanizar** (leve, médio, forte), **velocity aleatória**, **strum** para cima e para baixo, **flam**, **picotar** cada nota em 2, 3, 4 ou 8, **arpejar acordes**, **de trás para frente**, **espelhar** a melodia, **legato** e **variação**.
- **Gerar ideias**: ritmos euclidianos (tresillo, cinquillo, bossa e outros) na nota escolhida e **melodias na escala** da música, calmas, médias ou agitadas. Cada clique dá uma ideia nova; Cmd/Ctrl + Z volta.

### Áudio no tempo
- **Loops e áudios que seguem o andamento ficam no tempo**: quando o BPM da música era diferente do BPM do áudio, o som saía adiantado ou atrasado (até 90 ms na metade da velocidade, dependendo de onde se apertava o Play) e ainda escorregava cerca de 1,5 ms a cada segundo. Agora fica a menos de 3 ms da grade, do começo ao fim da música.
- **Marcadores de warp** (aba Áudio, botão **Warp**): o áudio aparece sobre a grade de tempos com um marcador no começo e no fim. Duplo clique cria um marcador naquele momento do som; arraste-o para outro tempo e o áudio entre os marcadores estica ou encolhe para acompanhar, sem cortes. Duplo clique (ou botão direito) num marcador tira o marcador. Os marcadores grudam na grade de 1/16 (Alt solta).
- **Warp na grade**: põe um marcador em cada batida do áudio e puxa para a grade de 1/4, 1/8 ou 1/16, inteiro ou só metade do caminho, para acertar o ritmo de uma gravação sem picotar. **Desfazer warp** volta ao original. Com warp, o áudio continua acompanhando as mudanças de BPM.
- **Inverter um clipe não trava mais o app**: inverter e desinverter (ou apagar o clipe) logo em seguida, enquanto a cópia invertida ainda era gerada, às vezes fechava o Imp.

### Envelopes de clipe
- **Movimentos que moram dentro do clipe**: volume, pan ou qualquer botão dos efeitos da faixa, desenhados no clipe. Eles andam, copiam e repetem junto com o clipe (diferente da automação da faixa, que fica presa na linha do tempo).
- No **piano roll**, escolha o envelope na lista da faixa de baixo (seção "Envelope do clipe"); na aba **Áudio**, na faixa de envelope embaixo da forma de onda (em telas baixas, como notebooks de 768 px, o envelope aparece por cima da forma de onda e a lista vai para o título). Desenhe com o mouse; botão direito apaga. Os envelopes em uso aparecem com ● na lista.

### Espectro
- **Analisador de espectro** (+ Efeito): mostra as frequências da faixa naquele ponto da cadeia. **Comparar com** põe por cima o espectro de outra faixa que também tenha um analisador, para ver onde dois sons brigam (bumbo e baixo, voz e violão).
- **Espectro atrás da curva do equalizador**: o botão **Espectro** no gráfico do EQ põe um analisador logo depois dele e mostra o som que sai do EQ enquanto você mexe nos pontos.

### Efeitos
- **Menu de efeitos por categoria** (+ Efeito e nos racks): EQ e filtros, Dinâmica, Espaço, Modulação, Cor e lo-fi, Voz e Ferramentas.
- **Multibanda (OTT)**: graves, médios e agudos comprimidos para baixo (o que está alto) e para cima (o que está baixo), o som "na cara" do EDM, trap e pop. Profundidade, tempo, quanto para cima e para baixo, cortes entre as bandas e o ganho de cada banda. Em profundidade baixa, só cola a mixagem.
- **Transientes**: mais ou menos ataque e sustentação, sem limiar. Deixa o bumbo com mais estalo, a caixa mais curta ou a bateria com mais sala, seja qual for o volume.
- **Lo-fi**: bits e taxa de amostragem (bitcrusher), wow e flutter de fita, chiado, estalos de vinil, saturação e tom. O efeito atrasa 4 ms e o Imp compensa, então a faixa continua no tempo.
- **Auto-filtro**: filtro passa-baixa, passa-alta ou passa-banda que abre e fecha no ritmo da música (de 4 compassos a 1/32, com tercinas e pontuadas) ou livre em Hz, com seis formas de onda, ressonância e envelope (o som mais forte abre o filtro, como um wah de funk).
- **Auto-pan e tremolo**: o som vai de um lado para o outro, ou o volume pulsa, no ritmo da música. Tocando do meio da música, o movimento continua no lugar certo da batida.
- **Utilidade**: ganho, balanço, largura estéreo (de mono a extra largo), **mono abaixo de** uma frequência (grave sempre no centro), inverter a fase e trocar ou repetir os lados.
- **Reverb de convolução**: a reverb de um lugar real. Vem com seis espaços (Quarto, Estúdio, Sala, Hall, Igreja e Placa) e aceita qualquer arquivo de resposta de impulso (IR) em wav, aiff ou flac, que entra no "Salvar com todos os sons". Pré-delay, cortes de grave e agudo, largura e mistura. Trocar o espaço com a música tocando não para o som.
- **Vocoder**: faz outro som "falar" com a sua voz. A portadora pode ser outra faixa (escolha um sintetizador tocando acordes em "Portadora (faixa)"), uma serra numa nota fixa (voz de robô) ou ruído (sussurro). Formante, ataque, release, sibilância (deixa passar os "s" e "t" da voz) e mistura.
- **Mudar o "Tipo" da Saturação ou do Auto-filtro não estraga mais a música**: o tipo era guardado no lugar errado e, ao abrir de novo, o efeito sumia. Músicas salvas assim abrem com o efeito de volta.

### Desfazer
- **Histórico de ações** (Editar, ou Cmd/Ctrl + Shift + H): a lista de tudo o que foi feito, com nomes ("Nova faixa: Baixo", "3 notas adicionadas", "Clipe movido", "Efeito: Reverb de convolução", "Andamento"...). Clique num passo para voltar até ele, ou num passo apagado (em cinza) para refazer até ali.
- O Imp agora guarda **200 passos** para desfazer (antes eram 30).

### CPU
- **Botão CPU** na barra de cima: quanto o áudio está usando do processador. Clique para ver os plugins mais pesados de agora (clique num para abrir a faixa dele) e ligar o modo econômico. Também aparece embaixo do Master no mixer.
- **CPU de cada faixa** no mixer ("2 plugins · 12%") e na aba Instrumento e efeitos, e **de cada efeito** no canto do cartão dele, para saber o que congelar antes do som falhar. Fica laranja acima de 25% e vermelho acima de 60%.
- **Modo econômico** (Arquivo, ou no botão CPU): buffer de áudio maior (1024 amostras), metade dos núcleos para o áudio e telas redesenhadas menos vezes. Bom para notebook na bateria e projetos pesados; aumenta a latência ao tocar ao vivo. Desligando, o buffer volta ao de antes.
- Em telas estreitas (notebooks de 1024 px), a barra de cima encolhe os botões para tudo caber.

### Projetos grandes
- Testado com **128 faixas** (900 clipes, 8 mil notas): nos testes, abre em menos de meio segundo, salva em 0,1 s e a tela continua desenhando em poucos milissegundos. Esse projeto agora roda nos testes automáticos de cada versão.

### Plugins isolados
- **Plugins VST3/AU de terceiros rodam cada um no seu próprio processo.** Se um plugin trava ou congela, só ele para: o Imp continua tocando, o som passa direto por onde ele estava e o cartão do plugin diz o que houve, com o botão **Recarregar** (abre de novo com o último ajuste salvo). Um aviso aparece uma vez quando isso acontece.
- A interface do plugin abre numa janela do processo dele, por cima do Imp. Automação, LFOs, MIDI, andamento e compasso da música chegam ao plugin como antes, e o que você mexe na janela do plugin volta para os botões do Imp.
- Botão direito no título do cartão: **Rodar isolado** liga e desliga por plugin, sem perder o ajuste nem a automação. Menu Plugins: escolher se plugins novos entram isolados (vem ligado), isolar ou trazer de volta todos os plugins do projeto e recarregar os que travaram.
- Projetos antigos continuam abrindo com os plugins dentro do Imp, como eram; use o menu Plugins para isolá-los.

### Idiomas
- **O Imp em inglês**: menus, telas, efeitos, mensagens, presets e modelos de projeto. Na primeira vez o Imp abre na língua do sistema (português ou inglês); **Arquivo > Idioma / Language** troca, e a troca vale na próxima vez que o Imp abrir.
- **Outras línguas**: as traduções ficam numa tabela de texto. Copie a tabela inglesa (resources/lang/en.txt) para a pasta "idiomas" dentro da pasta de dados do Imp (no Mac ~/Library/Imp, no Windows %APPDATA%\Imp, no Linux ~/.config/Imp) com o código da língua no nome (es.txt, fr.txt...), traduza o lado direito de cada linha e a língua aparece no menu.
- Projetos feitos numa língua abrem na outra: nomes de presets, batidas e progressões ficam guardados do mesmo jeito e aparecem na língua escolhida.

### Biblioteca de sons
- **Biblioteca no Navegador** (aba **Biblioteca**, ao lado de **Pastas**): busca por nome, categoria, BPM e tom ao mesmo tempo ("bumbo", "808 c#", "loop 90", "Am"), em português ou inglês, com ou sem acento. Filtros por categoria (bumbo, caixa, palmas, chimbal, pratos, tons, percussão, 808, baixo, acordes, sintetizador, FX, voz, bateria) e por tipo (one-shots, loops, MIDI).
- **151 sons do próprio Imp**, livres para qualquer uso (CC0, sem samples de terceiros): bumbos, caixas, palmas, chimbais, pratos, tons, percussões, 808 em todas as notas, baixos, stabs, pads, risers, impactos e outros efeitos, loops de bateria de cada batida pronta (áudio e MIDI) e progressões de acordes (áudio e MIDI). Eles são criados na primeira vez que o Imp abre, em cerca de um segundo.
- **Suas pastas na biblioteca**: em **+ Pasta**, escolha pastas de sons suas. O Imp adivinha a categoria, o BPM e o tom pelo nome do arquivo e das pastas ("Kicks/Kick_Hard_01.wav", "Vox_Chop_Am_120bpm.wav"). Os arquivos ficam onde estão.
- **Favoritos**: clique na estrela de um som; o botão ★ mostra só os favoritos.
- **Prévia no andamento**: com **No andamento** ligado, os loops tocam na prévia no BPM do projeto, sem mudar o tom. Arrastados para o arranjo, eles também seguem o andamento.

### Manual e tutoriais
- **Manual dentro do app** (Ajuda > Manual, ou **F1**): 16 capítulos, de Primeiros passos a Problemas comuns, em português e em inglês (segue a língua da interface). A busca ignora acentos, abre o capítulo certo e marca os trechos com as palavras.
- **Tutoriais passo a passo** (Ajuda > Tutoriais, no manual ou em **Aprender o básico** na tela de boas-vindas): Sua primeira batida, Uma melodia no piano roll, Um loop da biblioteca e Mixar e exportar. Cada passo aponta onde clicar e segue sozinho quando você faz o que ele pede.
- Outras línguas podem ter o seu manual: um arquivo manual-<código>.md na pasta "idiomas".

### Assistente de produção (IA, opcional)
- **Um chat que mexe na sua música** (Ajuda > Assistente de produção, ou **Cmd/Ctrl + Shift + A**): peça "faça uma batida de hip-hop a 90 BPM", "escreva uma linha de baixo para os acordes", "coloque reverb no baixo e abaixe a bateria" ou "como faço sidechain?". O assistente lê o projeto (faixas, clipes, notas, padrões de bateria, efeitos, mixer) e faz as mudanças: cria faixas, escreve clipes MIDI, programa a bateria, muda andamento, volume e pan, põe efeitos, busca e coloca sons da biblioteca, e responde dúvidas com o manual.
- Cada mudança aparece na conversa com ✓, e **tudo o que ele faz numa resposta se desfaz com um Cmd/Ctrl + Z**.
- Usa o **Claude, da Anthropic, com a sua chave da API**: cada pedido é cobrado na sua conta da Anthropic. A chave fica salva só no computador (ou vem da variável ANTHROPIC_API_KEY). Só o que você escreve e o que o assistente lê do projeto vai para a Anthropic; o áudio não é enviado. Sem chave, nada é enviado.

### Atualizações e travamentos
- **Atualizar sem sair do app**: ao abrir, o Imp vê se saiu uma versão nova (no máximo uma vez por dia) e mostra as novidades. **Atualizar e reabrir** baixa a versão do seu sistema, confere se o arquivo é o publicado (SHA-256), troca o Imp e abre de novo com a sua música. Também em **Ajuda > Procurar atualizações**, com **Pular esta versão** e a opção de não procurar ao abrir.
- **Relatório de travamento, guardado no seu computador**: se o Imp fechar de repente, ele guarda um relatório com a versão, o sistema e onde aconteceu no código, sem suas músicas nem seus arquivos. Na abertura seguinte (depois de recuperar o trabalho) mostra o relatório e onde ele está, com **Mostrar o arquivo** e **Copiar o texto**. Nada é enviado sozinho: você manda o arquivo por onde quiser. **Ajuda > Abrir a pasta dos relatórios de travamento** mostra os últimos.

### Imp LITE (navegador)
- No **Imp LITE** os sons do kit também tocam inteiros e os chimbais se cortam, como no app.
- **Gravar a voz no navegador**: com uma faixa de áudio selecionada (ou "+ Áudio"), **Gravar** grava o microfone (ou a entrada escolhida) a partir do cursor, com a música tocando. A gravação já sai no lugar certo: o atraso do microfone e da saída é descontado, com um ajuste fino em ms no painel do clipe. As faixas "Voz" dos estilos têm a cadeia "Voz pop" (EQ e compressor) e reverb.
- **Clipes de áudio**: arraste arquivos de som (WAV, MP3, AIFF, FLAC, OGG...) para o arranjo ou use "Importar" na faixa. O clipe mostra a onda, as bordas cortam o começo e o fim, e o painel tem volume do clipe, "Normalizar" e "Tamanho do som". Os clipes de áudio de projetos do app agora tocam na LITE.
- **Salvar com os sons**: com áudio gravado ou importado, Salvar baixa um **.zip** com o projeto e a pasta "<nome> - áudio". O app abre o .zip direto (Arquivo > Abrir): ele vira uma pasta ao lado, com tudo no lugar. A LITE abre o .zip do mesmo jeito, ou o .impdaw escolhido junto com os arquivos de som.
- Na **colaboração ao vivo**, quem grava ou importa um som manda o arquivo para quem está na sala.
- **Pads da bateria na LITE**: cada linha do step sequencer tem um menu ("..." ou botão direito) para ouvir, trocar o som (arquivo seu ou som de qualquer kit), volume, pan, afinação, grupo de choke e "Tocar o som inteiro". "+ Linha com som" (ou soltar um arquivo no editor) cria uma linha nova, e "Humanizar" mexe nas forças das batidas. Tudo vai e volta com o app sem perdas.
- **Groove pool na LITE**: o botão Groove do step sequencer e do piano roll tem os mesmos swings e grooves do app, "Tirar o groove deste clipe", força do groove da música e "Aplicar nas notas". Os grooves que você tira de um clipe vão junto no arquivo.
- **Ferramentas de MIDI na LITE**: o piano roll ganhou o menu Ferramentas do app (humanizar, velocity aleatória, strum, flam, picotar, arpejar, reverso, espelho, legato, ritmos euclidianos, gerar melodia e variar). As contas são as mesmas do app: com a mesma semente, os dois dão as mesmas notas.
- **Efeitos na LITE** (aba **Efeitos**): Multibanda (OTT), Transientes, Lo-fi, Auto-filtro, Auto-pan e tremolo, Utilidade, Reverb de convolução (as salas do Imp ou um arquivo de IR seu) e Vocoder (com outra faixa como portadora). São os mesmos do app, com os mesmos botões, e soam igual. A cadeia de efeitos vai e volta com o app sem perdas: efeitos que só existem no app (EQ, compressor, plugins...) aparecem na LITE como "só no app" e voltam inteiros, com automação e sidechain.

## v0.2.0

### Edição do dia a dia
- **Vários clipes de uma vez**: arraste no vazio da linha do tempo para um laço, Shift ou Cmd/Ctrl + clique para somar ou tirar clipes, Cmd/Ctrl + A para todos. Arrastar um move todos juntos (e muda de faixa quando todos cabem).
- **Copiar, recortar e colar** (Cmd/Ctrl + C, X, V): os clipes colam na agulha a partir da faixa selecionada, cada um no tipo de faixa certo, e a agulha anda para o fim do que foi colado. Cmd/Ctrl + D duplica a seleção logo depois dela; Delete apaga todos.
- **Várias notas no piano roll**: Shift + arrastar faz o laço, Shift + clique soma notas, Cmd/Ctrl + A pega todas. Arrastar move ou estica o grupo, as setas movem e transpõem, e copiar, colar, duplicar e apagar valem para todas (com o MPE de cada nota).
- **Renderizar em áudio** (Cmd/Ctrl + B, ou botão direito no clipe): os clipes viram áudio com o instrumento e os efeitos numa faixa nova logo abaixo, e os originais ficam mudos.
- **Zoom para caber** (Z, ou Exibir): mostra a seleção ou a música inteira.

### Gravação
- **Várias faixas ao mesmo tempo**: arme quantas faixas quiser (R) e todas gravam juntas.
- **Entrada por faixa**: cada faixa de áudio escolhe a sua entrada no botão "→ entrada" (cada canal sozinho em mono, para um microfone, ou em pares estéreo). Ao armar, a faixa pega sozinha uma entrada livre. A escolha fica salva no projeto.
- **Ouvir a entrada**: automático (enquanto a faixa está armada), sempre ou nunca (para quem ouve direto na interface).
- **Contagem** de 1 ou 2 compassos antes de gravar (▾ ao lado de Gravar).
- **ASIO no Windows**: escolha ASIO em Configurações de áudio e MIDI para pouca latência com interfaces de áudio e teclados MIDI.

### Estabilidade
- **Plugins que travam não derrubam mais o Imp ao procurar plugins**: a busca de VST3/AU roda num processo separado.
- **Plugin que fez o Imp fechar fica desligado**: se um plugin derruba o Imp enquanto carrega, na próxima abertura o Imp avisa qual foi e não carrega mais esse plugin (o resto do projeto abre normal). Plugins > Plugins desligados liga de novo.
- **Recuperar sem plugins**: depois de um fechamento inesperado, dá para recuperar o trabalho sem carregar nenhum plugin de terceiros e ligá-los depois em Plugins.
- **Salvar com todos os sons** (Arquivo): copia para a pasta do projeto os áudios e sons de sampler que estavam em outras pastas, para mover o projeto ou mandar para outra pessoa. Um projeto movido com a pasta de áudio acha os sons sozinho.
- **Teste da interface** a cada versão, no Mac, no Windows e no Linux: o Imp abre de verdade, passa por todas as abas e faz laço, copiar e colar, arrastar, editar notas e renderizar, guardando uma foto de cada tela.

### Tocar com outros
- **Ableton Link**: botão Link na barra. Andamento, batida e play/stop junto com outros apps e aparelhos na rede (Live, Bitwig, apps de celular, outro Imp).
- **Launchpad e Push**: Launchpad X, Mini MK3 e Pro MK3 e Push 2 e 3 viram lançadores de clipes da Session View, com os pads na cor da faixa, cenas, setas e o quadro do controlador desenhado na tela.

### Session View
- **Ações seguintes**: cada clipe pode dizer o que vem depois de tocar (botão direito no slot > Depois de tocar). Próximo, anterior, primeiro, último, qualquer um ou outro da coluna, tocar de novo, parar, voltar ao arranjo ou pular entre grupos de clipes, depois de 1, 2, 4 ou 8 loops ou compassos. Uma segunda ação pode ser sorteada às vezes (75%, 50% ou 25%). No cabeçalho da faixa, "Tocar os clipes em sequência" ou "em ordem aleatória" monta a coluna de uma vez. O slot mostra a ação que vem depois.

### Piano roll
- **Escala da música**: botão Escala no piano roll, com 12 escalas (maior, menor, pentatônicas, blues, modos e menores harmônica e melódica) em qualquer tom. As notas fora da escala ficam escuras, notas novas e arrastadas caem nela e as setas andam pelos graus. Pode mostrar só as notas da escala, descobrir o tom pelas notas do clipe e mover para a escala as notas que estão fora. Fica salva no projeto.
- **Notas de outras faixas**: botão Outras faixas mostra, apagadas e na cor de cada faixa, as notas que tocam junto com o clipe (todas as faixas ou só as escolhidas). Na Session View, as da mesma cena.
- **MPE**: cada nota com o próprio pitch, pressão e timbre. Desenhe na faixa de baixo (Pitch, Pressão ou Timbre da nota) e o MPE do clipe liga sozinho; o botão MPE ainda faz glide até a próxima nota e vibrato. Gravar de um teclado MPE (Seaboard, LinnStrument, Osmose...) guarda a expressão de cada nota, e arquivos MIDI MPE também abrem assim. Tocam MPE: 4OSC, Wavetable, Granular, os instrumentos do Imp e plugins MPE.

### Partitura
- **Aba Partitura** (tecla 8, ou botão direito num clipe MIDI > Ver partitura): o clipe vira partitura com clave de sol, de fá, piano em duas pautas ou bateria, armadura do tom, figuras e pausas certas para o compasso, ligaduras, colchetes e acidentes. Clique na pauta para escrever notas, setas para mudar, Delete para apagar. Mostra também a faixa inteira e os clipes do step sequencer, com o cursor acompanhando a música.
- **PDF e MusicXML**: salva a partitura em PDF (A4, várias páginas) e exporta MusicXML do clipe ou da música inteira, para abrir no MuseScore, Sibelius, Finale ou Dorico.
- **Importar partitura**: Arquivo > Importar partitura abre MusicXML e .mxl. Cada parte vira uma faixa com o instrumento do Imp que combina com o nome (violino, flauta, baixo...), e uma música nova pega o andamento, o compasso e o tom da partitura.

### Racks e modulação
- **Racks**: várias cadeias de plugins em paralelo num lugar só da faixa (+ Efeito > Rack, ou botão direito no título de um plugin > Colocar num rack). Cada cadeia tem nome, volume, mute e solo; nos racks de instrumento, uma faixa de notas para dividir o teclado, separar camadas por velocity ou transpor.
- **8 macros por rack**: cada macro move os knobs que você escolher dentro do rack, cada um com a sua quantidade.
- **Prontos**: compressão paralela, camadas de instrumento e divisão de teclado.
- **LFO livre**: botão + LFO. Move qualquer knob da faixa (volume, pan, filtro, macros...), com 11 formas, ritmo da música ou Hz, e quanto move cada destino. Os knobs modulados mostram um anel roxo com o valor de agora.
- **Faixa de notas** também existe sozinha, em Efeitos MIDI: deixa passar só um trecho do teclado ou de velocity.

### Surround e Atmos
- **Formato do projeto** na aba Master: estéreo, 5.1, 7.1 ou imersivo 7.1.4 (Atmos). Trocar de formato a qualquer momento, com desfazer.
- **Card Surround** no fim de cada faixa: a sala vista de cima para arrastar o som, mais largura, tamanho, altura e envio para o LFE. Automatizável.
- **Ouvir em fones (binaural), estéreo ou uma saída por caixa**; a sala do Master acende cada caixa com o nível dela.
- **Loudness, limiter e Masterizar** em todas as caixas.
- **Exportar** com um canal por caixa (WAV com máscara de canais; FLAC até 7.1), ou em estéreo ou fones. Stems também.
- **Master Dolby Atmos (ADM BWF)**: cada faixa vira objetos de áudio com a posição (e o movimento automatizado) da sala, num BW64 de 48 kHz/24 bits com metadados ADM e chna, no perfil Atmos Master da Dolby.

### Sons
- **Wavetable**: sintetizador de tabelas de onda com dois osciladores, 8 tabelas do Imp (ou qualquer WAV de wavetable), uníssono de até 7 vozes, filtro com envelope, LFO na posição da tabela e 9 presets. Sem aliasing nas notas agudas.
- **Granular**: sintetizador de grãos que toca qualquer som (ou um instrumento do Imp) como uma nuvem: posição, espalhar, tamanho, densidade, andar pelo som ou congelar, variação de tom e grãos ao contrário. 6 presets.
- Os dois estão em + Faixa e em Instrumento e efeitos > + Efeito > Instrumentos internos.

### Áudio
- **Separar stems com IA**: botão direito num clipe de áudio > Separar stems (IA). Voz, bateria, baixo e o resto viram faixas novas num grupo, alinhadas com o clipe, que fica mudo. Roda o Demucs (htdemucs) no próprio computador, usando vários núcleos; o modelo de 84 MB é baixado na primeira vez, com barra de progresso e cancelar.

### Web
- **Colaboração ao vivo no Imp LITE**: o botão Colaborar cria uma sala com link de convite. Todo mundo na sala edita o mesmo projeto ao mesmo tempo, sem conflitos, e cada um ouve no próprio computador. Mostra quem está na sala, o clipe que cada um está editando e onde cada um está tocando. Desfazer só desfaz as suas mudanças. Os navegadores se conectam direto (WebRTC), sem servidor.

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
