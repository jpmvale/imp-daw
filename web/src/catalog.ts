// What the Imp library offers (names and categories only; the sounds are made in dsp.ts).
// Mirrors src/model/InstrumentLibrary.cpp and DrumKit.cpp of the desktop app.

export interface InstrumentInfo { id: string; name: string; description: string; category: string }

export const instruments: InstrumentInfo[] = [
  { id: 'piano', name: 'Piano', description: 'Piano de cauda, do grave ao agudo', category: 'Teclas' },
  { id: 'piano-eletrico', name: 'Piano elétrico', description: 'Piano elétrico de palhetas, macio e com brilho', category: 'Teclas' },
  { id: 'orgao', name: 'Órgão', description: 'Órgão de drawbars, com clique de tecla', category: 'Teclas' },
  { id: 'cravo', name: 'Cravo', description: 'Cravo barroco, dedilhado e brilhante', category: 'Teclas' },
  { id: 'sanfona', name: 'Sanfona', description: 'Acordeão com palhetas abertas (musette)', category: 'Teclas' },
  { id: 'cordas', name: 'Cordas', description: 'Naipe de cordas sustentado', category: 'Cordas' },
  { id: 'pizzicato', name: 'Cordas pizzicato', description: 'Cordas beliscadas, curtas e leves', category: 'Cordas' },
  { id: 'harpa', name: 'Harpa', description: 'Harpa de concerto, notas longas', category: 'Cordas' },
  { id: 'violao', name: 'Violão', description: 'Violão de nylon dedilhado', category: 'Violões e guitarras' },
  { id: 'guitarra', name: 'Guitarra limpa', description: 'Guitarra elétrica sem distorção', category: 'Violões e guitarras' },
  { id: 'guitarra-distorcida', name: 'Guitarra distorcida', description: 'Guitarra com drive, para riffs e power chords', category: 'Violões e guitarras' },
  { id: 'cavaquinho', name: 'Cavaquinho', description: 'Cavaquinho brilhante, para samba e choro', category: 'Violões e guitarras' },
  { id: 'baixo', name: 'Baixo elétrico', description: 'Baixo tocado com os dedos', category: 'Baixos' },
  { id: 'contrabaixo', name: 'Contrabaixo', description: 'Contrabaixo acústico, para jazz e bossa', category: 'Baixos' },
  { id: '808', name: 'Baixo 808', description: 'O grave do trap e do funk, com glide', category: 'Baixos' },
  { id: 'flauta', name: 'Flauta', description: 'Flauta transversal com sopro e vibrato', category: 'Sopros e vozes' },
  { id: 'metais', name: 'Metais', description: 'Naipe de metais que abre o brilho no ataque', category: 'Sopros e vozes' },
  { id: 'sax', name: 'Saxofone', description: 'Sax tenor com sopro e vibrato', category: 'Sopros e vozes' },
  { id: 'coral', name: 'Coral', description: 'Vozes cantando "aah"', category: 'Sopros e vozes' },
  { id: 'marimba', name: 'Marimba', description: 'Marimba de madeira', category: 'Percussão melódica' },
  { id: 'vibrafone', name: 'Vibrafone', description: 'Vibrafone com tremolo do motor', category: 'Percussão melódica' },
  { id: 'caixinha', name: 'Caixinha de música', description: 'Caixinha de música delicada', category: 'Percussão melódica' },
  { id: 'kalimba', name: 'Kalimba', description: 'Kalimba de lâminas, tocada com o polegar', category: 'Percussão melódica' },
  { id: 'glockenspiel', name: 'Glockenspiel', description: 'Lâminas de metal, agudo e cristalino', category: 'Percussão melódica' },
  { id: 'steel-drum', name: 'Steel drum', description: 'Tambor de aço caribenho', category: 'Percussão melódica' },
  { id: 'sinos', name: 'Sinos', description: 'Sinos tubulares, longos', category: 'Percussão melódica' },
];

export const categories = [...new Set (instruments.map (i => i.category))];

export const instrumentInfo = (id: string) => instruments.find (i => i.id === id);

export const kits: { id: string; name: string }[] = [
  { id: 'eletronico', name: 'Eletrônico' }, { id: 'acustico', name: 'Acústico' },
  { id: '808', name: '808' }, { id: 'lofi', name: 'Lo-fi' },
];

export const kitName = (id: string) => kits.find (k => k.id === id)?.name ?? 'Eletrônico';
