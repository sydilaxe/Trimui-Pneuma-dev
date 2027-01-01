# Pneuma 0.17.0
Breath, for the TrimUI Brick, Hammer and Brick Pro on MustardOS. Earlier versions have been played on a Brick; **what is new since 0.9 has not.**

Two areas; R1 goes from one to the other.

| | |
|---|---|
| **MPE / WIND** | One engine or two, played by breath: DM48X, DH-100, or keys. Breath is CC 2, CC 11 or aftertouch, whichever arrives; until one does, velocity blows. Turn *One note, slurred* off for chords from a one-channel controller; MPE and a DM48X with a channel for each hole play chords as they are |
| **MIC** | A synthesis effect driven by an acoustic sound (a harmonica, a wind, a voice, a field recording), and MIDI from what it hears |

Each area opens on **icons**, one for each page: MIX, GRAINS, FILTER and so on. Which there are goes by the engines chosen; a second engine adds its own, in violet, and ROUTING. The buttons are those of [BrickIO's standard](https://github.com/sydilaxe/brickio-dev/blob/main/docs/controls.md):

| | |
|---|---|
| **Arrows** | move: among the icons, and in a page along its upright sliders. Past the side is the next page. **Up** from the first row goes to the pages' names: there left and right go a page at a time (held, they run along; past the end is the other end), and down or A goes back to the sliders, to the one you were on |
| **A** | selects: opens a page, then the details of a setting: what it does and, in the synthesis, what moves it (*Moved by*: loudness, breath, brightness, the middle's brightness, the two formants, S sounds, voiced or not, the note, hollowness, roughness, a slow wave, the envelope follower or an LFO; *How far*) |
| **X / B** | change a value up / down. Held, they go on, and faster. With **L2** held: fine steps. With **R2**: big ones |
| **L2 + Y** | puts back the usual value. Y by itself does nothing |
| **F1** or **F2** | a phrase: record, play round, live again |
| **SELECT** | a tap goes back: from the details to the page, to the icons. Held: the presets |
| **L1** held | freezes the mic's sound |
| **START** | silence |
| **MENU** | a tap leaves. Held: the audio settings |

On a page the note you play is at the top left, and the line under it your level and what goes out. The foot has the whole name, value and purpose of the slider you are on. An orange line beside a slider is how far something moves it.

Top right is how much of its time the sound is taking: over 70% turns orange, so take voices or *Detail* down.

### Presets
Hold SELECT for a second (the foot of the screen says when it is coming; let go before, and it only goes back). The first line keeps the sound you have now, under a name (a name is there already; A changes it). On a preset: A loads it and leaves the list open, so you can try one after another while you play; X twice saves over it; Y renames it; L1 twice deletes it. The second line puts everything back as it was when you opened the list. The wind controller, *taken apart* and *synthesis* have a list each. A preset is the sound: the instrument or engines, all their settings and what moves them, the key and the tuning. Ports, MIDI, gates and *You play* stay as they are. They are small text files in `MUOS/application/Pneuma/presets`, to copy and share; an update leaves them alone.

### The engines
One library for both areas; each engine brings its own pages. Choose A and, if you like, B, under ENGINES or MIX. The settings of an engine are the same in either area, and a preset has those of the engines it uses.

| | played by a controller | made from the mic |
|---|---|---|
| **Polyphonic and mono synth**: plain waveforms to west coast (OSC, FILTER, ENV) | yes | yes, by the notes it hears, MIDI or a drone |
| **Clarinet, sax, flute, free reed**, and the thirteen electronic instruments below | yes | yes |
| **Grains** | of engine A | of your sound, or of engine A |
| **Octaves**: one, two and three down, and two voices shifted by any interval | of engine A | of your sound, or of engine A |
| **Filter**, with an envelope of its own | engine A goes through it | the other engine goes through it, or by itself your sound |
| **Resynthesis**, **vocoder** | in ROUTING, one engine can vocode the other, and your voice both | yes |

### Electronic instruments
There are thirteen. Each note answers to its own breath, bend and brightness, and breath changes how it sounds, not only how loud it is. Up to eight notes.

| | Soft breath | Hard breath |
|---|---|---|
| **LIVE WIRE** | a bad contact, arcing and sputtering | overloaded, howling back at a harmonic |
| **SWARM** | seven oscillators straying around the note | one wide unison |
| **MAGNETS** | overtones drift and chatter | they lock to the note |
| **PULSAR** | a slow pulse; a fifth beats three against two | twice, four, eight times as fast |
| **SHORTWAVE** | static | it narrows until it is a tone |

And eight engines of [DM48 Engine](https://github.com/sydilaxe/organelle-DM48xEngine-dev), rebuilt from the Organelle patch and measured against it, with its four main knobs: **FERAL** (raw, kicked by puffs), **VOLT** (folded saws), **HALO** (blooming tones and ringing breath), **UNDER** (subharmonics), **VELVET** (warm saws), **LYRA** (two oscillators bending each other), **DOOM** (the same into a dirty chain), **FRASIL** (a drifting choir).

Each has up to four settings of its own, and keeps them as you leave them; L2 + Y puts back the usual. *Tail* is how long notes ring on (20 ms to 8 s). *Notes rub together* stirs in a warm growl between notes that are blown together; one alone never changes. *Dirt*, *Brightness*, *Breath noise*, *Vibrato* and *Space* work on all of them. Left stick across (Brick Pro): the first of its own settings.

### The mic: synthesis
*MIX* has your **original sound**, not delayed (set it to 0 if you blend it in the interface's own mixer), and one **engine** beside it, or two. They are in groups: your own sound, washes, synths (the Organelle's among them), acoustic; R2 with X or B goes from group to group. An engine that isn't chosen isn't run, which leaves the Brick more room. **Sound** sets all of it to one of twenty-four starting points, from *fold by breath* to *slow wash* and *ringing twin*.
- **Resynthesis**: the sound built again from up to 48 partials and 16 bands of breath. Pitch and formants move apart from each other; harmonics can be added, and one, two and three octaves under, in any mix, made of your own sound (as *Octaves* does), partials spread, blurred or pulled to a key.
- **Vocoder**: the sound's spectrum on the synth's oscillators.
- **Polyphonic synth**, up to eight voices, and **mono synth**, the lightest of them. Loudness plays it; loudness and brightness open the filter.
  - *OSC*: the waveform can be *made from the sound* (its harmonics as they are now; *Keep its waveform* holds on to them), *the sound itself*, FM or ring modulation by the sound, saw, square, pulse, wide saws, FM, noise, or **west coast**: sine, triangle, square, saw and your sound's own wave, one into the next (*Morph*), bent by a sine at a ratio of the note (*FM*, *FM ratio*, *FM feedback*). *Fold* and *Symmetry* fold any of them. And a second oscillator.
  - *FILTER*: drive (warm, fold, crush); four poles in eight kinds, or *your mouth*, shaped by your two formants; a low-pass gate.
  - *ENV*: an **envelope** for the filter (how far, attack, decay, sustain, release), started by each note, or by the sound getting loud with *the sound itself*. Tonguing the same note again starts it too. With *Legato* a slurred note doesn't. And an **envelope follower**: your loudness, with a sensitivity and a slew each way (the longest it takes to rise and to fall). It opens or closes the filter, and *Moved by: the envelope follower* puts it on any other setting. The bar at the top right shows it.
- **Grains**: a cloud from the last few seconds.
  - *Grain length* from 4 ms, a buzz, to 4 s, a wash. *Grain density*: how many sound at once, from one with long gaps to 32. *Grain sync*: they start on the beat, from 8 bars to 1/32, with a MIDI clock or *Tempo* (LFOS), and the density says how many together. *Grain crossfade*: the whole grain, a quick one of a few ms, or none, whose hard edges click. *Stereo spread*. *Reach back*: from now to 5 s ago.
  - Pitch: *Grain semitones*, three octaves down to three up (R2: an octave a step); *Spread over octaves* sends each grain to an octave of its own, up to three away; *Pitch scatter* puts each a little off, from a chorus to a cluster. And under each grain another one, two and three octaves lower, each as loud as you like.
  - A long grain takes as long to swell, and one played faster needs more sound than it lasts: at three octaves up a grain is 1.5 s at most.
- **Octaves**, in the manner of a POG or a Pitch Fork: one, two and three octaves down, each as loud as you like, and two voices shifted by up to three octaves either way (R2: an octave a step), with a glide. It doesn't look for notes: it splits the sound into 120 narrow bands and turns each partial slower or faster. So chords work, and it follows 5 to 12 ms behind, the later the lower. Two notes a tone apart low down can melt into one. *Octaves' tone*: rounder and darker.
- **Filter**: choose it as engine B and engine A goes through it, not beside it. Chosen by itself in the MIC area, your clean sound goes through it; set *Your sound* to 0 to hear only that. *VCF* is its page:
  - **Model** and **Shape**. They are written from how each circuit is laid out, not measured against one:

    | Model | Shapes (dB an octave) | Its way |
    |---|---|---|
    | CEM | low 24, low 12, band, high 12, high 24, notch, phase | after the CEM3372; the lows stay as resonance rises |
    | Moog | low 24, low 12 | a ladder; the lows give way to the resonance |
    | Oberheim | low 12, band, high 12, notch | after the SEM; gentle, never sings by itself |
    | Serge | low 12, band, high 12, notch | rings for long |
    | Serge extended | low 12, band, high 12, notch | the same, down to 4 Hz |
    | Synthacon | low 12, band, high 12 | diodes; rude, louder with resonance |
    | MS-20 | low 12, high 12 | clips as it comes back; screams |
    | diode ladder | low 24 | as in a 303 |
    | MFOS | low 12, band, high 12, notch | after Ray Wilson's; clean, sings at the top |

    CEM, Moog, Synthacon, MS-20 and MFOS sing by themselves with resonance near 100%, also when you don't play.
  - **Follower**: your loudness opens it (below 0: closes it), with its own speed up and down. It goes by the loudest of the last while, so a quiet mic opens it as far as a loud one. In the MPE / WIND area it follows the breath.
  - **Drive** has a page of its own, *DRIVE*: *soft*, or a *preamp* of two transistors as in a guitar pedal, with a tone and a level; **before the filter**, which then tames it, or **after** it, so that the resonance is driven too. The preamp's values are chosen by ear and measuring, not one pedal's.
  - Cutoff, resonance, how far it follows the note, and an envelope for each note. The synth's own FILTER stays as it is.
- **Washes**, five engines that hold on to your sound or cut it up. They need no note to be found, take chords, noise and voices, and work in both areas (as engine B in MPE / WIND, on what engine A plays):
  - **Sustainer**: each note blooms into a long tone that dies away, and new ones lie over it, up to eight. *Length* half a second to a minute, *Bloom*, *Darkens* as it dies, *Octave beside* (under or over).
  - **Ringing strings**: 24 strings that ring when you play near their notes. *Tuned to* the key (*Key* and *Scale* are on its page), all twelve, root and fifth, or the notes heard last; *Ring* up to 30 s; *Buzz*, as a sitar's bridge.
  - **Smear**: time goes 2 to 64 times slower, so a short breath becomes a long wash.
  - **Drone**: the last note you held goes on until you hold another as long (*Held for*), with a crossfade. START silences it.
  - **Shredder**: your sound cut up on the beat, of a **MIDI clock** or of *Tempo*: *Step* from 8 bars to 1/32, how many steps are cut, backwards, repeated in small pieces, moved an octave, or shortened to gaps.
- **When there is little time left**, grains and washes play fewer at once until there is more again, rather than break up; `log.txt` says so.
- **ROUTING**, with two engines: what A and B do to each other, with a picture of it. Any two can.
  - *A + B*, a mix, is the usual. *A ring B*: their sums and differences. *A AM B*, *B AM A*: one shakes the other's loudness. *A FM B*, *B FM A*: one bends the other's pitch. *A cross B*: each bends the other. *A vocodes B*, *B vocodes A*: one's spectrum on the other. *You vocode A + B*: yours on both. *A into B*, *B into A*: one goes through the other in place of your sound, and isn't heard beside it: the synth into grains, or the resynthesis into the synth, through its folding, filter and envelope.
  - *Mix, A to B*: how much of each; *Modulation depth*; *Modulator tone*, lower for a rounder modulator and a clearer result; *A and B plain, beside it*.
  - *Into*: the resynthesis can be made from another engine too (grains rebuilt from their partials, a little later). An instrument has no way in, nor the synth from the vocoder, which plays on it.
- **LFOS**: eight. Each has a setting it goes to, an amount (below 0 the other way up), a wave (sine, triangle, ramps, square, random steps, random and smooth), a speed from 50 s long to 20 a second, and where it starts. Or in *sync*, from 8 bars to 1/32, dotted and triplets too: with a MIDI clock from any port, else with *Tempo*. For more than one setting, choose the LFO under *Moved by* in their details. They work in the MPE area too, on the instruments' own settings as well.
- *NOTES*: *Harmony* adds notes in the key (a third, a fifth, both, a sixth or an octave under); *One after another* plays them in turn.
- *NOTES*, *You play*: the instrument. It then listens only for notes that one can play, and for one at a time where it has no chords: fewer wrong octaves. For a **harmonica** it also listens for two notes exactly an octave apart (tongue-blocked), which repeat like one: the upper one is there at once or some 40 ms after the lower. It has to be about as loud as the lower.
- **Portamento** (*NOTES*): the time from one note to the next, which smooths small steps too; between all notes, or slurred ones only, where a tongued note starts on its own pitch. **Legato**: a slurred note only changes the pitch, and nothing starts again. The wind instruments have a portamento of their own (*SOUND*).
- *Notes from*: what it hears, MIDI (say, a DM48X), or a drone, for sounds with no pitch.
- **FLEX** bends a phrase (F1) while it goes round, through whichever engines are chosen: *Time* (slower, faster, standing still, backwards), *Pitch* and *Formant*, each without the others; *Beats* makes it so many beats long, in step with a MIDI clock or *Tempo*; and *Character*: detailed, or grainy, with six bands and hard joins. Time, pitch and formant can be moved by loudness, brightness, an LFO and the rest. Pneuma listens to the phrase first, with the same ears as live, and uses what it hears: one note is made of its own periods when its pitch or formants move, chords of 32 bands, and an s or breath stays as it was. That takes some seconds for a long phrase; until then it plays in a rougher way. With everything as usual the phrase is the recording itself. Presets leave FLEX alone; a saved phrase has its settings beside it.
- **F1 (or F2) records a phrase** of the sound (up to 30 s); again plays it round in place of the mic, through whichever engines are chosen, so you hear every change as you make it; and again goes back to live. It works in *taken apart* too. Each phrase is kept in the app's folder on the card, `MUOS/application/Pneuma/phrases`: the sound as it came in (`phrase 001.wav`) and the settings it was played with (`phrase 001.txt`). *SETUP*, *Play a saved one* plays them again, and any other .wav you put there, up to 30 s; *Save each phrase* turns the keeping off. For the resynthesis alone, *SETUP*, *F1 records*: *partials* keeps it (up to 20 s) in a form that *Phrase speed* can slow down, stop or turn round. Hold L1 to freeze.
- **How soon it sounds**, in tests, without the interface's own time: the sound itself 1 ms, MIDI or a drone 3-7 ms, a single note 9-18 ms (from middle C up; a period or two longer lower down), all of a chord's notes 17 ms (around G5) to 36 (C4) and 57 (C3). *Chords too* off keeps it to single notes, and is lighter.
- Sticks (Brick Pro): left formants / added harmonics, right shape / filter.

### If it hears the wrong notes: SETUP
- **Calibrate**: A, then follow it: be quiet, play your loudest, then your lowest and your highest note. It sets *Mic trim*, *Gate*, *Lowest note* and *Highest note*, which you can also set yourself.
- *Steadiness*: up if notes jump; each step waits some 11 ms longer for a new one. *Sensitivity*: up for a faint, breathy or rough sound, down if noise has notes. *Formant speed*: how readily the red lines, and what they move, follow.

### What it hears
The meters beside the spectrum. Each can move any setting of the synthesis (**A** on the setting, then *Moved by*), and most go out as MIDI:

| | What it is |
|---|---|
| **loud** | how loud, -48 to -6 dB |
| **breath** | how much is noise and not tone. The room's own noise, learned while you don't play, is left out |
| **bright** | how far the overtones reach for that note. *Brightness scale* (*VOICE*; when taken apart, *SETUP*): **fixed**, the same sound always reads the same, on a scale for the instrument in *You play*; or **learns yours**, against how far yours have reached, which takes half a minute or so of playing and moves with what you play. A sound with no note: where the middle of it is, 300 Hz to 8 kHz |
| **middle** | the brightness between 350 and 3200 Hz |
| **jaw**, **tongue** | the first two formants, of a voice. They pale where they can't be told (a high note), and over about 400 Hz they stay where they were |
| **S** | s, sh, z, a hat, a scrape: hiss that comes suddenly, within 15 ms. The overtones of a reed or a string aren't hiss |
| **voiced** | whether there is a voice or a note under it |

*VOICE* has: **Brightness scale** (above), **Hear S sounds** (how readily; 0 is off), **S softer** (for the engines; your original sound keeps them), **S in the vocoder** (noise for each s, so that words come through) and **S in the synth** (an s, a breath or a click is heard with the synth's and the instruments' notes at once, instead of a gap). Notes stop for an s, and resynthesis lets it through as it is.

*NOTES*, **You play**: *didgeridoo, low drones* listens down to 45 Hz, and so does a *Lowest note* under C#2. The others stop at 70 Hz, where mains hum can't be taken for a note.

### The mic: taken apart
Tone and breath on their own, body size, a replacement sound that follows notes, chords and bends, freeze, a hall for the breath alone. It comes 64 ms late: hear yourself straight from the interface.

### MIDI from the mic
Notes and chords (up to four) with their bends, as MPE, one note or chords on one channel, and seven CCs for the whole sound, each on any number or off: loudness 11, breath noise 2, brightness 74, the middle's brightness 71, first formant (jaw) 16, second formant (tongue) 17, S sounds 18. Over MPE each note of a chord also has its own brightness on its own channel (same CC): its overtones told from the others', and one that two notes share divided between them. The whole sound's stays on the master channel. Formants are found best in a low voice, under about A3; higher up the harmonics are too far apart to show them, so they move slowly there, then stay, and their red lines fade.

### Korg nanoKONTROL Studio and nanoKEY Studio
Plug one in and its knobs and sliders have the settings that matter, with the controller numbers it came with; nothing to set up. The foot of the screen names each as it moves. A knob takes a setting up only from where it stands, so nothing jumps: if they are apart, it says which way to turn. What they send isn't played, and doesn't go on to other ports.

**nanoKONTROL Studio.** For five scenes, write `controllers/Pneuma.nktrl_st_set` to it with Korg's KONTROL Editor (it replaces what is in the controller: save that first). As it came, it has the first.

| Scene | | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|---|
| 1 Perform | knobs | Filter | Resonance | Grain length | Grain density | Grain semitones | Modulation depth | Formants | Blur |
| | sliders | Original | Resynthesis | Synth | Vocoder | Grains | Portamento | Release | Mix, A to B |
| 2 Grains | knobs | Length | Density | Crossfade | Stereo spread | Reach back | Semitones | Over octaves | Scatter |
| | sliders | Original | Grains | 1 octave under | 2 under | 3 under | Modulation depth | Modulator tone | A and B plain |
| 3 Synth | knobs | Morph | FM | FM ratio | FM feedback | Shape | Fold | Symmetry | Second oscillator |
| | sliders | Filter | Resonance | Loudness opens | Brightness opens | Low-pass gate | Drive | Attack | Release |
| 4 Resynth | knobs | Pitch | Formants | Harmonics | Spread | Blur | Detail | Breath | To the key |
| | sliders | Original | Resynthesis | 1 octave under | 2 under | 3 under | Vocoder | Phrase speed | Portamento |
| 5 MPE / wind | knobs | Own 1 | Own 2 | Own 3 | Own 4 | Tail | Rub together | Vibrato | Space |
| | sliders | Level of A | Brightness | Breath noise | Growl, dirt | Portamento | Level of B | Modulation depth | A and B plain |

In the MPE / WIND area scenes 2 and 3 work when grains or a synth are chosen; otherwise it is the fifth. Buttons: **S** opens a page; **M** 1-5 engine A, **Select** 1-5 engine B, 6 none (resynthesis, vocoder, poly, mono, grains); **R** the first eight routings; Play or Rec a phrase; Stop silence; Cycle freeze; Track the next page; Marker < > the next sound or instrument; Marker set the presets.

**nanoKEY Studio.** Its knobs go with the page that is open (GRAINS, OSC, FILTER, ENV, RESYNTH, ROUTING); elsewhere they are scene 1's. VCF has cutoff, resonance, drive, the follower's amount, up and down, envelope and decay; DRIVE has drive, tone, level, cutoff, resonance, follower, envelope and the filter's level. The touch pad: modulation depth across, the filter upwards (the instrument's first two settings in the other area). The keys play. For the eight pads write `controllers/Pneuma.nanokey_st_set` to it: 1-5 engine A, 6 phrase, 7 freeze while held, 8 silence.

Made from the controllers' own set files and tested with their messages, not yet with the controllers.

### MIDI in and out
- **MPE in.** *MPE coming in*: "when it says so" follows the sender's MPE set-up message (either zone, its bend ranges); "yes" is for a sender that doesn't send one (it reads all of channels 2-16 as notes). Each note has its own bend, breath (pressure, CC 11 or CC 2) and brightness (CC 74); the master channel's bend, breath and brightness act on all of them.
- **Lekholm DM48X.** It sends a channel for each hole but doesn't say so, so Pneuma goes by its name: left at "when it says so", *MPE coming in* reads "DM48X: a channel a note" once it plays. If it comes through a MIDI interface, or isn't recognised, choose "a channel a note" yourself (not "yes", which takes its bends as 48 semitones).
  - On the DM48X: Multich. 2-13, Poly, Double notes Allow, Breath CC 11 or Aftertouch (2 and 7 work too). Set *Bend range* here to the same as there, normally 2.
  - Channel 1 bends every note, for the ribbon. In Multich. 1-12 it is a hole like the others; after a change to 2-13 it takes 16 notes to be the ribbon's again. On channel 1 alone it is one slurred note, as before.
  - Send the ribbon to channel 1 or to all the holes' channels, not both: it would bend twice as far.
- **MPE out.** *Send MIDI* as MPE: a lower zone, master channel 1, notes on 2-9, bend range 48. From the mic it is what is heard, bends and all. From a controller, a one-channel horn such as the DH-100 becomes MPE: its breath goes out as each note's pressure, its bend scaled (*Bend range* is the horn's). *On one channel* is for synths without MPE. *Send it to* picks a port; left alone it is every port but the one playing.
- MPE carries volume as pressure.
- Outputs, on an interface with six or more: 1-2 mix; synthesis: 3 resynthesis, 4 synth, 5 vocoder, 6 the mic; taken apart: 3 breath, 4 tone, 5 replacement, 6 the mic, in time with each other.
- **Scales** (wind controller; in the resynthesis, for *Partials to the key*). L2/R2 jump twelve at a time.
  - *Key* is where both of the next two count from.
  - *Notes in the key*: all twelve, or one of 26 scales (the modes of major, harmonic minor and melodic minor, and the pentatonics). A note outside it goes to the nearest one inside, the lower of two. What is sent out is changed too.
  - *Tuning*: how each of the twelve is tuned. Equal, just (5- and 7-limit), harmonics, Pythagorean, meantone, Werckmeister III, Vallotti, rast and bayati. It goes out over MPE; "on one channel" can't carry it.
  - More tunings: a file `tunings.txt` beside `pneuma.txt`, one a line, as twelve offsets in cents from the key: `My scale: 0 12 4 16 -14 -2 -10 2 14 -16 18 -12`. Read when the app starts; 102 fit.
- Sticks (Brick Pro). Wind controller: left up brightness, right vibrato / growl. Taken apart: left body / tone to breath, right own to replaced.
- Keep the Brick's speaker away from the mic: use headphones or the interface's outputs.

### Audio settings
Hold MENU: the interface for output and input, the pair of channels to use, the buffer, and how it runs (the delay, dropouts). **MORE** has a test of the round trip (with a cable from output to input), the driver, the audio mode and Wi-Fi. Choices are kept for each interface. *IN CH* is the pair the mic is on; the mix starts at *OUT CH*, and the pedal outputs follow it.

If the interface leaves USB, a line across the top says so until it is back, and it is taken up again by itself. `log.txt` in the app's folder has the time, what the system said about it, what was playing and how loud it came in and went out. It is written afresh at each start: copy it before that to send it.

MustardOS slows the processor to a fifth when no button has been pressed for some minutes, as when you only play. Pneuma asks it not to, and looks once a second: if it was slowed all the same, it is back at full speed at once, and `log.txt` says so (AWAKE). An empty file named `no_keep_awake` in the app's folder leaves it be.

While Pneuma runs, the sound has a processor core of its own, the processor runs at full speed, and Wi-Fi goes off once it has looked for an update; all of it is put back when you leave. `export PN_WIFI=1` in `launch.sh` keeps Wi-Fi on. The package has a newer USB audio driver for interfaces that suit it. If a run with it ends badly the next start uses the built-in one, until you choose the newer one again under MORE.

<!-- brickio popup-rows: this text is brickio's (docs/popup-rows.md), the same in every app; change it there -->
**OUTPUT 2 to 4, INPUT 2 to 4, CLOCK, USB MIDI, IPAD USB and BRICK AUDIO** are rows of the audio pop-up that show only when
they apply, all but CLOCK on the page its **MORE** row opens (A; B goes back):

- **OUTPUT 2**, **OUTPUT 3** and **OUTPUT 4**, in the apps with a ROUTING page: up to three more USB interfaces joined to
  the first as one device, like an aggregate device on a Mac. Put them all on a powered USB hub in the top port and
  choose the second here; the row for the next one then shows. The first is outputs 1-2 (or as many as it has), and each
  of the others the ones after: its row says which, such as **OUT 3-4**. Four stereo ones are outputs 1 to 8. ROUTING
  then sends each part to any of them.
  - They are kept in time with each other, which makes the sound a little later (LATENCY on the same page counts it).
  - With one unplugged its parts go into the main mix until it's plugged in again. The others keep their outputs.
  - Several of the same interface work. If two or more are pulled out and put back they may change places: choose them
    again.
  - If the hub has no room for them all, the last ones play in 16 bits, and one that still doesn't fit says **not
    playing**.
  - Not yet tried on a Brick.

- **INPUT 2**, **INPUT 3** and **INPUT 4**, in the apps with a ROUTING page that take an input: the same for inputs. The
  first interface is inputs 1-2 (or as many as it has), and each of the others the ones after, such as **IN 3-4**.
  IN CH and the app's own input settings then have them all.
  - Set the interfaces to the same sample rate. One that can't run at the app's is converted.
  - One unplugged is silent until it's plugged in again. The others keep their inputs.
  - Inputs and outputs are chosen apart, so one interface can be both. Both ways on several at once may be more than one
    hub can carry.
  - Not yet tried on a Brick.

- **CLOCK**, for an interface with more than one clock source, such as the MCHStreamer: INTERNAL (its own) or ADAT
  (the clock on its ADAT input). **CLOCK ... NOT LOCKED** comes up when the chosen one has no signal: with ADAT, the
  device at the other end of the optical cable must be on and sending.
- **USB MIDI**, when the output is an interface with MIDI of its own: OFF leaves that interface's MIDI alone, notes and
  clock both ways. It is for one whose MIDI makes the sound stall, such as the bluebox. Other MIDI devices keep working.
- **IPAD USB** joins an iPad to the Brick's **bottom** USB-C port, with nothing to install on the iPad:
  - **RECORD**: the iPad records the app. Choose the Brick as the input in AUM, GarageBand or another audio app. The
    app plays on through its own output too.
  - **RECORD 4 CH** and **RECORD 8 CH**, in the apps with a ROUTING page: the iPad records outputs 1-4 or 1-8, each on
    its own, as ROUTING sends them, even with a stereo interface. That one plays outputs 1-2 only: a part sent to 3-4
    is heard there only if ROUTING keeps it in the mix.
  - **SAMPLE**: what the iPad plays is the app's input, in place of the interface's. Choose the Brick as the iPad's
    output.
  - **SAMPLE 4 CH** and **SAMPLE 8 CH**, in the apps with a ROUTING page: the iPad's channels are inputs 1-4 or 1-8,
    each one for ROUTING to pick, in place of the interface's inputs of those numbers. In AUM, send tracks to the
    Brick's outputs 1-2, 3-4 and so on.
  - MIDI goes both ways in either. Sound goes one way at a time, which is the port's limit.
  - The row says **plug in the iPad** until the iPad is there, then **iPad connected**. It is OFF each time the app
    starts. The clock link between Bricks uses the same port, so an app that has one stops following over it until
    this is OFF again.
  - Tried on a Brick Pro; not yet on a Brick or Brick Hammer.
- **BRICK AUDIO** plays one Brick into another, over the cable of the clock link: a powered USB hub in the **top** port
  of the Brick that sends, and the **bottom** port of the Brick that listens in that hub.
  - **SEND**: the app's output goes to every Brick listening. The app plays on through its own output too.
  - **LISTEN**: the other Brick's sound is the app's input, in place of the interface's.
  - The row says **link a Brick** until the other one is there, then the name of its app. Both need the same sample
    rate; the row says so when they differ, and nothing is played until they agree.
  - It is OFF each time the app starts. LISTEN and IPAD USB use the same port: turning one on turns the other off.
  - Not yet tried on two Bricks.

OUTPUT 2 to 4 and INPUT 2 to 4 are kept in `audio.txt` (`out2=<vendor:product>`, `in2=` and so on), and CLOCK and USB MIDI there for each interface:
`clock@<vendor:product>=internal` or `=adat`, and `midi@<vendor:product>=off`.
<!-- end brickio popup-rows -->

### Updates
A few seconds after it starts, with Wi-Fi on, Pneuma asks GitHub whether there is a newer release (five times at most, a minute apart). If there is, a box offers it: A gets it while you go on playing, B leaves it for the next start. When it is in, A starts it, or it starts the next time you open the app. A download that breaks off or is damaged changes nothing. Your settings and tunings stay. `launch.sh` is replaced too, with anything you changed in it. To stop the looking, add `export PN_UPDATE=0` to `launch.sh`. It needs the right date on the Brick.

To release: set the version in `src/update_app.h` and in the first line here, merge, then run the *build* workflow with `v` and that number. The package's and the folder's names must stay as they are.

Install: copy `Pneuma-mustardos.muxapp` to `ARCHIVE` on SD1, then Applications > Archive Manager. Build: `pip install ziglang`, `make package`; `make -j4 test` runs the tests.
The scale families are Amble Lite's. Lyra and Doom's oscillators are after LIRA-8 by Miguel Moreno (BSD), Doom's chains after DOOM_SYNTH, Frasil after [FRASIL](https://github.com/styvesgoupil/frasil) by Styves Goupil. The west coast oscillator, folder and filter are from SP-1 Quartet's engine (MIT). HTTPS by Mbed TLS (Apache-2.0). The USB driver is Linux's (GPL-2.0, [source](https://github.com/sydilaxe/Brickio-dev/tree/main/kmod/snd-usb-audio-bk)). GPL-3.0-or-later; brickio and the input code are from the sydilaxe repositories.
