OUT ?= .
CXXFLAGS ?= -Os
flags := -std=c++17 -Wall -Wextra -Wpedantic
headers := $(wildcard *.hpp)

.PHONY: all test
all: $(OUT)/aios-core $(OUT)/aios-shell

.PHONY: guest
guest: all $(OUT)/aios-canvas $(OUT)/aios-protocol

$(OUT)/aios-protocol: protocol_main.cpp inference.cpp ai_tools.cpp conversation.cpp conversation_context.cpp protocol.cpp protocol_scenes.cpp protocol_ui.cpp raster.cpp display.cpp $(headers) Makefile
	mkdir -p "$(@D)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(flags) -O3 $(filter %.cpp,$^) $(LDFLAGS) $(LDLIBS) -lcurl -lssl -lcrypto -lz -pthread -o "$@"

$(OUT)/test-protocol: protocol.cpp test_protocol.cpp protocol.hpp text.hpp
	mkdir -p "$(@D)"
	$(CXX) $(flags) -O2 -fno-exceptions -fno-rtti $(filter %.cpp,$^) -o "$@"

$(OUT)/test-scenes: protocol.cpp protocol_scenes.cpp test_scenes.cpp $(headers)
	mkdir -p "$(@D)"
	$(CXX) $(flags) -O2 -fno-exceptions -fno-rtti $(filter %.cpp,$^) -o "$@"

$(OUT)/aios-canvas: canvas.cpp raster.cpp media.cpp display.cpp $(headers) stb_image.h Makefile
	mkdir -p "$(@D)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(flags) -O3 $(filter %.cpp,$^) $(LDFLAGS) $(LDLIBS) -o "$@"

$(OUT)/aios-core: main.cpp core.cpp server.cpp store.cpp $(headers) Makefile
$(OUT)/aios-shell: shell.cpp $(headers) Makefile
$(OUT)/test-store: test_store.cpp store.cpp store.hpp text.hpp Makefile

$(OUT)/aios-core $(OUT)/aios-shell $(OUT)/test-store:
	mkdir -p "$(@D)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(flags) $(filter %.cpp,$^) $(LDFLAGS) $(LDLIBS) -o "$@"

test: all $(OUT)/test-store $(OUT)/test-protocol $(OUT)/test-scenes
	"$(OUT)/test-protocol"
	"$(OUT)/test-scenes"
	"$(OUT)/test-store"
	python3 test_shell.py "$(OUT)/aios-core" "$(OUT)/aios-shell"
	python3 test_ipc.py "$(OUT)/aios-core"
