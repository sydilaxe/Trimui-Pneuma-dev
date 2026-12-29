# Pneuma 0.3
Breath, for the TrimUI Brick, Hammer and Brick Pro on MustardOS. **Not yet run on a Brick.**

| What plays (L1) | |
|---|---|
| **MIDI plays it** | Clarinet, sax, flute and free reed, played by breath: DM48X, DH-100, or keys. Breath is CC 2, CC 11 or aftertouch, whichever arrives; until one does, velocity blows. Turn *One note, slurred* off for chords from a one-channel controller; MPE and a DM48X with a channel for each hole play chords as they are |
| **Mic, taken apart** | Tone and breath on their own, body size, a replacement sound that follows notes, chords and bends, freeze (hold R1), a hall for the breath alone |
| **Mic plays it** | Voice, harmonica or flute plays the wind models |

- **MPE in.** *MPE coming in*: "when it says so" follows the sender's MPE set-up message (either zone, its bend ranges); "yes" is for a sender that doesn't send one (it reads all of channels 2-16 as notes). Each note has its own bend, breath (pressure, CC 11 or CC 2) and brightness (CC 74); the master channel's bend, breath and brightness act on all of them.
- **Lekholm DM48X.** It sends a channel for each hole but doesn't say so, so Pneuma goes by its name: left at "when it says so", *MPE coming in* reads "DM48X: a channel a note" once it plays. If it comes through a MIDI interface, or isn't recognised, choose "a channel a note" yourself (not "yes", which takes its bends as 48 semitones).
  - On the DM48X: Multich. 2-13, Poly, Double notes Allow, Breath CC 11 or Aftertouch (2 and 7 work too). Set *Bend range* here to the same as there, normally 2.
  - Channel 1 bends every note, for the ribbon. In Multich. 1-12 it is a hole like the others; after a change to 2-13 it takes 16 notes to be the ribbon's again. On channel 1 alone it is one slurred note, as before.
  - Send the ribbon to channel 1 or to all the holes' channels, not both: it would bend twice as far.
- **MPE out.** *Send MIDI* as MPE: a lower zone, master channel 1, notes on 2-9, bend range 48. From the mic it is what is heard, bends and all. From a controller, a one-channel horn such as the DH-100 becomes MPE: its breath goes out as each note's pressure, its bend scaled (*Bend range* is the horn's). *On one channel* is for synths without MPE. *Send it to* picks a port; left alone it is every port but the one playing.
- MPE carries volume as pressure. From the mic there are also CCs for the whole zone on channel 1: 11 volume, 2 breath noise, 74 brightness, 71 throat. For one voice or a chord; an octave inside a chord is often missed.
- Outputs, on an interface with six or more: 1-2 mix, 3 breath, 4 tone, 5 replacement, 6 the mic, all in time with each other.
- Sticks (Brick Pro). Mic: left body / tone to breath, right own to replaced. MIDI: left up brightness, right vibrato / growl.
- Mic to effect takes about 65 ms: hear yourself straight from the interface, and keep *Mic: straight through* at 0.
- Keep the Brick's speaker away from the mic: use headphones or the interface's outputs.

Install: copy `Pneuma-mustardos.muxapp` to `ARCHIVE` on SD1, then Applications > Archive Manager. Build: `pip install ziglang`, `make package`; `make test` runs the tests.
GPL-3.0-or-later; brickio and the input code are from the sydilaxe repositories.
