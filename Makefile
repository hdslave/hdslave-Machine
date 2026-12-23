# hdslave Machine: a CLAP synth for the Akai MPC Sample (64-bit ARM Linux, Cortex-A55).
# Build inside a Linux arm64 image with ./build.sh, which runs `make all test`.
#   make            build/Machine.clap
#   make test       the checks against the built plug-in (tests/host.cpp) and the sound's fingerprint
#                   (tests/fingerprint.cpp: the output to the bit, against tests/fingerprint.txt)
#   make sanitize   the host tests against a build with AddressSanitizer and UBSan
#   make bench      build/bench: renders busy patches; tools/bench.sh counts its instructions
# The screen (ui/) builds on its own: make -C ui.
CXX ?= g++
OUT := build
WARN := -Wall -Wextra -Werror
# The MPC's cores. -ffp-contract=fast lets the compiler fuse multiply-adds; nothing here relies on IEEE errno, traps
# or exceptions.
OPT := -O3 -mcpu=cortex-a55 -ffp-contract=fast -fno-math-errno -fno-trapping-math
CXXFLAGS := -std=c++17 $(OPT) $(WARN) -fno-exceptions -fno-rtti -fvisibility=hidden -fPIC -Ithird_party/clap/include -Isrc
# Only clap_entry is exported; libstdc++ and libgcc are linked in so the MPC needs nothing beyond libc and libm.
LDFLAGS := -shared -s -static-libgcc -static-libstdc++ -Wl,--gc-sections -Wl,-z,now -Wl,-O1 -Wl,--version-script=src/exports.map

