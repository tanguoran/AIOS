OUT ?= .
CXXFLAGS ?= -Os
flags := -std=c++17 -Wall -Wextra -Wpedantic
headers := $(wildcard *.hpp *.h)

.PHONY: all test
all: $(OUT)/aios-core $(OUT)/aios-shell

.PHONY: guest
guest: all $(OUT)/aios-canvas $(OUT)/aios-protocol $(OUT)/aios-files

$(OUT)/aios-protocol: protocol_main.cpp arrange_service.cpp local_key.cpp voice.cpp inference.cpp ai_tools.cpp conversation.cpp conversation_context.cpp conversation_mcp.cpp protocol.cpp protocol_scenes.cpp protocol_ui.cpp folder_cards.cpp folder_jobs.cpp file_open.cpp personal_client.cpp raster.cpp display.cpp $(headers) Makefile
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

ifneq ($(SQLITE_DIR),)
$(OUT)/sqlite3.o: $(SQLITE_DIR)/sqlite3.c $(SQLITE_DIR)/sqlite3.h Makefile
	mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -Os -DNDEBUG -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_TEMP_STORE=3 -DSQLITE_DQS=0 -DSQLITE_DEFAULT_MEMSTATUS=0 -c $< -o "$@"
sqlite_deps := $(OUT)/sqlite3.o
sqlite_flags := -I$(SQLITE_DIR)
else
sqlite_flags := -I../.cache/json/include
sqlite_libs := -lsqlite3
endif

$(OUT)/aios-files: file_volume.cpp home_agent.cpp file_home.cpp file_store.cpp file_bytes.cpp file_queries.cpp file_operations.cpp file_mutations.cpp file_transfer.cpp $(headers) Makefile $(sqlite_deps)
	mkdir -p "$(@D)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(flags) $(sqlite_flags) $(filter %.cpp %.o,$^) $(LDFLAGS) $(LDLIBS) $(sqlite_libs) -o "$@"

$(OUT)/aios-core: main.cpp core.cpp server.cpp store.cpp personal_store.cpp $(headers) Makefile $(sqlite_deps)
	mkdir -p "$(@D)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(flags) $(sqlite_flags) $(filter %.cpp %.o,$^) $(LDFLAGS) $(LDLIBS) $(sqlite_libs) -o "$@"
$(OUT)/aios-shell: shell.cpp $(headers) Makefile
$(OUT)/test-store: test_store.cpp store.cpp store.hpp text.hpp Makefile

$(OUT)/aios-shell $(OUT)/test-store:
	mkdir -p "$(@D)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(flags) $(filter %.cpp,$^) $(LDFLAGS) $(LDLIBS) -o "$@"

test: all $(OUT)/test-store $(OUT)/test-protocol $(OUT)/test-scenes
	"$(OUT)/test-protocol"
	"$(OUT)/test-scenes"
	"$(OUT)/test-store"
	python3 test_shell.py "$(OUT)/aios-core" "$(OUT)/aios-shell"
	python3 test_ipc.py "$(OUT)/aios-core"
