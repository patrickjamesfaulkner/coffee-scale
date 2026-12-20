# Desktop tests for the scale (macOS or Linux; needs a C/C++ compiler and zlib).
# Runs the real ui/scale/settings/recipe code against LVGL with simulated touches,
# load cell readings and time.
#
#   make -C tests            recipe parser tests + touch tests + a short random "monkey" run
#   make -C tests monkey     long monkey run (40 seeds x 2000 actions)
#   make -C tests one T=name run one touch test
#
# LVGL_DIR must point at the lvgl 9.2.2 library (installed by the Arduino Library Manager).

LVGL_DIR ?= $(HOME)/Documents/Arduino/libraries/lvgl
SKETCH   := ..
BUILD    := build
CONF     := $(BUILD)/conf
ifeq ($(wildcard $(LVGL_DIR)/lvgl.h),)
  ifneq ($(MAKECMDGOALS),clean)
    $(error lvgl not found at $(LVGL_DIR): install lvgl 9.2.2 with the Library Manager, or pass LVGL_DIR=/path/to/lvgl)
  endif
endif
LV_SRCS  := $(shell find $(LVGL_DIR)/src -name '*.c' 2>/dev/null)
LV_OBJS  := $(patsubst $(LVGL_DIR)/src/%.c,$(BUILD)/lvgl/%.o,$(LV_SRCS))
APP      := $(SKETCH)/ui.cpp $(SKETCH)/settings.cpp $(SKETCH)/scale.cpp $(SKETCH)/cells.cpp $(SKETCH)/brew.cpp $(SKETCH)/guide.cpp $(SKETCH)/recipe.cpp $(SKETCH)/recipes.cpp
SAN      := -fsanitize=address,undefined -fno-omit-frame-pointer
# BOARD_HAS_PSRAM mirrors the ESP32-S3 build: LVGL uses the normal heap
CFLAGS   := -O1 -w -DBOARD_HAS_PSRAM -DLV_CONF_INCLUDE_SIMPLE -I$(CONF) -I$(LVGL_DIR) -I$(LVGL_DIR)/src
CXXFLAGS := -std=c++17 -O1 -g -Wall -Wno-missing-field-initializers -DBOARD_HAS_PSRAM -DLV_CONF_INCLUDE_SIMPLE \
            -Istubs -I$(CONF) -I$(LVGL_DIR) -I$(SKETCH) $(SAN)
RUN      := ASAN_OPTIONS=detect_leaks=0 ./$(BUILD)/simtest

test: $(BUILD)/recipe_test $(BUILD)/scale_test $(BUILD)/cells_test $(BUILD)/guide_test $(BUILD)/console_test $(BUILD)/simtest
	./$(BUILD)/recipe_test | tail -1
	./$(BUILD)/scale_test | tail -1
	./$(BUILD)/cells_test | tail -1
	./$(BUILD)/guide_test | tail -1
	./$(BUILD)/console_test | tail -1
	MONKEY_SEEDS=5 MONKEY_ACTIONS=1000 $(RUN)
	@if [ -x $(JSC) ]; then $(MAKE) --no-print-directory web; else echo "(no JavaScriptCore shell: skipping the web parser check)"; fi
	@if [ -x "$(CHROME)" ]; then $(MAKE) --no-print-directory webflow | tail -1; else echo "(no Chrome: skipping the web page flow test)"; fi

# The web page's brew-code parser must read codes exactly as the scale does
JSC := /System/Library/Frameworks/JavaScriptCore.framework/Versions/Current/Helpers/jsc
web: $(BUILD)/brewcode_check
	@python3 brewcode_corpus.py 1 > $(BUILD)/corpus.txt
	@./$(BUILD)/brewcode_check < $(BUILD)/corpus.txt > $(BUILD)/parse_c.txt
	@$(JSC) brewcode_check.js -- ../web/brewcode.js $(BUILD)/corpus.txt > $(BUILD)/parse_js.txt
	@if diff -q $(BUILD)/parse_c.txt $(BUILD)/parse_js.txt > /dev/null; then \
	  echo "web parser matches the scale on $$(wc -l < $(BUILD)/corpus.txt | tr -d ' ') codes ($$(grep -c '^OK' $(BUILD)/parse_c.txt) valid)"; \
	else diff $(BUILD)/parse_c.txt $(BUILD)/parse_js.txt | head -20; exit 1; fi

