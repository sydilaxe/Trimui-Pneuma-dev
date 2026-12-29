# Pneuma 0.6.1
Breath, for the TrimUI Brick, Hammer and Brick Pro on MustardOS. **Not yet run on a Brick.**

Two areas; L1 goes from one to the other.

| | |
|---|---|
| **WIND CONTROLLER** | Clarinet, sax, flute and free reed, played by breath: DM48X, DH-100, or keys. Breath is CC 2, CC 11 or aftertouch, whichever arrives; until one does, velocity blows. Turn *One note, slurred* off for chords from a one-channel controller; MPE and a DM48X with a channel for each hole play chords as they are |
| **MIC** | A synthesis effect driven by an acoustic sound (a harmonica, a wind, a voice, a field recording), and MIDI from what it hears |

A/B turn the page, up/down choose, left/right change (L2/R2 faster), Y puts back the usual. **SELECT** opens a setting: finer steps, what it does, and in the synthesis what moves it (*Moved by*: loudness, breath, brightness, throat, the two formants, the note, hollowness, roughness, or a slow wave; *How far*). START silences. Top right is how much of its time the sound is taking: over 70% turns orange, so take voices or *Detail* down.

### The mic: synthesis
*MIX* has your **original sound**, not delayed (set it to 0 if you blend it in the interface's own mixer), and one **engine** beside it, or two. An engine that isn't chosen isn't run, which leaves the Brick more room. **Sound** sets all of it to one of sixteen starting points, from *fold by breath* to *crushed bass*.
- **Resynthesis**: the sound built again from up to 48 partials and 16 bands of breath. Pitch and formants move apart from each other; harmonics or an octave can be added, partials spread, blurred or pulled to a key.
- **Vocoder**: the sound's spectrum on the synth's oscillators.
- **Polyphonic synth**, six voices, and **mono synth**, the lightest of them. Loudness plays it; loudness and brightness open the filter.
  - *OSC*: the waveform can be *made from the sound* (its harmonics as they are now; *Keep its waveform* holds on to them), *the sound itself*, FM or ring modulation by the sound, saw, square, pulse, wide saws, FM, noise, or **west coast**: sine, triangle, square, saw and your sound's own wave, one into the next (*Morph*), bent by a sine at a ratio of the note (*FM*, *FM ratio*, *FM feedback*). *Fold* and *Symmetry* fold any of them. And a second oscillator.
  - *FILTER*: drive (warm, fold, crush); four poles in eight kinds, or *your mouth*, shaped by your two formants; a push at the start of each note; a low-pass gate.
- **Grains**: a cloud from the last few seconds.
- *NOTES*: *Harmony* adds notes in the key (a third, a fifth, both, a sixth or an octave under); *One after another* plays them in turn.
- *Notes from*: what it hears, MIDI (say, a DM48X), or a drone, for sounds with no pitch.
- X records a phrase (up to 20 s), X again plays it round at any speed, X again goes back to live. Hold R1 to freeze.
- **How soon it sounds**, in tests, without the interface's own time: the sound itself 1 ms, MIDI or a drone 3-7 ms, a single note 9-18 ms (from middle C up; a period or two longer lower down), all of a chord's notes 17 ms (around G5) to 36 (C4) and 57 (C3). *Chords too* off keeps it to single notes, and is lighter.
- Sticks (Brick Pro): left formants / added harmonics, right shape / filter.

### The mic: taken apart
Tone and breath on their own, body size, a replacement sound that follows notes, chords and bends, freeze, a hall for the breath alone. It comes 64 ms late: hear yourself straight from the interface.

### MIDI from the mic
Notes and chords (up to four) with their bends, as MPE, one note or chords on one channel, and six CCs for the whole sound, each on any number or off: loudness 11, breath noise 2, brightness 74, throat 71, first formant (jaw) 16, second formant (tongue) 17. Formants are found best in a low voice, under about A3; higher up the harmonics are too far apart to show them.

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

### Updates
A few seconds after it starts, with Wi-Fi on, Pneuma asks GitHub whether there is a newer release (five times at most, a minute apart). If there is, a box offers it: A gets it while you go on playing, B leaves it for the next start. When it is in, A starts it, or it starts the next time you open the app. A download that breaks off or is damaged changes nothing. Your settings and tunings stay. `launch.sh` is replaced too, with anything you changed in it. To stop the looking, add `export PN_UPDATE=0` to `launch.sh`. It needs the right date on the Brick.

To release: set the version in `src/update_app.h` and in the first line here, merge, then run the *build* workflow with `v` and that number. The package's and the folder's names must stay as they are.

Install: copy `Pneuma-mustardos.muxapp` to `ARCHIVE` on SD1, then Applications > Archive Manager. Build: `pip install ziglang`, `make package`; `make -j4 test` runs the tests.
The scale families are Amble Lite's. The west coast oscillator, folder and filter are from SP-1 Quartet's engine (MIT). HTTPS by Mbed TLS (Apache-2.0). GPL-3.0-or-later; brickio and the input code are from the sydilaxe repositories.
