SHELL := /bin/bash
.DEFAULT_GOAL := help
export OPENSPEC_TELEMETRY := 0
export PATH := $(CURDIR)/node_modules/.bin:$(PATH)
APP := projects/christmas_ai
CORE := $(APP)/core/theater.c $(APP)/core/score.c
RIVER := $(APP)/core/jiangnan.c
RIVER_HEADERS := $(addprefix $(APP)/core/,jiangnan.h flight.h flight_art.h)
PAPER := artifacts/media/jiangnan.rgb565
RIVER_ART := artifacts/media/jiangnan-plate.png
LIB := artifacts/theater.so
BUNDLE := $(APP)/build/christmas_ai-system-update.irisfw
PORT ?= 8731
PYTHON ?= python3
PACKAGE ?= $(BUNDLE)
IDF := idf.py -C $(APP) -D IDF_TARGET=esp32s31
HOST_FLAGS := -std=c11 -Wall -Wextra -Werror -O2 -I$(APP)/core

.PHONY: help festival setup tools env-check demo doctor gsp-check spec-check test check media media-ready media-check quality-check perf-check sim build bundle local-check release-check lvgl-check smoke-glm session-bundle session-preview session-key daily-bundle

help:
	@echo 'make tools      OpenSpec、LVGL 字体与 ms_ui 图标工具、本地配置模板'
	@echo 'make setup      完整开发环境和官方示例（需联网）'
	@echo 'make sim        启动浏览器剧场（默认本地演示）'
	@echo 'make check      离线规格、程序及动画验证'
	@echo 'make quality-check   六幕画质对照和本机解码测试'
	@echo 'make perf-check LVGL 六幕及横滑性能验收'
	@echo 'make doctor / gsp-check / build / bundle / lvgl-check'
	@echo 'make session-bundle  单独构建支持 USB 临时导入的标准调试版'
	@echo 'make session-preview 隔离构建新版，保留已安装调试版的 ELF'
	@echo 'make daily-bundle    隔离构建个人自用版，USB 加密导入，设备加密保存'
	@echo 'make session-key     从本机 .env 向安装回执匹配的 USB 主机导入'
	@echo 'make local-check / release-check  检查指定 PACKAGE'
	@echo 'make smoke-glm  一轮真实语音与文本测试（可能计费）'

tools:
	npm ci --ignore-scripts --no-audit --no-fund
	@if [ ! -e .env ] && [ ! -L .env ]; then (umask 077; set -C; cat .env.example > .env); fi

setup: tools
	bash scripts/setup-esp.sh

doctor:
	@for bin in node openspec lv_font_conv $(PYTHON) ffmpeg ffprobe cc; do command -v $$bin || exit 1; done
	@./node_modules/.bin/openspec --version
	bash scripts/setup-esp.sh --doctor

env-check:
	$(PYTHON) scripts/local_env.py

gsp-check:
	bash scripts/setup-esp.sh --verify

spec-check:
	./node_modules/.bin/openspec validate --all --strict

artifacts:
	@mkdir -p artifacts

$(LIB): $(CORE) $(APP)/core/theater.h $(APP)/core/jiangnan.h Makefile | artifacts
	$(CC) $(HOST_FLAGS) -shared -fPIC $(CORE) -o $@.tmp -lm
	mv -f $@.tmp $@

artifacts/test-core: tests/core.c $(CORE) $(APP)/core/theater.h $(APP)/core/jiangnan.h | artifacts
	$(CC) $(HOST_FLAGS) tests/core.c $(CORE) -o $@ -lm

artifacts/test-countdown: tests/countdown.c $(APP)/core/countdown.c $(APP)/core/theater.h | artifacts
	$(CC) $(HOST_FLAGS) tests/countdown.c $(APP)/core/countdown.c -o $@

artifacts/test-jiangnan: tests/jiangnan.c $(RIVER) $(RIVER_HEADERS) | artifacts
	$(CC) $(HOST_FLAGS) tests/jiangnan.c $(RIVER) -o $@

artifacts/river-static.o: $(RIVER) $(APP)/core/jiangnan.h | artifacts
	$(CC) $(HOST_FLAGS) -DJIANGNAN_NO_FLIGHT -Djiangnan_render=jiangnan_static_scene -c $(RIVER) -o $@

artifacts/test-flight: tests/flight.c $(RIVER) $(RIVER_HEADERS) artifacts/river-static.o
	$(CC) $(HOST_FLAGS) tests/flight.c $(RIVER) artifacts/river-static.o -o $@

artifacts/test-cues: tests/cues.c $(CORE) $(APP)/core/theater.h | artifacts
	$(CC) $(HOST_FLAGS) tests/cues.c $(CORE) -o $@ -lm

test: $(LIB) artifacts/test-core artifacts/test-countdown artifacts/test-jiangnan artifacts/test-flight artifacts/test-cues
	node sdk/ms_ui/generate.cjs --check
	node --check $(APP)/sim/app.js
	./artifacts/test-core
	./artifacts/test-cues
	./artifacts/test-countdown
	./artifacts/test-jiangnan
	./artifacts/test-flight
	node tests/calendar.cjs
	node tests/voice.cjs
	$(PYTHON) sdk/ms_direct/tests/test_host.py
	$(PYTHON) -m unittest discover -s tests

