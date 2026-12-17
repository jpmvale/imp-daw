# Getting started

The Imp opens on the **welcome screen**. Pick a template to start with something playing: the **Beat** styles (trap, boom bap, funk carioca, lo-fi, house) and the **Song with vocals** styles (pop, ballad, sertanejo, R&B, pop rock) come with drums, instruments and the loop on. **Empty** starts from scratch. The screen comes back with **Help > Welcome screen**.

The window has four parts:

- **Top bar**: Play, Stop, Record, the song position, the **BPM** (tempo), Link, Loop, Punch, Metronome, **Arrange / Session** and the CPU meter.
- **Browser** (on the left, key **B**): the sound library and the computer's folders.
- **Arrangement**: the tracks and clips on the timeline.
- **Bottom tabs**: Piano roll, Step sequencer, Audio, Mixer, Instrument and effects, Tuning, Master and Score (keys **1** to **8**). They show the selected track or clip.

**Space** plays and stops. **Cmd/Ctrl + Z** undoes, and **Edit > Undo history** goes back to any step. To learn by doing, open **Help > Tutorials**.

# Tracks and clips

**+ Track** (above the track list) creates a track: instrument (synthesizer), drums (step sequencer), sampler, 808 bass, wavetable, granular, one of the Imp instruments (piano, strings, guitar...), audio, or a return with reverb or delay.

On the timeline:

- **Double-click** a track to create a clip; drag to move it and pull its right edge to change its length. Alt turns off the grid magnet.
- Drag on empty space to select several clips with a **lasso**; Shift or Cmd/Ctrl + click adds a clip to the selection.
- **Cmd/Ctrl + C, X, V** copy, cut and paste at the playhead; **Cmd/Ctrl + D** duplicates; **Delete** deletes; **S** splits at the playhead.
- **Z** zooms to fit; Ctrl/Cmd + mouse wheel zooms.
- **Right-click** a clip for the rest: render to audio, slice to pads, convert to MIDI, separate stems, mute clip and more.

Each track has **M** (mute), **S** (solo), **R** (arm for recording) and **A** (automation). Right-click the track name to freeze, group, change the color or delete it.

**Markers**: the **K** key puts a section marker at the playhead (chorus, verse...). Right-click the ruler to change the tempo or the time signature from that point.

# Piano roll

The piano roll (key **1**) edits the notes of the selected MIDI clip.

- **Click** to create a note; drag to move it; the right edge changes its length; right-click or double-click deletes it.
- **Shift + drag** on empty space selects several notes; the arrow keys move and transpose the selected notes.
- The **grid** goes from 1/4 to 1/32, with triplets. **Quantize** puts the notes on the grid, with strength or swing.
- The lane at the bottom edits **velocity**, pitch bend, modulation, sustain and other controls. Draw with the mouse; right-click erases.
- **Scale**: choose the song's key and scale and the notes outside it turn dark. New notes land on the scale.
- **Chords**: ready-made progressions (Pop, Emotional, Jazz, Dark...) in any key.
- **Tools**: humanize, strum, flam, arpeggiate, mirror, legato and **Generate ideas** (rhythms and melodies in the scale). Each click gives a new idea.
- **Groove**: the clip plays with swing or with the feel of a style, without moving the notes.

The keyboard at the bottom of the window plays the selected track, with the mouse or the computer keyboard. A USB MIDI keyboard also plays the selected track.

# Drums and step sequencer

A drum track has a kit (Electronic, Acoustic, 808 or Lo-fi) and step clips. In the **Step sequencer** (key **2**):

- Click the squares to turn steps on; drag to paint several. The **mouse wheel** changes a step's strength.
- Choose 8, 16 or 32 steps. **Beats** has ready-made rhythms (pop/rock, house, trap, boom bap, funk carioca, reggaeton...).
- **Humanize** varies each step's strength a little. **Groove** adds swing or the feel of a style.
- Drag a sound from the library onto a row to change its sound, or onto **+ Sound** to add a row.
- The **...** of each row has volume, pan, tuning, choke group (the closed hi-hat cuts the open one) and whether the sound plays to the end.

To play the drums from a keyboard, use the piano roll: each note is a pad (kick on C1, snare on D1...).

# Sound library

The Browser's **Library** tab has the Imp's sounds and the folders you choose.

- **Search** by name, category, BPM and key at the same time: "kick", "808 c#", "loop 90", "Am". English and Portuguese both work, with or without accents.
- Filter by **category** (kick, snare, hi-hat, 808, bass, chords, FX...) and by **type** (one-shots, loops or MIDI).
- **Click** a sound to hear it. With **In tempo** on, loops preview at the project's BPM, without changing the pitch.
- **Drag** it onto a track, a Session View slot or a step sequencer row. **Double-click** adds it to the selected track. Loops follow the song's tempo.
- The **star** marks favorites; the ★ button shows only them.
- **+ Folder** adds a folder of your own sounds to the library. The Imp guesses the category, BPM and key from the names of the files and folders. The files stay where they are.

