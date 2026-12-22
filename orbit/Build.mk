# Invoked by tools/orbit-build.sh inside the ARM64 Lima builder.
CXX := $(abspath ../output/host/bin/aarch64-buildroot-linux-musl-g++)
COMMON := -std=c++17 -O2 -g0 -fno-exceptions -fno-rtti -Wall -Wextra -Wpedantic -DAIOS_ORBIT -Iproject/src -Iproject/orbit
SYSROOT := $(abspath sysroot)
LIB := $(SYSROOT)/usr/lib/aarch64-linux-gnu
PKG := PKG_CONFIG_LIBDIR=$(LIB)/pkgconfig:$(SYSROOT)/usr/share/pkgconfig PKG_CONFIG_SYSROOT_DIR=$(SYSROOT) $(LIB)/ld-linux-aarch64.so.1 --library-path $(LIB) $(SYSROOT)/usr/bin/pkgconf
WPE := $(shell $(PKG) --cflags --libs wpe-webkit-2.0 wpe-platform-headless-2.0)
HOST := protocol_main inference ai_tools conversation conversation_context protocol protocol_scenes protocol_ui raster display
BROWSER := browser controls native_binding native_input native_paint surface session
objects = $(addprefix obj/,$(addsuffix .o,$1))
BIN := bin/aios-protocol bin/aios-core bin/orbit bin/orbit-launch bin/web-runtime bin/orbit-site bin/orbit-egress
all: $(BIN)
obj bin:
	mkdir -p $@
obj/%.o: project/src/%.cpp project/orbit/Build.mk | obj
	$(CXX) $(COMMON) -MMD -MP -c $< -o $@
obj/%.o: project/orbit/%.cpp project/orbit/Build.mk | obj
	$(CXX) $(COMMON) -MMD -MP -c $< -o $@
bin/aios-protocol: $(call objects,$(HOST) $(BROWSER) bridge intent host) | bin
	$(CXX) -static $^ -lcurl -lssl -lcrypto -lz -pthread -o $@
bin/aios-core: $(call objects,main core server store) | bin
	$(CXX) -static $^ -o $@
bin/orbit: $(call objects,$(BROWSER) raster orbit-main) | bin
	$(CXX) -static $^ -o $@
obj/orbit-main.o: project/orbit/main.cpp project/orbit/Build.mk | obj
	$(CXX) $(COMMON) -MMD -MP -c $< -o $@
bin/orbit-launch: obj/launch.o | bin
	$(CXX) -static $^ -o $@
bin/orbit-site: obj/site.o | bin
	$(CXX) -static $^ -o $@
bin/orbit-egress: obj/egress.o | bin
	$(CXX) -static $^ -o $@
bin/web-runtime: $(addprefix project/orbit/,runtime.cpp engine.cpp surface.cpp api.hpp engine.hpp surface.hpp site.hpp Build.mk) project/src/native_event.hpp | bin
	g++ --sysroot=$(SYSROOT) $(COMMON) -Wl,-rpath-link,$(LIB) $(filter %.cpp,$^) $(LIB)/libstdc++.so.6 $(WPE) -o $@
-include $(wildcard obj/*.d)
