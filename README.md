# Pneuma 0.9.2
Breath, for the TrimUI Brick, Hammer and Brick Pro on MustardOS. Earlier versions have been played on a Brick; **what is new since 0.9 has not.**

Two areas; L1 goes from one to the other.

| | |
|---|---|
| **WIND CONTROLLER** | Clarinet, sax, flute and free reed, and thirteen electronic instruments, played by breath: DM48X, DH-100, or keys. Breath is CC 2, CC 11 or aftertouch, whichever arrives; until one does, velocity blows. Turn *One note, slurred* off for chords from a one-channel controller; MPE and a DM48X with a channel for each hole play chords as they are |
| **MIC** | A synthesis effect driven by an acoustic sound (a harmonica, a wind, a voice, a field recording), and MIDI from what it hears |

A/B turn the page, up/down choose, left/right change (L2/R2 faster), Y puts back the usual. **SELECT** opens a setting: finer steps, what it does, and in the synthesis what moves it (*Moved by*: loudness, breath, brightness, throat, the two formants, the note, hollowness, roughness, a slow wave or the envelope follower; *How far*). **SELECT held** opens the presets. START silences. **MENU**: a tap leaves, held for half a second it opens the audio settings. Top right is how much of its time the sound is taking: over 70% turns orange, so take voices or *Detail* down.

### Presets
Hold SELECT for half a second. The first line keeps the sound you have now, under a name (a name is there already; A changes it). On a preset: A loads it and leaves the list open, so you can try one after another while you play; X twice saves over it; Y renames it; L1 twice deletes it. The second line puts everything back as it was when you opened the list. The wind controller, *taken apart* and *synthesis* have a list each. A preset is the sound: the instrument or engines, all their settings and what moves them, the key and the tuning. Ports, MIDI, gates and *You play* stay as they are. They are small text files in `MUOS/application/Pneuma/presets`, to copy and share; an update leaves them alone.

### Electronic instruments for a wind controller or a DM48X
After the four wind instruments, *Instrument* has thirteen electronic ones. Each note answers to its own breath, bend and brightness, and breath changes how it sounds, not only how loud it is. Up to eight notes.

| | Soft breath | Hard breath |
|---|---|---|
| **LIVE WIRE** | a bad contact, arcing and sputtering | overloaded, howling back at a harmonic |
| **SWARM** | seven oscillators straying around the note | one wide unison |
| **MAGNETS** | overtones drift and chatter | they lock to the note |
| **PULSAR** | a slow pulse; a fifth beats three against two | twice, four, eight times as fast |
| **SHORTWAVE** | static | it narrows until it is a tone |

And eight engines of [DM48 Engine](https://github.com/sydilaxe/organelle-DM48xEngine-dev), rebuilt from the Organelle patch and measured against it, with its four main knobs: **FERAL** (raw, kicked by puffs), **VOLT** (folded saws), **HALO** (blooming tones and ringing breath), **UNDER** (subharmonics), **VELVET** (warm saws), **LYRA** (two oscillators bending each other), **DOOM** (the same into a dirty chain), **FRASIL** (a drifting choir).

Each has up to four settings of its own, and keeps them as you leave them; Y puts back the usual. *Tail* is how long notes ring on (20 ms to 8 s). *Notes rub together* stirs in a warm growl between notes that are blown together; one alone never changes. *Dirt*, *Brightness*, *Breath noise*, *Vibrato* and *Space* work on all of them. Left stick across (Brick Pro): the first of its own settings.

### The mic: synthesis
*MIX* has your **original sound**, not delayed (set it to 0 if you blend it in the interface's own mixer), and one **engine** beside it, or two. An engine that isn't chosen isn't run, which leaves the Brick more room. **Sound** sets all of it to one of sixteen starting points, from *fold by breath* to *crushed bass*.
- **Resynthesis**: the sound built again from up to 48 partials and 16 bands of breath. Pitch and formants move apart from each other; harmonics or an octave can be added, partials spread, blurred or pulled to a key.
- **Vocoder**: the sound's spectrum on the synth's oscillators.
- **Polyphonic synth**, six voices, and **mono synth**, the lightest of them. Loudness plays it; loudness and brightness open the filter.
  - *OSC*: the waveform can be *made from the sound* (its harmonics as they are now; *Keep its waveform* holds on to them), *the sound itself*, FM or ring modulation by the sound, saw, square, pulse, wide saws, FM, noise, or **west coast**: sine, triangle, square, saw and your sound's own wave, one into the next (*Morph*), bent by a sine at a ratio of the note (*FM*, *FM ratio*, *FM feedback*). *Fold* and *Symmetry* fold any of them. And a second oscillator.
  - *FILTER*: drive (warm, fold, crush); four poles in eight kinds, or *your mouth*, shaped by your two formants; a low-pass gate.
  - *ENV*: an **envelope** for the filter (how far, attack, decay, sustain, release), started by each note, or by the sound getting loud with *the sound itself*. Tonguing the same note again starts it too. With *Legato* a slurred note doesn't. And an **envelope follower**: your loudness, with a sensitivity and a slew each way (the longest it takes to rise and to fall). It opens or closes the filter, and *Moved by: the envelope follower* puts it on any other setting. The bar at the top right shows it.
- **Grains**: a cloud from the last few seconds.
- *NOTES*: *Harmony* adds notes in the key (a third, a fifth, both, a sixth or an octave under); *One after another* plays them in turn.
- *NOTES*, *You play*: the instrument. It then listens only for notes that one can play, and for one at a time where it has no chords: fewer wrong octaves.
- **Portamento** (*NOTES*): the time from one note to the next, which smooths small steps too; between all notes, or slurred ones only, where a tongued note starts on its own pitch. **Legato**: a slurred note only changes the pitch, and nothing starts again. The wind instruments have a portamento of their own (*SOUND*).
- *Notes from*: what it hears, MIDI (say, a DM48X), or a drone, for sounds with no pitch.
- **X records a phrase** of the sound (up to 30 s); X again plays it round in place of the mic, through whichever engines are chosen, so you hear every change as you make it; X again goes back to live. It works in *taken apart* too. Each phrase is kept in the app's folder on the card, `MUOS/application/Pneuma/phrases`: the sound as it came in (`phrase 001.wav`) and the settings it was played with (`phrase 001.txt`). *SETUP*, *Play a saved one* plays them again, and any other .wav you put there, up to 30 s; *Save each phrase* turns the keeping off. For the resynthesis alone, *SETUP*, *X records*: *partials* keeps it (up to 20 s) in a form that *Phrase speed* can slow down, stop or turn round. Hold R1 to freeze.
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

### Audio settings
Hold MENU: the interface for output and input, the pair of channels to use, the buffer, and how it runs (the delay, dropouts). **MORE** has a test of the round trip (with a cable from output to input), the driver, the audio mode and Wi-Fi. Choices are kept for each interface. *IN CH* is the pair the mic is on; the mix starts at *OUT CH*, and the pedal outputs follow it.

If the interface leaves USB, a line across the top says so until it is back, and it is taken up again by itself. `log.txt` in the app's folder has the time, what the system said about it, what was playing and how loud it came in and went out. It is written afresh at each start: copy it before that to send it.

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
