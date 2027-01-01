# make package -> build/Pneuma-mustardos.muxapp (Brick, Brick Hammer, Brick Pro).   pip install ziglang
ZIG ?= python3 -m ziglang
T := -target aarch64-linux-gnu.2.28
B := $(addprefix vendor/brickio/,usbaudio.c aring.c duplex.c tune.c kdrv.c midi.c perflog.c uapanel.c namepop.c gfx.c appupdate.c https.c)
SRC := src/main.c src/pn_split.c src/pn_midi.c src/pn_wind.c src/pn_elec.c src/pn_dm48.c src/pn_mpe.c src/pn_scale.c src/pn_grain.c src/pn_oct.c src/pn_filt.c src/pn_hiss.c src/pn_resyn.c src/pn_synth.c src/pn_track.c src/pn_bank.c src/pn_voc.c src/pn_wash.c src/pn_flex.c src/pn_flexv.c src/pn_tape.c src/pn_wav.c src/pn_fx.c src/pn_nav.c vendor/brick_input.c src/update.c src/awake.c $(B)
F := -std=gnu11 -Wall -Wextra -Wno-misleading-indentation -Wno-unused-result -Wno-missing-field-initializers -Wno-unused-parameter -Isrc -Ivendor -Ivendor/brickio -Ivendor/third_party/SDL2-2.30.9-headers -Ithird_party/mbedtls/include
M := build/mux/Pneuma
package: build/pneuma
	mkdir -p $(M)/glyph
	cp build/pneuma vendor/templates/mustardos/*.sh vendor/tools/sysinfo.sh vendor/cacert.pem vendor/kmod/snd-usb-audio-bk.ko LICENSE $(M)/ && cp third_party/mbedtls/LICENSE $(M)/LICENSE-mbedtls.txt && cp glyph/pneuma.svg $(M)/glyph/
	sed -i 's/^APP=.*/APP=pneuma/; s/^# ICON: .*/# ICON: pneuma/; s/^# GRID: .*/# GRID: Pneuma/' $(M)/launch.sh $(M)/mux_launch.sh
	chmod +x $(M)/*.sh $(M)/pneuma && cd build/mux && zip -qr -FS ../Pneuma-mustardos.muxapp Pneuma
include vendor/brickio/tools/mbedtls.mk
# HTTPS for the updater: Mbed TLS (Apache-2.0), one pinned release, fetched and not kept here
build/zig/libmbedtls.a: $(MBED_SRC)
	$(MAKE) -f $(MBED_MK) MBED_OUT=build/zig CC="$(ZIG) cc $(T) -mcpu=cortex_a53" AR="$(ZIG) ar"
build/host/libmbedtls.a: $(MBED_SRC)
	$(MAKE) -f $(MBED_MK) MBED_OUT=build/host CC=cc AR=ar
build/pneuma: $(SRC) $(wildcard src/*.h src/*.inc) build/zig/libmbedtls.a
	mkdir -p build/sdl build/o && python3 vendor/tools/mksdlstub.py build/sdl/stub.c $(SRC)
	$(ZIG) cc $(T) -shared -Wl,-soname,libSDL2-2.0.so.0 -o build/sdl/libSDL2-2.0.so.0 build/sdl/stub.c
	for f in pn_split pn_midi pn_wind pn_elec pn_dm48 pn_mpe pn_scale pn_grain pn_oct pn_filt pn_hiss pn_resyn pn_synth pn_track pn_bank pn_voc pn_wash pn_flex pn_flexv pn_tape pn_wav pn_fx; do $(ZIG) cc $(T) -mcpu=cortex_a53 -O3 -ffast-math -fno-finite-math-only $(F) -c -o build/o/$$f.o src/$$f.c || exit 1; done
	$(ZIG) cc $(T) -mcpu=cortex_a53 -O2 $(F) -o $@ src/main.c src/pn_nav.c src/update.c src/awake.c vendor/brick_input.c $(B) build/zig/libmbedtls.a build/o/pn_split.o build/o/pn_midi.o build/o/pn_wind.o build/o/pn_elec.o build/o/pn_dm48.o build/o/pn_mpe.o build/o/pn_scale.o build/o/pn_grain.o build/o/pn_oct.o build/o/pn_filt.o build/o/pn_hiss.o build/o/pn_resyn.o build/o/pn_synth.o build/o/pn_track.o build/o/pn_bank.o build/o/pn_voc.o build/o/pn_wash.o build/o/pn_flex.o build/o/pn_flexv.o build/o/pn_tape.o build/o/pn_wav.o build/o/pn_fx.o build/sdl/libSDL2-2.0.so.0 -lm -lpthread -ldl -Wl,--allow-shlib-undefined -s
FX := src/pn_fx.c src/pn_oct.c src/pn_filt.c src/pn_hiss.c src/pn_split.c src/pn_resyn.c src/pn_synth.c src/pn_grain.c src/pn_scale.c src/pn_track.c src/pn_bank.c src/pn_voc.c src/pn_wash.c src/pn_tape.c
# make -j4 test runs them side by side
test: t-awake t-wash t-shine t-flex t-chord t-track t-filt t-hiss t-switch t-lfo t-dm48 t-mpe t-midi t-app t-tune t-fx t-update
t-update: build/pn-host
	python3 tests/update_test.py build/pn-host
t-switch: build/pn-host
	cc -O2 -w $(F) -o build/switch tests/switch.c $(filter-out src/main.c,$(SRC)) build/host/libmbedtls.a $(SDL2) -lm -lpthread -ldl
	python3 tests/switch_test.py build/switch
t-lfo: build/pn-host
	cc -O2 -w $(F) -o build/lfo tests/lfo.c $(filter-out src/main.c,$(SRC)) build/host/libmbedtls.a $(SDL2) -lm -lpthread -ldl
	mkdir -p build/lfod && rm -f build/lfod/pneuma.txt && cd build/lfod && ../lfo
t-hiss:
	mkdir -p build && cc -O2 -w -o build/hisst tests/hiss.c src/pn_hiss.c src/pn_split.c -lm && build/hisst
t-track:
	mkdir -p build && cc -O2 -w -o build/trackt tests/track.c src/pn_track.c -lm && build/trackt
t-chord:
	mkdir -p build && cc -O2 -w -o build/chordt tests/chord.c src/pn_bank.c src/pn_split.c -lm && build/chordt
t-filt:
	mkdir -p build && cc -O2 -w -o build/filt tests/filt.c src/pn_filt.c src/pn_synth.c src/pn_split.c -lm && build/filt
t-dm48:
	mkdir -p build && python3 tests/dm48_test.py
t-mpe:
	mkdir -p build && cc -g -fsanitize=address,undefined -o build/mpe_test tests/mpe_test.c src/pn_mpe.c src/pn_wind.c src/pn_elec.c src/pn_dm48.c src/pn_scale.c src/pn_synth.c src/pn_split.c -lm && build/mpe_test
t-midi: build/pn-host
	python3 tests/midi_app_test.py build/pn-host
t-app: build/pn-host
	python3 tests/app_test.py build/pn-host
t-awake:
	mkdir -p build && cc -O2 -Wall -o build/awake tests/awake.c src/awake.c && ./build/awake
t-wash:
	mkdir -p build && cc -O2 -g -fsanitize=address,undefined -Wall -Wno-misleading-indentation -o build/wash tests/wash.c src/pn_wash.c src/pn_scale.c -lm && ./build/wash
t-shine:
	mkdir -p build && cc -O2 -g -fsanitize=address,undefined -Wall -Wno-misleading-indentation -o build/shine tests/shine.c src/pn_split.c src/pn_midi.c -lm && ./build/shine
t-flex:
	mkdir -p build && cc -O2 -g -fsanitize=address,undefined -Wall -Wno-misleading-indentation -o build/flex tests/flex.c src/pn_flex.c src/pn_flexv.c src/pn_track.c src/pn_bank.c src/pn_hiss.c src/pn_split.c -lm -lpthread && ./build/flex
t-tune:
	python3 tools/tunings.py --check && python3 tools/tune.py --check
t-fx: build/pn-host
	cc -O2 -g -fsanitize=address,undefined -o build/fx tests/fx.c $(FX) -lm && cc -O2 -o build/hear tests/hear.c src/pn_hiss.c src/pn_track.c src/pn_split.c src/pn_midi.c -lm
	python3 tests/fx_test.py build/pn-host
.PHONY: package test t-awake t-wash t-shine t-flex t-chord t-track t-filt t-hiss t-switch t-lfo t-dm48 t-update t-mpe t-midi t-app t-tune t-fx
SDL2 ?= $(firstword $(wildcard /usr/lib/x86_64-linux-gnu/libSDL2-2.0.so.0 /usr/lib/aarch64-linux-gnu/libSDL2-2.0.so.0))
build/pn-host: $(SRC) $(wildcard src/*.h src/*.inc) build/host/libmbedtls.a
	mkdir -p build && cc -g -O2 $(F) -o $@ $(SRC) build/host/libmbedtls.a $(SDL2) -lm -lpthread -ldl
