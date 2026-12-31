/* awake - the processor kept at full speed while the app runs. BrickIO sets it once; but MustardOS slows it when no button has been pressed for some minutes
 * (powersave, 408 of 2000 MHz), as someone who plays or sings doesn't, and leaves it on schedutil after. It is asked not to (idle_inhibit, mux_launch.sh), and
 * sometimes does it all the same. */
#pragma once
/* about once a second. root: "" on the device. 0: as it should be, or nothing to be done; 1: it had been slowed, and is back; -1: it can't be set. was: what it had been set to */
int awake_look(const char *root, char *was, int n);