SOURCES := src/machine.cpp
HEADERS := $(wildcard src/*.h)
# The screen (ui/): built in when its sources are there, MACHINE_SCREEN on. UI_DIR names another copy.
UI_DIR ?= ui
UI_SOURCES := $(wildcard $(UI_DIR)/machine_ui.cpp $(UI_DIR)/context.cpp)
ifneq ($(UI_SOURCES),)
SCREEN := -DMACHINE_SCREEN=1 -I$(UI_DIR)
UI_OBJECTS := $(patsubst $(UI_DIR)/%.cpp,$(OUT)/ui/%.o,$(UI_SOURCES))
endif

.PHONY: all test bench clean fingerprint-update sanitize
all: $(OUT)/Machine.clap

$(OUT)/Machine.clap: $(SOURCES) $(HEADERS) $(UI_OBJECTS) src/exports.map Makefile
	@mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) $(SCREEN) $(SOURCES) $(UI_OBJECTS) $(LDFLAGS) -o $@

$(OUT)/ui/%.o: $(UI_DIR)/%.cpp $(wildcard $(UI_DIR)/*.h) Makefile
	@mkdir -p $(OUT)/ui
	$(CXX) -std=c++17 $(OPT) -fno-exceptions -fno-rtti -fvisibility=hidden -fPIC -Wall -Wextra -I$(UI_DIR) -c $< -o $@

$(OUT)/host: tests/host.cpp tests/wav.h src/melodee_screen.h src/sample_screen.h Makefile
	@mkdir -p $(OUT)
	$(CXX) -std=c++17 -O2 $(WARN) $(SCREEN) -Ithird_party/clap/include tests/host.cpp -ldl -o $@

$(OUT)/fingerprint: tests/fingerprint.cpp tests/fingerprint_scenarios.h Makefile
	@mkdir -p $(OUT)
	$(CXX) -std=c++17 -O2 $(WARN) -Ithird_party/clap/include tests/fingerprint.cpp -ldl -o $@

test: $(OUT)/Machine.clap $(OUT)/host $(OUT)/fingerprint
	$(OUT)/host $(OUT)/Machine.clap $(OUT)
	$(OUT)/fingerprint $(OUT)/Machine.clap tests/fingerprint.txt > /dev/null

# The sound's hashes after a change meant to change the sound (see tests/fingerprint.cpp).
fingerprint-update: $(OUT)/Machine.clap $(OUT)/fingerprint
	$(OUT)/fingerprint $(OUT)/Machine.clap > tests/fingerprint.txt

SAN := -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -g -O1
SAN_ENV := ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1:abort_on_error=1
sanitize: $(SOURCES) $(HEADERS) $(UI_SOURCES) tests/host.cpp tests/wav.h Makefile
	@mkdir -p $(OUT)/san
	$(CXX) -std=c++17 $(SAN) -mcpu=cortex-a55 $(WARN) -fPIC -shared -Ithird_party/clap/include -Isrc $(SCREEN) $(SOURCES) $(UI_SOURCES) -o $(OUT)/san/Machine.clap
	$(CXX) -std=c++17 $(SAN) $(WARN) $(SCREEN) -Ithird_party/clap/include tests/host.cpp -ldl -o $(OUT)/san/host
	$(SAN_ENV) $(OUT)/san/host $(OUT)/san/Machine.clap $(OUT)/san

$(OUT)/bench: tests/bench.cpp $(SOURCES) $(HEADERS) Makefile
	@mkdir -p $(OUT)
	$(CXX) -std=c++17 $(OPT) $(WARN) -g -Ithird_party/clap/include -Isrc tests/bench.cpp -o $@

bench: $(OUT)/bench

clean:
	rm -rf $(OUT)

# SP-16 build. The device draws the touch panel and shares the engine, row model and voice plots.
SP16_CXX ?= arm-linux-gnueabi-g++
SP16_OPT := -O3 -march=armv7-a -mtune=cortex-a9 -mfpu=neon -mfloat-abi=softfp -ffp-contract=fast -fno-math-errno -fno-trapping-math
SP16_FLAGS := $(subst $(OPT),$(SP16_OPT),$(CXXFLAGS)) -DMACHINE_SP16=1 -Iui -Ithird_party/sp16plugins
SP16_HEADERS := $(HEADERS) $(wildcard ui/*.h third_party/sp16plugins/sixteen/*.h) Makefile
SP16_TEST := -std=c++17 -O2 $(WARN) -Ithird_party/clap/include -Ithird_party/sp16plugins -Isrc -static-libgcc -static-libstdc++
SP16_RUN ?= qemu-arm -cpu cortex-a9 -L /opt/sp16/sysroot
.PHONY: sp16 sp16-test sp16-compare
sp16: $(OUT)/Machine-sp16.clap

$(OUT)/Machine-sp16.clap: $(SOURCES) ui/context.cpp $(SP16_HEADERS) src/exports.map
	@mkdir -p $(@D)
	$(SP16_CXX) $(SP16_FLAGS) $(SOURCES) ui/context.cpp $(LDFLAGS) -o $@

$(OUT)/sp16/%: tests/%.cpp $(wildcard tests/*.h) $(SP16_HEADERS)
	@mkdir -p $(@D)
	$(SP16_CXX) $(SP16_TEST) $< -ldl -o $@

$(OUT)/sp16/regression $(OUT)/sp16/compare: $(OUT)/sp16/%: tests/sp16-%.cpp tests/sp16_client.h $(SP16_HEADERS)
	@mkdir -p $(@D)
	$(SP16_CXX) $(SP16_FLAGS) $< -static-libgcc -static-libstdc++ -ldl -o $@

# Optional side-by-side check against the unmodified CLAP from a release ZIP.
SP16_REFERENCE ?= $(OUT)/reference.clap
sp16-compare: sp16 $(OUT)/sp16/compare $(SP16_REFERENCE)
	$(SP16_RUN) $(OUT)/sp16/compare "$(SP16_REFERENCE)" $(OUT)/Machine-sp16.clap

sp16-test: sp16 $(OUT)/sp16/panel $(OUT)/sp16/host $(OUT)/sp16/fingerprint $(OUT)/sp16/regression
	sp16-check-glibc $(OUT)/Machine-sp16.clap
	$(SP16_RUN) $(OUT)/sp16/regression $(OUT)/Machine-sp16.clap
	$(SP16_RUN) $(OUT)/sp16/panel $(OUT)/Machine-sp16.clap $(OUT)/sp16
	$(SP16_RUN) $(OUT)/sp16/host $(OUT)/Machine-sp16.clap $(OUT)/sp16
	$(SP16_RUN) $(OUT)/sp16/fingerprint $(OUT)/Machine-sp16.clap tests/fingerprint-sp16.txt