The Imp's 151 sounds are made by the app itself and are free for any use (CC0). The **Folders** tab shows the computer's files, folder by folder.

# Audio

Drag an audio file onto a track or use **File > Import audio or MIDI**. Loops (with "loop" or a BPM in the name, or with a clear rhythm) follow the song's BPM without changing the pitch.

In the **Audio** tab (key **3**), with an audio clip selected:

- Source BPM (detect, /2, x2), transpose, gain, fades, repeat and reverse.
- **Warp**: markers that pin a moment of the sound to a beat. Double-click to create a marker; drag it to another beat. **Warp to grid** fixes the timing of a whole recording.
- Drag on the waveform to choose a range and use **Cut**, **Mute**, **Normalize** or **Reverse**. The original file never changes.
- **Clip envelope**: volume, pan or any effect knob drawn inside the clip.

Right-click an audio clip for **Quantize audio**, **Remove silences**, **Slice to pads**, **Convert to MIDI** (melody or drums), **Edit tuning** and **Separate stems (AI)**, which splits a song into vocals, drums, bass and the rest, on your computer.

# Instruments

Select the track and open the **Instrument and effects** tab (key **5**).

- **4OSC**: the basic synthesizer, with 26 presets (pads, basses, leads, plucks...).
- **Sampler**: any sound played on the keyboard, with root note, loop, envelope and glide.
- **Wavetable**: two oscillators with morphing wavetables, unison and a filter.
- **Granular**: plays a sound as a cloud of grains.
- **Imp instruments**: 25 sampled instruments (grand piano, electric piano, strings, acoustic guitar, electric guitar, bass, flute, brass, choir, marimba...), made by the app itself.
- **808 bass**: a mono sampler with glide.

Turn knobs with the mouse; double-click goes back to the default value. Right-click a knob for MIDI learn and to modulate it with an LFO or a macro.

# Effects

**+ Effect** in the Instrument and effects tab opens the effects by category: EQ and filters, Dynamics, Space, Modulation, Color and lo-fi, Vocals and Tools. Drag the cards to change their order.

- **Equalizer**: drag the points on the graph; **Spectrum** shows the sound behind the curve.
- **Compressor**, **Multiband (OTT)**, **Transient shaper**, **Limiter**, **Noise gate** and **De-esser**.
- **Imp reverb**, **Convolution reverb** (real rooms), **Delay**, **Chorus**, **Phaser**, **Auto filter**, **Auto pan**, **Saturation**, **Lo-fi** and **Vocoder**.
- **Ready-made vocal chain**: pop vocals, rap vocals or podcast, already set up.
- **Sidechain**: the compressor ducks one track when another plays (the kick ducking the bass).
- **Racks**: several chains side by side, with 8 macros.
- **+ LFO**: moves any knob of the track in time with the song.

**Automation**: the track's **A** button opens a lane where you draw the curve of the volume, pan or any knob. Click creates a point, drag moves it, double-click deletes it.

# Recording

1. Choose the input in **File > Audio and MIDI settings** (on Windows, prefer ASIO).
2. On an audio track, choose the input with the **→ Choose input** button under the name.
3. Arm the track with **R** and press **Record** (key **R**).

For MIDI, arm an instrument track and play the MIDI keyboard. The **▾** next to Record has the **count-in** (1 or 2 bars) and the MIDI mode (replace or overdub).

With **Punch** (key **P**) only the range marked on the ruler is recorded. Recording with the loop on, each pass becomes a **take**: pick the best one in the clip's menu, or split the clip (**S**) and pick a take for each part.

To fix the pitch of a vocal, use the **Vocal tuner** effect or the **Tuning** tab, where each sung note becomes a block you can drag.

# Session View

**Tab** (or the **Session** button) switches between the arrangement and the Session View, the Ableton-style clip grid: one column per track and one row per scene.

- A slot's **triangle** plays the clip; it starts on the next bar.
- The **scene** button plays the whole row.
- Double-click an empty slot to create a clip; drag to move (Alt copies).
- Right-click the slot > **After playing**: what comes next (the next clip, any clip, stop...).
- **Back to arrangement** stops the session clips.

Launchpad and Push become clip launchers when connected.

# Mixer and master

In the **Mixer** tab (key **4**) each track has volume, pan, mute, solo, a meter and its CPU use. **+ Return** creates a return track (reverb, delay or chorus) and each track gets a send to it.

**Groups**: right-click the track name > Group with the track below. The group sums its tracks with its own volume and effects.

In the **Master** tab (key **7**):

