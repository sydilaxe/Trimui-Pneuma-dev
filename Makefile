# make package -> build/Pneuma-mustardos.muxapp (Brick, Brick Hammer, Brick Pro).   pip install ziglang
ZIG ?= python3 -m ziglang
T := -target aarch64-linux-gnu.2.28
B := $(addprefix vendor/brickio/,usbaudio.c aring.c duplex.c tune.c kdrv.c midi.c perflog.c gfx.c)
SRC := src/main.c src/pn_split.c src/pn_midi.c src/pn_wind.c src/pn_mpe.c src/pn_scale.c vendor/brick_input.c $(B)
F := -std=gnu11 -Wall -Wextra -Wno-misleading-indentation -Wno-unused-result -Wno-missing-field-initializers -Wno-unused-parameter -Isrc -Ivendor -Ivendor/brickio -Ivendor/third_party/SDL2-2.30.9-headers
M := build/mux/Pneuma
package: build/pneuma
	mkdir -p $(M)/glyph
	cp build/pneuma vendor/templates/mustardos/*.sh vendor/tools/sysinfo.sh $(M)/ && cp glyph/pneuma.svg $(M)/glyph/
	sed -i 's/^APP=.*/APP=pneuma/; s/^# ICON: .*/# ICON: pneuma/; s/^# GRID: .*/# GRID: Pneuma/' $(M)/launch.sh $(M)/mux_launch.sh
	chmod +x $(M)/*.sh $(M)/pneuma && cd build/mux && zip -qr -FS ../Pneuma-mustardos.muxapp Pneuma
build/pneuma: $(SRC) $(wildcard src/*.h src/*.inc)
	mkdir -p build/sdl build/o && python3 vendor/tools/mksdlstub.py build/sdl/stub.c $(SRC)
	$(ZIG) cc $(T) -shared -Wl,-soname,libSDL2-2.0.so.0 -o build/sdl/libSDL2-2.0.so.0 build/sdl/stub.c
	for f in pn_split pn_midi pn_wind pn_mpe pn_scale; do $(ZIG) cc $(T) -mcpu=cortex_a53 -O3 -ffast-math -fno-finite-math-only $(F) -c -o build/o/$$f.o src/$$f.c || exit 1; done
	$(ZIG) cc $(T) -mcpu=cortex_a53 -O2 $(F) -o $@ src/main.c vendor/brick_input.c $(B) build/o/pn_split.o build/o/pn_midi.o build/o/pn_wind.o build/o/pn_mpe.o build/o/pn_scale.o build/sdl/libSDL2-2.0.so.0 -lm -lpthread -ldl -Wl,--allow-shlib-undefined -s
test: build/pn-host
	mkdir -p build && cc -g -fsanitize=address,undefined -o build/mpe_test tests/mpe_test.c src/pn_mpe.c src/pn_wind.c src/pn_scale.c -lm && build/mpe_test
	python3 tools/tunings.py --check
	python3 tests/midi_app_test.py build/pn-host && python3 tests/app_test.py build/pn-host && python3 tools/tune.py --check
SDL2 ?= $(firstword $(wildcard /usr/lib/x86_64-linux-gnu/libSDL2-2.0.so.0 /usr/lib/aarch64-linux-gnu/libSDL2-2.0.so.0))
build/pn-host: $(SRC) $(wildcard src/*.h src/*.inc)
	mkdir -p build && cc -g -O2 $(F) -o $@ $(SRC) $(SDL2) -lm -lpthread -ldl