# Combine the unobstructed sky with the later family scene. Feather through
# the blue haze below the former star trail, above the bridge and walkers.
$(RIVER_ART): $(APP)/art/jiangnan.png $(APP)/art/jiangnan-family.png Makefile
	@mkdir -p artifacts/media
	ffmpeg -v error -y -i "$<" -i "$(word 2,$^)" \
	    -filter_complex "[0:v]format=gbrp[sky];[1:v]format=gbrp[bank];[sky][bank]blend=all_expr='B+(A-B)*clip((0.47-0.25*X/W-Y/H)*42,0,1)',format=rgb24" \
	    -frames:v 1 -c:v png -f image2 -update 1 "$@.tmp" && mv -f "$@.tmp" "$@"

$(PAPER): $(RIVER_ART) Makefile
	@mkdir -p artifacts/media
	ffmpeg -v error -y -i "$<" -vf scale=320:320:flags=lanczos,format=yuv444p,unsharp=5:5:0.38:5:5:0 -pix_fmt rgb565le -f rawvideo "$@.tmp" && mv -f "$@.tmp" "$@"

.PHONY: sleigh-art
sleigh-art: | artifacts
	$(CC) $(HOST_FLAGS) tools/art/sleigh.c $$(pkg-config --cflags --libs cairo) -lm -o artifacts/sleigh-art
	artifacts/sleigh-art > artifacts/flight_art.h && mv -f artifacts/flight_art.h $(APP)/core/flight_art.h

artifacts/river: tools/art/festival.c $(RIVER) $(RIVER_HEADERS) | artifacts
	$(CC) $(HOST_FLAGS) tools/art/festival.c $(RIVER) -o $@

artifacts/media/5.mp4 artifacts/media/dim.mp4: artifacts/river $(PAPER)
	@set -o pipefail; artifacts/river $(if $(findstring dim,$@),dim,lit) < $(PAPER) | ffmpeg -v error -y -f rawvideo -pixel_format rgb565le -video_size 320x320 -framerate 30 -i pipe:0 -an -c:v libx264 -preset slow -refs 3 -pix_fmt yuv420p -crf 15 -movflags +faststart -f mp4 $@.tmp && mv -f $@.tmp $@

artifacts/media/5.jpg: artifacts/media/5.mp4
	ffmpeg -v error -y -ss 4 -i "$<" -frames:v 1 -q:v 2 "$@"

festival: artifacts/media/5.jpg artifacts/media/dim.mp4

# Entering a scene must reveal its actual opening frame, not a mid-scene thumbnail.
define prepare_stills
	@set -e; for src in artifacts/media/{0,1,2,3,4,5,dim}.mp4; do \
		out="artifacts/media/start$$(basename "$$src" .mp4).jpg"; \
		if [ ! -s "$$out" ] || [ "$$src" -nt "$$out" ]; then \
			ffmpeg -v error -y -i "$$src" -frames:v 1 -q:v 2 -f image2 -update 1 -c:v mjpeg "$$out.tmp"; \
			mv -f "$$out.tmp" "$$out"; \
		fi; \
	done
endef

media: festival
	$(PYTHON) scripts/media.py
	$(prepare_stills)

media-ready: festival
	@for item in artifacts/media/{0,1,2,3,4}.{mp4,jpg} artifacts/media/{preview.mp4,cold.jpg,snow.bin}; do \
		if [ ! -s "$$item" ] || [ scripts/media.py -nt "$$item" ] || [ irisfws/6bea7bca88d3.irisfw -nt "$$item" ]; then \
			$(PYTHON) scripts/media.py || exit 1; break; \
		fi; done
	$(prepare_stills)

media-check: media-ready
	$(PYTHON) scripts/verify_media.py

quality-check: media-check
	$(PYTHON) scripts/compare_media.py "$(RIVER_ART)"
	bash tools/lvgl/bench.sh

check: spec-check test media-check

sim: $(LIB) media-ready
	$(PYTHON) $(APP)/sim/service.py --port $(PORT)

smoke-glm: $(LIB)
	$(PYTHON) scripts/smoke_glm.py --live

build: $(PAPER)
	source scripts/esp-env.sh && $(IDF) build

bundle: media-ready
	source scripts/esp-env.sh && $(IDF) build system-update-bundle
	$(PYTHON) scripts/check_daily.py "$(BUNDLE)"

daily-bundle: media-ready
	bash scripts/build-session.sh --daily

session-bundle: media-ready
	bash scripts/build-session.sh

session-preview: media-ready
	bash scripts/build-session.sh --preview

session-key:
	@.tools/iris/bin/python scripts/session_run.py --import-key

lvgl-check: $(PAPER)
	bash tools/lvgl/check.sh

perf-check: lvgl-check
	.tools/lvgl-build/preview --perf

demo: $(PAPER)
	bash tools/lvgl/demo.sh

local-check:
	$(PYTHON) scripts/release_check.py "$(PACKAGE)" --local

release-check:
	$(PYTHON) scripts/release_check.py "$(PACKAGE)"