# The recipe page in demo mode, driven through its flows in headless Chrome
CHROME := /Applications/Google Chrome.app/Contents/MacOS/Google Chrome
webflow:
	@mkdir -p $(BUILD); rm -rf $(BUILD)/chrome; (python3 -m http.server 8799 --bind 127.0.0.1 --directory .. > /dev/null 2>&1 & echo $$! > $(BUILD)/server.pid); \
	for i in 1 2 3 4 5 6 7 8 9 10; do curl -s -o /dev/null http://127.0.0.1:8799/ && break; sleep 0.3; done; \
	"$(CHROME)" --headless=new --disable-gpu --no-first-run --user-data-dir=$(BUILD)/chrome --virtual-time-budget=20000 \
	    --dump-dom http://127.0.0.1:8799/tests/web_flow.html 2>/dev/null > $(BUILD)/webflow.html; \
	kill $$(cat $(BUILD)/server.pid); \
	python3 -c "import html,re,sys; t=html.unescape(re.search(r'<pre id=\"out\">(.*?)</pre>', open('$(BUILD)/webflow.html').read(), re.S).group(1)); print(t); sys.exit(0 if re.search(r' 0 failed\s*$$', t) else 1)"

$(BUILD)/brewcode_check: brewcode_check.cpp $(SKETCH)/recipe.cpp $(SKETCH)/recipe.h
	@mkdir -p $(BUILD)
	$(CXX) -std=c++17 -O1 -I$(SKETCH) brewcode_check.cpp $(SKETCH)/recipe.cpp -o $@

monkey: $(BUILD)/simtest
	MONKEY_SEEDS=40 MONKEY_ACTIONS=2000 $(RUN)

one: $(BUILD)/simtest
	MONKEY_SEEDS=0 $(RUN) $(T)

$(CONF)/lv_conf.h: $(SKETCH)/extras/lv_conf.h
	@mkdir -p $(CONF)
	cp $< $@

$(BUILD)/lvgl/%.o: $(LVGL_DIR)/src/%.c $(CONF)/lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/liblvgl.a: $(LV_OBJS)
	ar rcs $@ $^

$(BUILD)/font.o: $(SKETCH)/font_montserrat.c
	@mkdir -p $(BUILD)
	$(CC) -O1 -c $< -o $@

$(BUILD)/simtest: simtest.cpp platform.h $(APP) $(wildcard $(SKETCH)/*.h) $(BUILD)/liblvgl.a $(BUILD)/font.o
	$(CXX) $(CXXFLAGS) simtest.cpp $(APP) $(BUILD)/font.o $(BUILD)/liblvgl.a -lz -o $@

$(BUILD)/scale_test: scale_test.cpp $(SKETCH)/scale.cpp $(SKETCH)/scale.h
	@mkdir -p $(BUILD)
	$(CXX) -std=c++17 -O1 -g -Wall -I$(SKETCH) $(SAN) scale_test.cpp $(SKETCH)/scale.cpp -o $@

$(BUILD)/cells_test: cells_test.cpp platform.h $(SKETCH)/cells.cpp $(SKETCH)/cells.h
	@mkdir -p $(BUILD)
	$(CXX) -std=c++17 -O1 -g -Wall -Istubs -I$(SKETCH) $(SAN) cells_test.cpp $(SKETCH)/cells.cpp -o $@

$(BUILD)/guide_test: guide_test.cpp $(SKETCH)/guide.cpp $(SKETCH)/guide.h $(SKETCH)/recipe.cpp $(SKETCH)/recipe.h
	@mkdir -p $(BUILD)
	$(CXX) -std=c++17 -g -Wall -I$(SKETCH) $(SAN) guide_test.cpp $(SKETCH)/guide.cpp $(SKETCH)/recipe.cpp -o $@

$(BUILD)/console_test: console_test.cpp $(SKETCH)/console.cpp $(SKETCH)/recipes.cpp $(SKETCH)/recipe.cpp $(SKETCH)/guide.cpp \
                      $(SKETCH)/linkbuf.cpp $(SKETCH)/linkbuf.h $(SKETCH)/settings.cpp
	@mkdir -p $(BUILD)
	$(CXX) -std=c++17 -g -Wall -Istubs -I$(SKETCH) $(SAN) console_test.cpp $(SKETCH)/console.cpp $(SKETCH)/recipes.cpp \
	    $(SKETCH)/recipe.cpp $(SKETCH)/guide.cpp $(SKETCH)/linkbuf.cpp $(SKETCH)/settings.cpp -o $@

$(BUILD)/recipe_test: recipe_test.cpp $(SKETCH)/recipe.cpp $(SKETCH)/recipe.h
	@mkdir -p $(BUILD)
	$(CXX) -std=c++17 -g -Wall -I$(SKETCH) $(SAN) recipe_test.cpp $(SKETCH)/recipe.cpp -o $@

clean:
	rm -rf $(BUILD)

.PHONY: test monkey one web webflow clean