- **Loudness** as streaming services measure it (LUFS) and the spectrum of what comes out.
- **Master** sets up the master (EQ, compressor and limiter) to reach a target: Spotify/YouTube (-14 LUFS), Apple Music (-16), club (-9) or podcast.
- **Format**: stereo, 5.1, 7.1 or 7.1.4 (Dolby Atmos), with a surround panner on each track.

# Exporting

**File > Export (audio, stems or MIDI)** (Cmd/Ctrl + E):

- **WAV** or **FLAC** (24 bits), **OGG** or **MP3** (with LAME installed).
- **Loudness target**: the Imp measures and adjusts until it gets there, with the peaks under the ceiling.
- **Stems**: one track per file, to mix somewhere else.
- **MIDI**: one MIDI track per instrument.

**Export only the loop range** exports what is marked on the ruler. In surround projects, **Export Dolby Atmos master** writes an ADM BWF file.

**File > Save with all sounds** copies the sounds that were in other folders next to the project, to send the project to someone else.

# Plugins

**Plugins > Scan for VST3/AU plugins** finds the plugins installed on the computer. Then they show up in **+ Effect** and in the instruments menu.

Each third-party plugin runs **isolated**, in its own process: if it crashes, only it stops, the Imp keeps playing and the plugin's card shows **Reload**. Right-click the card's title to turn isolation on or off for each plugin.

A plugin that made the Imp close while loading stays turned off; **Plugins > Turned-off plugins** turns it back on.

# Production assistant (AI)

The assistant is a chat with **Claude**, by Anthropic, that reads and changes the open project. It is optional and uses **your own Anthropic API key**: each request is billed to your account.

## Getting started

1. Open **Help > Production assistant (AI)** (Cmd/Ctrl + Shift + A).
2. Click **Create a key on Anthropic's website**, create the key and paste it in the window's field.
3. Click **Save key**. It is saved on this computer only.

## What to ask for

- "Make a hip-hop beat at 90 BPM": it adds a drum track and programs the pattern.
- "Write a bass line for the synth's chords": it reads the notes and writes a new MIDI clip.
- "Put reverb on the bass and turn the drums down 3 dB": it changes effects and the mixer.
- "Find a drum loop at 90 BPM": it searches the library and puts the sound in the arrangement.
- "How do I sidechain?": it answers with what is in this manual.

Everything the assistant changes in one answer becomes **one undo step**: Cmd/Ctrl + Z takes it all back at once. Each change shows up in the chat with a ✓.

## Privacy

What you write goes to Anthropic along with what the assistant reads from the project: track names, notes, effects and sound names. Audio is never sent. **New chat** starts over, and so does opening another project.

# Shortcuts

| Key | Action |
| --- | --- |
| Space | Play / stop |
| Home | Back to the start |
| R | Record |
| P | Punch in/out |
| L | Loop |
| M | Metronome |
| K | Marker at the playhead |
| B | Show or hide the browser |
| Tab | Arrange / Session View |
| 1 to 8 | Bottom tabs |
| Z | Zoom to fit |
| S | Split at the playhead |
| Cmd/Ctrl + Z | Undo (Shift redoes) |
| Cmd/Ctrl + C, X, V, D | Copy, cut, paste, duplicate |
| Cmd/Ctrl + S, O, N | Save, open, new |
| Cmd/Ctrl + E | Export |
| Cmd/Ctrl + B | Render to audio |
| F1 | Manual |
| Cmd/Ctrl + Shift + A | Production assistant |

**Help > Keyboard shortcuts** changes any shortcut: click the shortcut and press the new key.

# Troubleshooting

**No sound**: check the output in **File > Audio and MIDI settings**, and that the track is not muted (M) or another one soloed (S).

**Delay when playing or recording**: lower the buffer in the audio settings. On Windows, use ASIO (or ASIO4ALL).

**Clicks and dropouts**: the **CPU** button shows the heaviest plugins. Freeze tracks (right-click the name) or turn on **power saving mode** in the CPU button.

**The Imp closed**: next time it opens it offers to recover your work (it keeps a copy every minute). Then it shows the crash report (the version, the system and where in the code it happened, without your songs or your files) and where it was saved. Nothing is sent: if you want to help fix it, send the file any way you like (**Show the file** opens its folder, **Copy the text** copies the report). **Help > Show the report after a crash** turns this on or off, and **Help > Open the crash reports folder** shows the latest ones.

**New version**: when it opens, the Imp checks whether a new version is out (once a day at most) and shows what changed. **Update and reopen** downloads, checks and replaces the Imp, and opens it again with your song. **Help > Check for updates** checks right away; the **Check for a new version when Imp opens** box turns the automatic check off.

**A plugin crashed**: click **Reload** on its card.

**Changing the language**: **File > Idioma / Language**; it takes effect the next time the Imp opens.
