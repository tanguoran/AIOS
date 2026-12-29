# Invoked by tools/orbit-build.sh inside the ARM64 Lima builder.
CXX := $(abspath ../output/host/bin/aarch64-buildroot-linux-musl-g++)
COMMON := -std=c++17 -O2 -g0 -fno-exceptions -fno-rtti -Wall -Wextra -Wpedantic -DAIOS_ORBIT -DAIOS_WEB_CARDS -Iproject/src -Iproject/orbit
SYSROOT := $(abspath sysroot)
LIB := $(SYSROOT)/usr/lib/aarch64-linux-gnu
PKG := PKG_CONFIG_LIBDIR=$(LIB)/pkgconfig:$(SYSROOT)/usr/share/pkgconfig PKG_CONFIG_SYSROOT_DIR=$(SYSROOT) $(LIB)/ld-linux-aarch64.so.1 --library-path $(LIB) $(SYSROOT)/usr/bin/pkgconf
WPE := $(shell $(PKG) --cflags --libs wpe-webkit-2.0 wpe-platform-headless-2.0 libsoup-3.0)
HOST := protocol_main arrange_service local_key voice linux_host inference ai_tools conversation conversation_context conversation_mcp protocol protocol_scenes protocol_ui folder_cards folder_jobs file_open personal_client raster display
BROWSER := browser controls native_binding native_input native_paint surface session
objects = $(addprefix obj/,$(addsuffix .o,$1))
BIN := bin/aios-protocol bin/aios-core bin/orbit bin/orbit-launch bin/web-runtime bin/cards-runtime bin/orbit-site bin/orbit-egress
all: $(BIN)
obj bin:
	mkdir -p $@
obj/%.o: project/src/%.cpp project/orbit/Build.mk | obj
	$(CXX) $(COMMON) -MMD -MP -c $< -o $@
obj/%.o: project/orbit/%.cpp project/orbit/Build.mk | obj
	$(CXX) $(COMMON) -MMD -MP -c $< -o $@
bin/aios-protocol: $(call objects,$(HOST) $(BROWSER) bridge intent host downloads card_manager card_services) | bin
	$(CXX) -static $^ -lcurl -lssl -lcrypto -lz -pthread -o $@
obj/personal_store.o: COMMON += -Isqlite
obj/sqlite3.o: sqlite/sqlite3.c project/orbit/Build.mk | obj
	$(CXX) -x c -std=c11 -Os -DNDEBUG -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_TEMP_STORE=3 -DSQLITE_DQS=0 -DSQLITE_DEFAULT_MEMSTATUS=0 -c $< -o $@
bin/aios-core: $(call objects,main core server store personal_store sqlite3) | bin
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
bin/web-runtime: $(addprefix project/orbit/,runtime.cpp engine.cpp surface.cpp api.hpp engine.hpp surface.hpp site.hpp wpe-download.hpp download_wire.hpp wpe-input.hpp Build.mk) project/src/native_event.hpp project/src/surface_source.hpp project/src/text.hpp | bin
	g++ --sysroot=$(SYSROOT) $(COMMON) -Wl,-rpath-link,$(LIB) $(filter %.cpp,$^) $(LIB)/libstdc++.so.6 $(WPE) -o $@
bin/cards-runtime: $(addprefix project/orbit/,cards-runtime.cpp widget-sdk.hpp widget-markup.hpp widget-drawing.hpp surface.cpp surface.hpp Build.mk) project/src/native_event.hpp project/src/surface_source.hpp | bin
	g++ --sysroot=$(SYSROOT) $(COMMON) -Wl,-rpath-link,$(LIB) $(filter %.cpp,$^) $(LIB)/libstdc++.so.6 $(WPE) -o $@
-include $(wildcard obj/*.d)
