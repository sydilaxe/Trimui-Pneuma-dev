# Pneuma 0.2
Breath, for the TrimUI Brick, Hammer and Brick Pro on MustardOS. **Not yet run on a Brick.**

| What plays (L1) | |
|---|---|
| **MIDI plays it** | Clarinet, sax, flute and free reed, played by breath: DM48X, DH-100, or keys. Breath is CC 2, CC 11 or aftertouch, whichever arrives; until one does, velocity blows. Turn *One note, slurred* off for chords |
| **Mic, taken apart** | Tone and breath on their own, body size, a replacement sound that follows notes, chords and bends, freeze (hold R1), a hall for the breath alone |
| **Mic plays it** | Voice, harmonica or flute plays the wind models |

- **MPE in.** *MPE coming in*: "when it says so" follows the sender's MPE set-up message (either zone, its bend ranges); "yes" is for a sender that doesn't send one (it reads all of channels 2-16 as notes). Each note has its own bend, breath (pressure, CC 11 or CC 2) and brightness (CC 74); the master channel's bend, breath and brightness act on all of them.
- **MPE out.** *Send MIDI* as MPE: a lower zone, master channel 1, notes on 2-9, bend range 48. From the mic it is what is heard, bends and all. From a controller, a one-channel horn such as the DH-100 becomes MPE: its breath goes out as each note's pressure, its bend scaled (*Bend range* is the horn's). *On one channel* is for synths without MPE. *Send it to* picks a port; left alone it is every port but the one playing.
- MPE carries volume as pressure. From the mic there are also CCs for the whole zone on channel 1: 11 volume, 2 breath noise, 74 brightness, 71 throat. For one voice or a chord; an octave inside a chord is often missed.
- Outputs, on an interface with six or more: 1-2 mix, 3 breath, 4 tone, 5 replacement, 6 the mic, all in time with each other.
- Sticks (Brick Pro). Mic: left body / tone to breath, right own to replaced. MIDI: left up brightness, right vibrato / growl.
- Mic to effect takes about 65 ms: hear yourself straight from the interface, and keep *Mic: straight through* at 0.
- Keep the Brick's speaker away from the mic: use headphones or the interface's outputs.

Install: copy `Pneuma-mustardos.muxapp` to `ARCHIVE` on SD1, then Applications > Archive Manager. Build: `pip install ziglang`, `make package`; `make test` runs the tests.
GPL-3.0-or-later; brickio and the input code are from the sydilaxe repositories.
