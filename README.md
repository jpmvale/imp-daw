# Imp

Imp é um DAW (estação de produção musical) de código aberto para **macOS e Windows** (e Linux), feito em C++ com [JUCE](https://juce.com) e [Tracktion Engine](https://github.com/Tracktion/tracktion_engine). A ideia é ter o essencial de FL Studio e Ableton num app simples e gratuito.

## O que já funciona

- **Tela de boas-vindas** ao abrir o Imp e em Novo projeto: comece de um modelo, com 5 estilos de **Beat** (trap, boom bap, funk carioca, lo-fi, house) e 5 de **Música com voz** (pop, balada, sertanejo, R&B, pop rock, todos com a faixa de voz pronta para gravar), ou do **Exemplo** ou **Vazio**. Os modelos já tocam em loop. Abra um projeto recente e veja uma dica. Dá para desligar em "Mostrar ao abrir o Imp" e reabrir em Ajuda > Tela de boas-vindas.
- **Linha do tempo** com faixas e clipes: criar (clique duplo), mover, mudar o tamanho, duplicar, apagar, levar para outra faixa, zoom e rolagem.
- **Três tipos de faixa**: instrumento (sintetizador), bateria (step sequencer com kit próprio) e áudio (importar ou gravar).
- **Piano roll**: criar, mover, esticar e apagar notas; grade de 1/4 a 1/32 e tercinas; quantizar; linha de velocidade; preview do som ao editar.
- **Step sequencer** estilo FL Studio: 8, 16 ou 32 passos, pintar arrastando, intensidade com a roda do mouse, trocar o som de cada linha por qualquer sample.
- **Sintetizador 4OSC** com presets (Pad, Baixo, Lead, Pluck, Órgão, Supersaw...), forma de onda por oscilador, filtro, modo de vozes e todos os parâmetros em knobs.
- **Sampler**: qualquer som tocado no teclado (Faixa > Nova faixa de sampler, ou arraste um som para uma faixa de sampler), com nota raiz, início/fim, loop, ADSR, afinação e modo mono com glide.
- **Wavetable**: dois osciladores que percorrem tabelas de onda (8 tabelas do Imp, de seno a vogais, sync, FM e digital, ou qualquer WAV de wavetable com quadros de 2048 amostras), uníssono de até 7 vozes com desafinação e abertura estéreo, filtro passa-baixa, passa-banda ou passa-alta com envelope próprio, LFO na posição da tabela, mono com glide e 9 presets (Supersaw, Pad vocal, Baixo wobble, Pluck digital, Lead sync, Sino FM...). Cada oitava usa uma cópia da tabela sem os harmônicos que passariam de Nyquist, então as notas agudas não têm aliasing.
- **Granular**: toca um som como uma nuvem de grãos. Escolha de onde os grãos saem (arraste no desenho), quanto eles se espalham, o tamanho e a densidade, se a nuvem anda pelo som ou fica congelada, variação de tom, abertura e grãos ao contrário. O som pode ser um instrumento do Imp (coral, cordas, flauta, órgão, sax, violão, vibrafone, sinos) ou qualquer arquivo, e cada tecla toca a nuvem na sua nota. 6 presets.
- **25 instrumentos do Imp** (Faixa > Nova faixa com instrumento do Imp, ou o menu "Instrumento" do sampler), multi-amostrados e gerados pelo próprio app na primeira vez (sem samples de terceiros): **teclas** (piano de cauda, piano elétrico, órgão, cravo, sanfona), **cordas** (naipe, pizzicato, harpa), **violões e guitarras** (violão de nylon, guitarra limpa, guitarra distorcida, cavaquinho), **baixos** (elétrico, contrabaixo), **sopros e vozes** (flauta, metais, saxofone, coral) e **percussão melódica** (marimba, vibrafone, caixinha de música, kalimba, glockenspiel, steel drum, sinos). Nos instrumentos tocados as notas fracas soam mais escuras, como no instrumento de verdade.
- **Baixo 808** pronto (Faixa > Nova faixa de baixo 808): sampler mono com glide e um 808 gerado pelo app.
- **Kits de bateria** gerados pelo próprio app (bumbo, caixa, palmas, chimbal, tom, aro, prato), sem samples de terceiros: Eletrônico, Acústico, 808 e Lo-fi. Troque no menu de kit do step sequencer; os padrões continuam.
- **Efeitos**: equalizador, compressor, reverb, saturação, delay, chorus, phaser, filtro e pitch shift, com knobs em português e ordem ajustável.
- **Equalizador com gráfico**: a curva mostra o que o EQ faz; arraste os quatro pontos (graves, dois médios, agudos) para mudar frequência e ganho, role a roda do mouse sobre um ponto para a largura (Q) e dê duplo clique para zerá-lo.
- **Reverb do Imp**: sala/hall de 8 linhas com difusão e modulação suave, decay de 0,2 a 12 s, pré-delay, abafar e largura estéreo. Os retornos de reverb já vêm 100% molhados. O reverb antigo continua como "Reverb simples".
- **Saturação**: fita, válvula, distorção e lo-fi (bits e taxa), com drive, tom, mistura e saída; processada em 2x para os agudos não sujarem, e o nível fica parecido ao subir o drive.
- **Racks** (+ Efeito > Rack, ou botão direito no título de um efeito ou instrumento > Colocar num rack): várias cadeias de plugins lado a lado no mesmo lugar da faixa, cada uma com nome, volume, mute e solo. Em racks de instrumento cada cadeia pode ter uma **faixa de notas** (divisão de teclado, camadas por velocity, transpor). Cada rack tem **8 macros**: botão direito num macro > Este macro move… liga ele a qualquer knob de dentro do rack. Prontos: compressão paralela, camadas de instrumento (com cordas por baixo) e divisão de teclado (baixo na mão esquerda).
- **LFO livre** (botão + LFO em Instrumento e efeitos, ou botão direito em qualquer knob > Modular com > Novo LFO): um LFO da faixa que move qualquer knob dela, dentro ou fora de racks, inclusive o volume, o pan e os macros. 11 formas, preso à música (1/64 a 4 compassos, com tercinas e pontuadas), livre em Hz ou reiniciando a cada nota, e quanto ele move cada destino (para cima, para baixo ou invertido). Os knobs modulados ganham um anel roxo que mostra onde o LFO ou o macro está levando o valor.
- **Plugins VST3 e AU** de terceiros (menu Plugins > Procurar plugins), com janela própria do plugin.
- **Automação**: botão A de cada faixa abre uma linha onde se desenha a curva de volume, pan ou de qualquer knob de instrumento/efeito (clique cria ponto, arraste move, clique duplo apaga, Alt desliga o ímã).
- **Session View** estilo Ableton (Tab alterna): grade de clipes por faixa e cena, lançamento sincronizado ao compasso (quantização ajustável), tocar cenas inteiras, arrastar clipes entre slots, copiar clipes do arranjo para a sessão e cenas da sessão para o fim do arranjo, "Voltar ao arranjo". Ações seguintes por clipe (botão direito no slot > Depois de tocar): depois de alguns loops ou compassos, toca o próximo, um qualquer, outro do grupo, para ou volta ao arranjo, com uma segunda ação sorteada quando quiser; o cabeçalho da faixa monta a coluna em sequência ou em ordem aleatória.
- **Launchpad e Push na Session View**: ligue um Launchpad X, Mini MK3 ou Pro MK3, ou um Push 2 ou 3, e ele vira o lançador de clipes. Os pads são os slots (uma coluna por faixa, uma linha por cena) e acendem na cor da faixa, pulsando em verde enquanto tocam e piscando enquanto esperam o compasso. Os botões do lado lançam as cenas, as setas movem o quadro de 8x8 (que aparece em laranja na tela) e, no Push, Play, Stop Clip e Metrônomo funcionam. As notas desses controladores não vão para as faixas. Feito a partir dos protocolos MIDI publicados pela Novation e pela Ableton; ainda não foi testado com o aparelho na mão.
- **Ableton Link** (botão Link na barra): toca no mesmo andamento e na mesma batida que outros apps e aparelhos na mesma rede (Live, Bitwig, Traktor, apps de celular, outro Imp). O botão mostra quantos estão conectados; mudar o andamento muda para todos. Botão direito: play e stop juntos com os outros (ligado por padrão). O Imp lembra se o Link estava ligado.
- **Áudio no andamento (warp)**: loops importados são detectados (BPM pelo nome ou por análise) e passam a seguir o BPM do projeto sem mudar a altura. Na aba Áudio: BPM de origem (detectar, /2, x2), transpor ±24 semitons, ganho, fades, repetir, tocar ao contrário e qualidade do algoritmo (Signalsmith ou SoundTouch).
- **Navegador de sons** (tecla B): pastas de sons (kit do Imp, Música, Downloads ou qualquer pasta), clique para ouvir, arraste para uma faixa ou um slot da Session View, clique duplo adiciona à faixa selecionada.
- **Biblioteca de sons** (aba Biblioteca do navegador): 151 sons feitos pelo próprio Imp (CC0) e as suas pastas, com busca por nome, categoria, BPM e tom ("808 c#", "loop 90"), filtros, favoritos e prévia dos loops no andamento do projeto.
- **Manual e tutoriais** (Ajuda > Manual, F1): o manual inteiro dentro do app, com busca, e tutoriais passo a passo que apontam onde clicar (primeira batida, melodia, loop da biblioteca, mixar e exportar).
- **Assistente de produção (IA, opcional)** (Ajuda > Assistente de produção): um chat com o Claude, usando a sua chave da API da Anthropic, que lê o projeto e faz o que você pede (batidas, linhas de baixo, efeitos, mixer, sons da biblioteca) em um passo de desfazer.
- **Português e inglês**: a interface e o manual seguem a língua do sistema; Arquivo > Idioma / Language troca. Outras línguas entram com uma tabela de tradução (veja o CHANGELOG).
- **Importar MIDI** (.mid): arraste para uma faixa de instrumento ou use Arquivo > Importar.
- **Faixas de retorno** (reverb, delay ou chorus compartilhados): botão "+ Retorno" no mixer; cada faixa ganha um knob de envio (A, B...). O projeto de exemplo já vem com um retorno de reverb.
- **Mixer** com volume, pan, mute, solo e medidores por faixa e no master.
- **Sidechain**: "+ Efeito > Compressor com sidechain" faz uma faixa abaixar quando outra toca (o bumbo abaixando o baixo); qualquer compressor tem a escolha "Sidechain".
- **Piano roll com controles**: a faixa de baixo edita velocidade, pitch bend, modulação, expressão, sustain, volume, pan ou brilho (CC74); desenhe com o mouse, botão direito apaga. Quantizar com força de 50% ou com swing (54% a 71%, 66% é tercina). O sampler do Imp responde a pitch bend (±2 semitons) e ao pedal de sustain.
- **Escala, notas de outras faixas e MPE no piano roll**: escolha o tom e a escala da música (12 escalas) e as notas fora dela ficam escuras, notas novas caem nela, as setas andam pelos graus e dá para mostrar só as notas da escala ou descobrir o tom pelas notas. O botão Outras faixas mostra apagadas as notas que tocam junto. Com MPE, cada nota tem o próprio pitch, pressão e timbre: desenhe na faixa de baixo, use glide até a próxima nota ou vibrato, ou grave de um teclado MPE (Seaboard, LinnStrument, Osmose). 4OSC, Wavetable, Granular e os instrumentos do Imp tocam MPE.
- **Partitura** (aba Partitura, tecla 8, ou botão direito num clipe MIDI > Ver partitura): o clipe aparece como partitura de verdade, com clave de sol, de fá, piano em duas pautas ou bateria, armadura do tom da música (ou do tom descoberto pelas notas), figuras e pausas que mostram o tempo, ligaduras, colchetes por tempo e acidentes. Clique na pauta para escrever com a figura escolhida (semibreve a semicolcheia, com ponto); setas mudam a nota pelo tom, Shift muda a oitava e Delete apaga. "Faixa inteira" mostra todos os clipes da faixa. Exporta PDF para imprimir e MusicXML (do clipe ou da música inteira) para MuseScore, Sibelius, Finale e Dorico; Arquivo > Importar partitura traz um MusicXML (ou .mxl) como faixas com o instrumento certo. Desenhada com a fonte Bravura.
- **Marcadores, andamento e fórmula de compasso**: a faixa de cima da régua guarda marcadores de seção (dois cliques ou tecla K cria; arraste para mover; botão direito repete a seção em loop) e, pelo botão direito, mudanças de andamento (de uma vez ou em rampa) e de fórmula de compasso (2/4 a 7/4). PgUp/PgDn pulam entre marcadores.
- **Congelar faixa**: botão direito no nome da faixa. O instrumento e os efeitos viram áudio e param de gastar CPU; editar um clipe da faixa descongela sozinho.
- **Atalhos configuráveis**: Ajuda > Atalhos do teclado. Clique no atalho e aperte a tecla nova; se ela já era de outro comando, ele fica sem atalho. Os padrões estão na tabela abaixo.
- **Seleção de vários clipes e notas**: laço (arraste no vazio da linha do tempo; Shift + arraste no piano roll), Shift ou Cmd/Ctrl + clique, Cmd/Ctrl + A. Mover, copiar, recortar, colar na agulha, duplicar e apagar tudo de uma vez; no piano roll as setas movem e transpõem as notas escolhidas. Colar respeita o tipo de faixa (áudio vai para faixa de áudio). **Zoom para caber** (Z) mostra a seleção ou a música inteira.
- **Renderizar em áudio** (Cmd/Ctrl + B ou botão direito no clipe): os clipes escolhidos de uma faixa viram um WAV, com o instrumento e os efeitos, numa faixa de áudio nova logo abaixo; os originais ficam mudos.
- **Edição de áudio no arranjo**: dividir na agulha (tecla S), juntar com o próximo clipe (Cmd/Ctrl+J; áudios diferentes viram um arquivo só), alças de fade nos cantos dos clipes, crossfade automático onde dois clipes se sobrepõem, normalizar e fades curtos pelo botão direito.
- **Edição de trechos no editor de áudio** (aba Áudio): arraste na forma de onda para selecionar um trecho e use Cortar (junta o resto), Silenciar (deixa o espaço vazio), Só a seleção, -3/+3 dB, Normalizar ou Inverter. Tudo sem estragar o arquivo original e com desfazer.
- **Remover silêncios**: corta as partes quietas de um clipe (voz, podcast, tomadas longas).
- **Esticar clipe**: segure Ctrl (Cmd no Mac) e arraste a borda direita de um clipe de áudio para esticar ou encolher o som sem mudar a altura.
- **Quantizar áudio**: botão direito no clipe (ou "Quantizar áudio..." na aba Áudio) > Nas batidas de 1/4, 1/8 ou 1/16. O clipe é cortado em cada batida e cada pedaço vai para a grade, sem esticar nada, então os ataques caem exatamente no tempo.
- **Salvar com todos os sons** (Arquivo): copia para a pasta "<projeto> - áudio" os sons que estavam em outras pastas (Downloads, outro HD...), para mover o projeto ou mandar para outra pessoa.
- **Plugins mais seguros**: a busca de plugins roda num processo separado; um plugin que fez o Imp fechar ao carregar fica desligado (Plugins > Plugins desligados liga de novo), e depois de um fechamento inesperado dá para recuperar o trabalho sem plugins de terceiros.
- **Recuperação após travar**: enquanto houver alterações não salvas, o Imp guarda uma cópia a cada minuto; se ele fechar sem salvar, na próxima abertura oferece recuperar o trabalho.
- **Grupos de faixas**: botão direito no nome da faixa > "Agrupar com a faixa de baixo" (ou "Mover para o grupo"). O grupo soma as faixas num bus com volume, pan, mudo/solo e efeitos próprios (clique no canal do grupo no mixer e use "+ Efeito").
- **MIDI learn**: botão direito em qualquer knob de efeito/instrumento, fader ou pan > "Aprender MIDI" e mova um knob do controlador. O mapeamento fica salvo no projeto.
- **Arpejador e Acordes** (+ Efeito > Efeitos MIDI): o arpejador toca as notas de um acorde segurado no tempo da música (sobe, desce, sobe e desce, aleatório; 1/4 a 1/32; até 4 oitavas); o gerador de acordes transforma cada nota num acorde, no tom escolhido ou num formato fixo, com dedilhado.
- **Progressões prontas** (Piano roll > Acordes): Pop, Emotivo, Anos 50, Jazz, Sombrio, Reggaeton e outras, em qualquer tom, com condução de vozes suave e baixo.
- **Grooves de bateria** (Step sequencer > Grooves): Pop/Rock, House, Trap, Boom bap, Reggaeton, Breakbeat, Drum and bass e Lo-fi.
- **Loops do Imp** no navegador: loops de bateria em WAV e MIDI e progressões em MIDI, gerados pelo app, prontos para arrastar.
- **26 presets** no sintetizador 4OSC (piano elétrico, sino, cordas, sub grave, acid, metais, pads, baixo reese, pluck house, chiptune, lead gritante, riser de ruído, synth anos 80...).
- **Limiter no master** (botão Limiter no mixer, ligado em projetos novos): segura os picos em -0,3 dB para a música soar alta sem distorcer. Também dá para pôr um Limiter em qualquer faixa.
- **Afinador de voz** (+ Efeito > Afinador (voz)): corrige a voz para a nota mais perto no tom e escala escolhidos (cromática, maior, menor, pentatônicas, blues). Velocidade 0 dá o efeito robótico tipo "auto-tune"; valores maiores corrigem de forma natural. O medidor mostra a nota que ele ouve e para onde vai.
- **Editor de afinação** (aba Afinação, ou botão direito num clipe de áudio > Editar afinação): mostra cada nota cantada como um bloco sobre o teclado, com a curva de afinação. Arraste uma nota para cima ou para baixo (encaixa nos semitons; com Alt, livre em cents), dê duplo clique para pôr na nota certa, corrija tudo na escala com a força que quiser e achate o vibrato. Arraste no vazio para escolher várias notas; Delete desfaz as mudanças delas. O arquivo original nunca é alterado: cada edição gera um áudio novo e "Voltar ao original" desfaz tudo.
- **Cadeia de voz pronta** (+ Efeito > Cadeia de voz pronta): Voz pop, Voz rap ou Podcast/fala põem noise gate, equalizador, compressor, de-esser (e saturação ou reverb, conforme o estilo) já ajustados. Trocar de estilo substitui a cadeia sem mexer nos seus outros efeitos. O modelo "Música com voz" já vem com a Voz pop.
- **De-esser e noise gate**: o de-esser abaixa só o chiado de "s", "x" e "ch" acima da frequência escolhida (com "Ouvir o chiado" para achar o ponto certo); o gate silencia respiração e ruído da sala entre as frases, abrindo rápido e fechando suave.
- **Aba Master**: loudness como os serviços de streaming medem (LUFS integrado, curto prazo, momentâneo e pico, ITU-R BS.1770) e o espectro do que sai do master. **Masterizar** escuta a mixagem e põe no master um EQ suave (equilíbrio de graves e agudos), um compressor de cola e o limiter, até a música chegar na meta escolhida: Spotify/YouTube/Deezer (-14 LUFS), Apple Music (-16), forte para clube/SoundCloud (-9) ou podcast (-16). "Tirar masterização" desfaz.
- **Surround e Atmos** (aba Master > Formato): mixe em **5.1**, **7.1** ou **imersivo 7.1.4** (as caixas do Dolby Atmos, com quatro no teto). Cada faixa ganha um card **Surround** no fim da cadeia: arraste o som pela sala vista de cima, com largura (onde ficam o lado esquerdo e o direito), tamanho (de um ponto à sala inteira), altura e quanto do grave vai para o subwoofer (LFE, corte em 120 Hz). Tudo isso é automatizável e dá para mover com o LFO. O panner guarda a potência em qualquer posição, e na posição inicial o som fica igual ao estéreo. Envios para retornos continuam estéreo, e cada retorno também tem o seu lugar (reverbs já vêm enchendo a sala). Para ouvir enquanto mixa: **fones de ouvido (binaural)**, com o atraso e a sombra da cabeça para cada caixa, **estéreo (downmix)** ou **uma saída por caixa** numa interface com canais suficientes. O medidor de loudness (pesos do BS.1770, LFE fora), o limiter (ligado em todas as caixas) e o Masterizar trabalham em todas as caixas; o EQ e o compressor do master, que são só estéreo, ficam desligados no surround e voltam ao voltar para estéreo. A exportação sai com **um canal por caixa** (WAV com a máscara de canais certa; FLAC até 7.1), ou dobrada em estéreo ou fones; stems saem com um canal por caixa.
- **Master Dolby Atmos (ADM BWF)**: Arquivo > Exportar master Dolby Atmos, num projeto surround. Em vez de canais de caixa, cada faixa vira **objetos de áudio** (o lado esquerdo e o direito, ou um só quando a faixa está estreita) com o lugar dela na sala, e com o movimento quando a posição está automatizada (a cada 10 ms). Sai um WAV BW64 de 48 kHz e 24 bits com os metadados ADM (ITU-R BS.2076) e o chunk chna, no perfil "Atmos Master ADM" da Dolby (até 118 objetos), para abrir no Dolby Atmos Renderer ou mandar para distribuidoras que aceitam Atmos. O envio para o LFE não entra (objetos não levam LFE) e o Imp avisa quando alguma faixa usa.
- **Fatiar loops em pads**: botão direito num clipe de áudio > Fatiar em pads (nas batidas, a cada 1/8 ou a cada 1/16). Cada fatia vira um pad de uma nova faixa de bateria (C1, C#1, D1...) e um clipe MIDI toca as fatias na ordem, então soa igual ao loop até você mexer nas notas: reordene, repita, apague ou toque os pads no teclado. O clipe original fica mudo (botão direito > Clipe mudo para ouvir de novo).
- **Áudio para MIDI**: botão direito num clipe de áudio > Converter para MIDI. "Melodia" (voz, baixo, assobio, solo) cria uma faixa de instrumento com as notas; "Bateria" (beatbox, loop) cria uma faixa de bateria com bumbo, caixa e chimbal no lugar das batidas.
- **Separar stems com IA**: botão direito num clipe de áudio > Separar stems (IA). A música vira até 4 faixas novas, voz, bateria, baixo e o resto, num grupo e alinhadas com o clipe original, que fica mudo. Usa o [Demucs](https://github.com/facebookresearch/demucs) (htdemucs, da Meta) pelo [demucs.cpp](https://github.com/sevagh/demucs.cpp), rodando no seu computador: a música não vai para lugar nenhum. O modelo (84 MB) é baixado na primeira vez.
- **Teclado MIDI**: qualquer teclado USB/MIDI toca a faixa selecionada; também há um teclado na tela (dá para tocar com o teclado do computador).
- **Gravação** de MIDI e áudio nas faixas armadas (botão R da faixa + Gravar). Várias faixas armadas gravam juntas (banda, bateria com vários microfones), cada faixa de áudio da sua entrada: o botão "→ entrada" embaixo do nome escolhe a entrada (cada canal sozinho em mono, ou pares em estéreo) e se você ouve a entrada pelo Imp (automático enquanto armada, sempre ou nunca). **Contagem** de 1 ou 2 compassos antes de gravar no ▾ ao lado de Gravar.
- **Punch in/out e tomadas**: com Punch (tecla P) só o trecho marcado na régua é gravado. Gravando com o loop ligado, cada volta vira uma tomada do mesmo clipe (ou, para MIDI, as notas se somam no modo overdub, no ▾ ao lado de Gravar). Escolha a tomada no menu do clipe; para montar o melhor take (comping), divida o clipe (S) e escolha uma tomada para cada pedaço.
- **Transporte**: play, stop, gravar, loop (arraste na régua), metrônomo, BPM.
- **Salvar e abrir** projetos (`.impdaw`), desfazer/refazer, arquivos recentes.
- **Exportar** a música inteira ou só o loop (Arquivo > Exportar): WAV ou FLAC 24 bits, OGG, MP3 (se o [LAME](https://lame.sourceforge.io) estiver instalado, ex.: `brew install lame`), normalizar o volume ou mirar uma **meta de loudness** (o Imp mede e ajusta até chegar nela, com os picos abaixo do teto), **stems** (uma faixa por arquivo, com os retornos em arquivos próprios) e **MIDI** (uma faixa MIDI por instrumento, bateria no canal 10).

## Baixar

As versões prontas ficam em [Releases](https://github.com/jpmvale/imp-daw/releases) (`Imp-macOS.zip`, `Imp-Windows.zip`, `Imp-Linux.tar.gz`), e as novidades de cada uma estão em [CHANGELOG.md](CHANGELOG.md). A partir da 0.3.0, o Imp avisa quando sai uma versão nova e se atualiza sozinho (**Ajuda > Procurar atualizações**). Cada envio para `main` também gera os apps na aba **Actions** do GitHub (artefatos `Imp-macOS`, `Imp-Windows`, `Imp-Linux`).

- **macOS** (Apple Silicon e Intel): o app ainda não é assinado pela Apple. Na primeira vez, abra o `Imp.app`. Quando o macOS bloquear, vá em Ajustes do Sistema > Privacidade e Segurança e clique em **Abrir Mesmo Assim**. Outra opção é rodar `xattr -dr com.apple.quarantine /caminho/para/Imp.app`.
- **Windows**: descompacte e abra o `Imp.exe`. Se o SmartScreen avisar, clique em **Mais informações > Executar assim mesmo**. Com uma interface de áudio, escolha **ASIO** em Arquivo > Configurações de áudio e MIDI para ter pouca latência ao tocar um teclado MIDI ou gravar (sem interface, o ASIO4ALL também funciona).
- **Linux**: descompacte e rode `./instalar.sh` na pasta `Imp-Linux` para pôr o Imp no menu de aplicativos, ou abra o `Imp` direto.

## Compilar

Requisitos: CMake 3.22+, um compilador C++20 e Git.

- **macOS**: Xcode (ou as Command Line Tools) e, de preferência, Ninja (`brew install cmake ninja`).
- **Windows**: Visual Studio 2022 com "Desenvolvimento para desktop com C++". Para ter ASIO, descompacte o [ASIO SDK da Steinberg](https://www.steinberg.net/developers/) (GPLv3) em `libs/asiosdk` (ou passe `-DIMP_ASIO_SDK=<pasta>`); sem ele o build usa só WASAPI.
- **Linux**: veja a lista de pacotes em `.github/workflows/build.yml`.

```sh
git clone https://github.com/jpmvale/imp-daw.git
cd imp-daw
git config --global url."https://github.com/".insteadOf "git@github.com:"   # o JUCE é submódulo via SSH
git submodule update --init --recursive --depth 1

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

O app fica em `build/Imp_artefacts/Release/` (`Imp.app` no Mac, `Imp.exe` no Windows). A primeira compilação leva alguns minutos por causa do JUCE e do Tracktion.

Testes automáticos (sem interface, renderizam áudio de verdade):

```sh
./build/ImpTests_artefacts/Release/ImpTests
```

Teste da interface (abre a janela, passa pelas abas, faz laço, copiar/colar, arrastar, notas e renderizar, e salva uma foto de cada tela na pasta dada; sai com 0 se tudo deu certo):

```sh
IMP_UI_SELFTEST=telas IMP_NO_WELCOME=1 ./build/Imp_artefacts/Release/Imp   # Linux sem tela: xvfb-run -a ...
```

## Atalhos

| Tecla | Ação |
| --- | --- |
| Espaço | Tocar / pausar |
| Home | Voltar ao início |
| R | Gravar |
| P | Punch in/out |
| K | Marcador de seção na agulha |
| PgUp / PgDn | Marcador anterior / próximo |
| L | Loop |
| M | Metrônomo |
| 1 a 8 | Abas: piano roll, step sequencer, áudio, mixer, instrumento e efeitos, afinação, master, partitura |
| Cmd/Ctrl + Z, Shift + Z | Desfazer, refazer |
| Cmd/Ctrl + C, X, V | Copiar, recortar, colar na agulha (clipes no arranjo, notas no piano roll) |
| Cmd/Ctrl + A | Selecionar todos os clipes (ou todas as notas no piano roll) |
| Cmd/Ctrl + D | Duplicar a seleção logo depois dela |
| Cmd/Ctrl + B | Renderizar os clipes em áudio numa faixa nova |
| Z | Zoom para caber (seleção ou música inteira) |
| Delete | Apagar os clipes ou notas selecionados |
| Cmd/Ctrl + S, O, N | Salvar, abrir, novo |
| Cmd/Ctrl + E | Exportar WAV |
| Cmd/Ctrl + T | Nova faixa |

Na linha do tempo, arraste no vazio para selecionar vários clipes com um laço, e Shift ou Cmd/Ctrl + clique soma ou tira um clipe da seleção; arrastar um deles move todos juntos. No piano roll, Shift + arrastar no vazio faz o laço e Shift + clique soma notas. Segure Alt para mover sem o ímã da grade. Ctrl/Cmd + roda do mouse dá zoom.

## Estrutura

```
src/model   Projeto, faixas, clipes, kit de bateria, presets (sem interface; testado em tests/)
src/ui      Interface: transporte, linha do tempo, piano roll, step sequencer, mixer, efeitos
tests       Testes que criam projetos, renderizam WAV e conferem o resultado
            (com IMP_TEST_AUDIO=JACK e `jackd -d dummy` também testam a reprodução ao vivo)
libs        Tracktion Engine (submódulo), que traz o JUCE; Eigen (submódulo) e demucs.cpp,
            que rodam a separação de stems; Ableton Link (submódulo)
web         Imp LITE: a versão do navegador (TypeScript, Vite, Web Audio)
```

## Imp LITE (no navegador)

A pasta `web/` tem uma versão leve do Imp que roda no navegador, sem instalar nada: a mesma tela de boas-vindas com os 10 estilos, os 25 instrumentos do Imp (gerados no próprio navegador), os 26 presets do sintetizador, os 4 kits e os 12 grooves, acordes no piano roll, reverb, aba Master (loudness em LUFS, espectro e Masterizar) e exportação em WAV mirando uma meta de loudness. Ela abre e salva arquivos `.impdaw`: um projeto começado no navegador abre no app completo com os mesmos instrumentos, kit, envios de reverb, loop e master, e vice-versa. Ela também grava voz e toca clipes de áudio, tem os pads, o groove pool, as ferramentas de MIDI e os efeitos novos do app; editar afinação fica no app.

```bash
cd web
npm install
npm run dev      # abre em http://localhost:5173
npm test
```

A cada push na `main`, o GitHub Actions testa e publica a versão web no GitHub Pages.

### Colaboração ao vivo

O botão **Colaborar** cria uma sala e um link de convite. Quem abrir o link edita o mesmo projeto ao vivo, e cada pessoa ouve a música no próprio computador. Cada um aparece com uma cor: dá para ver quem está na sala, o clipe que cada um está editando e onde cada um está tocando. Desfazer (Ctrl/Cmd+Z) desfaz só as suas mudanças.

Não há servidor do Imp: os navegadores se encontram por relays públicos do Nostr, que só veem o aperto de mão criptografado (a senha é o nome da sala, que vai no link), e depois conversam direto por WebRTC ([Trystero](https://github.com/dmotz/trystero)). O projeto é um documento [Yjs](https://yjs.dev), então edições ao mesmo tempo nunca brigam. Cada navegador guarda uma cópia da sala e a reabre na hora. Redes muito fechadas (algumas empresas e escolas) podem bloquear a conexão direta.

Para testar a colaboração localmente sem a internet, rode um relay Nostr na sua máquina e abra `http://localhost:5173/?relay=ws://localhost:7777` (o parâmetro só vale no modo de desenvolvimento).

## Próximos passos

- Servidor opcional para a colaboração (salas que ficam guardadas e funcionam em qualquer rede)
- Assinatura do app no Mac

## Licença

Imp é distribuído sob a [GNU AGPL v3](LICENSE.md). O JUCE é usado sob a AGPLv3 e o Tracktion Engine sob a GPLv3, ambas compatíveis. O demucs.cpp (MIT), o Eigen (MPL2), os pesos do Demucs (MIT) e o Ableton Link (GPLv2 ou posterior) também são compatíveis. A fonte musical Bravura, da Steinberg, vem com o app sob a SIL Open Font License 1.1 (resources/fonts/Bravura-OFL.txt).
