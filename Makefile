.PHONY: setup build run debug test test-host clean
.DEFAULT_GOAL := build

# Optional Orbit lab. Keep WPE out of the standard boot and test targets.
ORBIT_MODE ?= C
.PHONY: orbit-build test-orbit-controls test-orbit test-orbit-extra utm-orbit connect-orbit
orbit-build: out/images/.built
	@bash tools/orbit-build.sh
	@touch out/orbit/.built

out/orbit/.built: out/images/.built $(wildcard orbit/*) tools/orbit-build.sh \
	tools/cross/voice.py tools/cross/voice-arm64.lock tools/cross/mandarin.py \
	tools/cross/voice_mandarin.cpp tools/cross/compile_guest.py \
	tools/cross/orbit_web.py tools/cross/orbit_deps.py tools/cross/orbit_root.py tools/cross/image.py
	@$(MAKE) orbit-build

.PHONY: test-orbit-policy test-orbit-web test-orbit-intent utm-orbit-web
test-orbit-policy:
	@mkdir -p out/host
	$(CXX) $(AI_CXXFLAGS) -Iorbit orbit/test-egress.cpp -o out/host/test-orbit-policy
	@out/host/test-orbit-policy

test-orbit-intent:
	@bash tools/setup-json.sh
	@mkdir -p out/host
	$(CXX) $(AI_CXXFLAGS) -Iorbit orbit/intent.cpp orbit/controls.cpp src/native_binding.cpp orbit/test-intent.cpp -o out/host/test-orbit-intent
	@out/host/test-orbit-intent
	@python3 -B tools/test-orbit-packaging.py

test-orbit-controls: test-orbit-policy test-orbit-intent
	@bash tools/setup-json.sh
	@mkdir -p out/host
	$(CXX) $(AI_CXXFLAGS) -Iorbit orbit/browser.cpp orbit/controls.cpp src/native_binding.cpp src/native_input.cpp src/native_paint.cpp orbit/test-controls.cpp src/raster.cpp -o out/host/test-orbit-controls
	@out/host/test-orbit-controls

test-orbit: out/orbit/.built test-orbit-controls
	@python3 -B tools/test-orbit.py

test-orbit-web: out/orbit/.built test-orbit-policy
	@python3 -B tools/test-orbit-web.py

.PHONY: test-orbit-media utm-orbit-media utm-orbit-media-a
test-orbit-media: out/orbit/.built
	@python3 -B tools/test-orbit-media.py --audio

utm-orbit-media: out/orbit/.built
	@python3 -B tools/utm-orbit.py W --media package

utm utm-orbit-media-a: out/orbit/.built
	@python3 -B tools/utm-orbit.py WA --scene --media package

utm-orbit-web: out/orbit/.built
	@python3 -B tools/utm-orbit.py W package

.PHONY: utm-canvas-preview
utm-canvas-preview: out/orbit/.built
	@python3 -B tools/utm-orbit.py W --preview package

.PHONY: utm-canvas-a connect-canvas-a test-canvas-a
utm-canvas-a: out/orbit/.built
	@python3 -B tools/utm-orbit.py WA --scene package

connect-canvas-a:
	@python3 -B tools/utm-orbit.py WA --scene connect

.PHONY: test-input
test-input:
	@mkdir -p out/host
	@python3 -B tools/ime_data.py build/native-assets
	$(CXX) $(AI_CXXFLAGS) tools/test-input.cpp src/native_input.cpp -o out/host/test-input
	@out/host/test-input build/native-assets/ime.bin

test-canvas-a:
	@bash tools/setup-json.sh
	@mkdir -p out/host
	$(CXX) $(AI_CXXFLAGS) -Iorbit orbit/controls.cpp src/native_binding.cpp orbit/test-scene.cpp -o out/host/test-scene
	@out/host/test-scene
	$(CXX) $(AI_CXXFLAGS) tools/test-native-binding.cpp src/native_binding.cpp src/native_input.cpp src/native_paint.cpp src/raster.cpp -o out/host/test-native-binding
	@out/host/test-native-binding
	$(CXX) $(AI_CXXFLAGS) -Iorbit orbit/browser.cpp orbit/controls.cpp src/native_binding.cpp src/native_input.cpp src/native_paint.cpp tools/test-external.cpp src/protocol.cpp src/raster.cpp -o out/host/test-external
	@out/host/test-external

test-orbit-extra: out/orbit/.built
	@python3 -B tools/test-orbit-extra.py
	@python3 -B tools/test-orbit-fault.py

utm-orbit: out/orbit/.built
	@python3 -B tools/utm-orbit.py "$(ORBIT_MODE)" package

connect-orbit:
	@python3 -B tools/utm-orbit.py "$(ORBIT_MODE)" connect

INPUTS := Config.in external.desc external.mk tools/builder.sh tools/build-linux.sh tools/sqlite_source.py \
	tools/versions.sh $(wildcard src/*.cpp src/*.hpp src/*.h prototype/media/*.jpg prototype/media/*.mp4) tools/type-atlas.mm tools/ime_data.py tools/ime-data.lock tools/prepare-media.py src/Makefile \
	$(shell find board configs package -type f)

setup:
	@bash tools/setup-json.sh
	@tools/builder.sh setup

build:
	@tools/builder.sh build

out/images/.built: $(INPUTS)
	@$(MAKE) build

run: out/images/.built
	@tools/run.sh run

debug: out/images/.built
	@tools/run.sh debug

.PHONY: test-capability-guide
test-capability-guide:
	@python3 -B tools/check-capabilities.py --check
	@python3 -B tools/test-capability-guide.py

test-host: test-input test-window-manager test-arrange test-capability-guide test-protocol-cli test-ai test-planning test-mcp test-web-card
	@python3 -B tools/test-utm-text.py
	@$(MAKE) -C src test OUT="$(CURDIR)/out/host"

.PHONY: test-ai test-cloud test-online test-live run-cloud connect test-canvas02 utm02 test-composition dial02 connect02
AI_CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Wpedantic -fno-exceptions -fno-rtti -I.cache/json/include -Isrc
.PHONY: test-web-card
test-web-card:
	@test -r .cache/json/include/nlohmann/json.hpp || bash tools/setup-json.sh
	@mkdir -p out/host
	$(CXX) $(AI_CXXFLAGS) -UNDEBUG -DAIOS_WEB_CARDS tools/test-web-card.cpp src/core.cpp src/store.cpp src/personal_store.cpp -lsqlite3 -o out/host/test-web-card
	@out/host/test-web-card

.PHONY: test-mcp
test-mcp:
	@test -r .cache/json/include/nlohmann/json.hpp || bash tools/setup-json.sh
	@mkdir -p out/host
	$(CXX) $(AI_CXXFLAGS) tools/test-mcp.cpp -o out/host/test-mcp
	@out/host/test-mcp
	@python3 -B tools/test-mcp-stdio.py out/host/test-mcp
	$(CXX) $(AI_CXXFLAGS) -Iorbit orbit/controls.cpp src/native_binding.cpp orbit/test-mcp-tools.cpp -o out/host/test-orbit-mcp-tools
	@out/host/test-orbit-mcp-tools
	$(CXX) $(AI_CXXFLAGS) -Iorbit src/ai_tools.cpp src/protocol.cpp src/protocol_scenes.cpp orbit/controls.cpp src/native_binding.cpp tools/test-capabilities.cpp -o out/host/test-capabilities
	@out/host/test-capabilities

test-ai: test-composition
	@python3 -B tools/test-ai-start.py
	@bash tools/setup-json.sh
	@mkdir -p out/host
	$(CXX) $(AI_CXXFLAGS) tools/test-inference.cpp -lcurl $$(pkg-config --cflags --libs libcrypto 2>/dev/null || echo -lcrypto) -o out/host/test-inference
	$(CXX) $(AI_CXXFLAGS) src/ai_tools.cpp src/protocol.cpp src/protocol_scenes.cpp tools/test-ai-tools.cpp -o out/host/test-ai-tools
	@out/host/test-inference
	@out/host/test-ai-tools

test-composition:
	@bash tools/setup-json.sh
	@mkdir -p out/host
	@python3 tools/compose-dial.py >out/host/dial.json
	$(CXX) $(AI_CXXFLAGS) tools/test-prefab.cpp -o out/host/test-prefab
	@out/host/test-prefab
	$(CXX) $(AI_CXXFLAGS) src/ai_tools.cpp src/protocol.cpp src/protocol_scenes.cpp src/protocol_ui.cpp src/raster.cpp tools/test-composition.cpp -o out/host/test-composition
	@out/host/test-composition

.PHONY: test-assist
test-assist:
	@test -r build/native-assets/type.bin || { echo 'Missing font atlas. Run make build first.' >&2; exit 1; }
	@test -r .cache/json/include/nlohmann/json.hpp || bash tools/setup-json.sh
	@mkdir -p out/host
	$(CXX) $(AI_CXXFLAGS) src/ai_tools.cpp src/protocol.cpp src/protocol_scenes.cpp src/protocol_ui.cpp src/raster.cpp tools/test-assist.cpp -o out/host/test-assist
	@out/host/test-assist

.PHONY: test-arrange
test-arrange:
	@mkdir -p out/host
	$(CXX) $(AI_CXXFLAGS) tools/test-arrange.cpp src/protocol.cpp -o out/host/test-arrange
	@out/host/test-arrange

.PHONY: test-planning test-context-guest
test-planning:
	@test -r .cache/json/include/nlohmann/json.hpp || bash tools/setup-json.sh
	@mkdir -p out/host
	$(CXX) $(AI_CXXFLAGS) tools/test-context.cpp -o out/host/test-context
	$(CXX) $(AI_CXXFLAGS) tools/test-planning.cpp -o out/host/test-planning
	$(CXX) $(AI_CXXFLAGS) tools/test-agent.cpp -o out/host/test-agent
	$(CXX) $(AI_CXXFLAGS) src/protocol.cpp src/protocol_scenes.cpp src/protocol_ui.cpp src/raster.cpp tools/test-result.cpp -o out/host/test-result
	@out/host/test-context
	@out/host/test-planning
	@out/host/test-agent
	@out/host/test-result

test-context-guest: out/images/.built
	@python3 -B tools/test-context-guest.py

test-canvas02: out/images/.built
	@python3 tools/test-canvas02.py
	@python3 tools/test-prefab-boot.py

utm02: out/images/.built
	@python3 tools/utm-canvas02.py package

dial02:
	@mkdir -p out/host
	@python3 tools/compose-dial.py >out/host/dial.json
	@python3 tools/utm-canvas02.py send out/host/dial.json

connect02:
	@python3 tools/utm-connect.py --canvas02

run-cloud: out/images/.built
	@tools/run-cloud.sh

test-cloud: out/images/.built
	@python3 tools/test-cloud.py
	@python3 -B tools/test-tool-chain.py
	@python3 -B tools/test-recovery.py
	@python3 -B tools/test-context-guest.py

.PHONY: test-recovery
test-recovery: out/images/.built
	@python3 -B tools/test-recovery.py

test-online: out/images/.built
	@python3 tools/test-cloud.py --online

test-live: out/images/.built
	@python3 tools/test-cloud.py --live

connect:
	@python3 tools/utm-connect.py

.PHONY: test-window-manager
test-window-manager:
	@mkdir -p out/host
	$(CXX) $(AI_CXXFLAGS) tools/test-window-manager.cpp -o out/host/test-window-manager
	@out/host/test-window-manager

.PHONY: test-protocol-cli test-protocol test-render test-board-controls test-board-motion
test-board-motion:
	@mkdir -p out/host
	$(CXX) $(AI_CXXFLAGS) tools/test-board-motion.cpp src/protocol.cpp src/protocol_scenes.cpp src/protocol_ui.cpp src/raster.cpp -o out/host/test-board-motion
	@out/host/test-board-motion

test-board-controls:
	@mkdir -p out/host
	$(CXX) $(AI_CXXFLAGS) tools/test-board-controls.cpp src/protocol.cpp src/protocol_scenes.cpp src/protocol_ui.cpp src/raster.cpp -o out/host/test-board-controls
	@out/host/test-board-controls

test-render: out/images/.built test-board-controls test-board-motion
	@mkdir -p out/host
	$(CXX) -O2 -std=c++17 -Wall -Wextra -Wpedantic -fno-exceptions -fno-rtti -Isrc tools/test-protocol-render.cpp src/protocol.cpp src/protocol_scenes.cpp src/protocol_ui.cpp src/raster.cpp -o out/host/test-render
	@out/host/test-render

out/host/protocol-cli: src/protocol_cli.mm src/protocol.cpp src/protocol.hpp src/text.hpp
	@mkdir -p out/host
	clang++ -std=c++17 -Os -Wall -Wextra -Wpedantic -fobjc-arc -fno-exceptions -fno-rtti src/protocol_cli.mm src/protocol.cpp -framework Foundation -o $@

test-protocol-cli: out/host/protocol-cli
	@python3 tools/test-protocol-cli.py out/host/protocol-cli

test-protocol: out/images/.built
	@python3 tools/test-protocol.py

test: test-host out/images/.built
	@cd out/images && shasum -a 256 -c SHA256SUMS
	@python3 tools/check-image.py
	@python3 tools/test-package.py
	@python3 tools/test-boot.py

clean:
	@rm -rf out/images out/host

.PHONY: utm canvas test-canvas test-media
canvas: out/images/.built
	@python3 tools/package-utm.py

test-canvas: out/images/.built
	@python3 tools/test-canvas.py

test-media:
	@python3 tools/prepare-media.py
	@mkdir -p out/host
	$(CXX) -std=c++17 -O3 -fno-exceptions -fno-rtti -Wall -Wextra -Wpedantic \
		-DAIOS_MEDIA_PATH='"build/native-assets/media.bin"' \
		src/media.cpp src/test_media.cpp -o out/host/test-media
	@out/host/test-media
