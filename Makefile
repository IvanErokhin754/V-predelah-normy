# «В пределах нормы» — сборка.
#
#   make            собрать игру (./norma) и тесты ядра (./norma_tests)
#   make run        собрать и запустить
#   make test       собрать и прогнать тесты ядра
#   make clean      удалить всё собранное
#
#   make -j8              собирать в 8 потоков
#   make DEBUG=1          отладочная сборка (-O0 -g)
#   make CXX=clang++      другой компилятор
#   make SDL_LIBS="-L/путь -lSDL2"   указать SDL2 вручную, если не нашлась
#   make SYSTEM_SDL_HEADERS=1        системные заголовки SDL вместо src/engine/sdl_min.h
#
# Игра лежит в корне проекта и берёт данные из папки data/ рядом с собой,
# поэтому копировать ничего не нужно: правишь data/balance.ini — сразу видно в игре.

CXX      ?= c++
BUILD    := build
GAME     := norma
TESTS    := norma_tests

CXXFLAGS ?=
ifeq ($(DEBUG),1)
  OPT := -O0 -g
else
  OPT := -O2
endif
CXXFLAGS += -std=c++17 $(OPT) -Wall -Wextra -Wpedantic -MMD -MP

# --- SDL2 ---
# Сначала sdl2-config или pkg-config (Homebrew и пакеты Linux ставят их вместе с SDL2),
# иначе — поиск библиотеки по обычным местам.
ifeq ($(origin SDL_LIBS),undefined)
  SDL_LIBS := $(shell sdl2-config --libs 2>/dev/null || pkg-config --libs sdl2 2>/dev/null)
  ifeq ($(strip $(SDL_LIBS)),)
    SDL_FILE := $(firstword $(wildcard \
        /opt/homebrew/lib/libSDL2.dylib /usr/local/lib/libSDL2.dylib \
        /usr/lib/x86_64-linux-gnu/libSDL2.so /usr/lib/aarch64-linux-gnu/libSDL2.so \
        /usr/lib/libSDL2.so /usr/lib64/libSDL2.so \
        /usr/lib/x86_64-linux-gnu/libSDL2-2.0.so.0 /usr/lib/aarch64-linux-gnu/libSDL2-2.0.so.0 \
        /usr/lib/libSDL2-2.0.so.0 /usr/lib64/libSDL2-2.0.so.0))
    SDL_LIBS := $(if $(SDL_FILE),$(SDL_FILE),-lSDL2)
  endif
endif
ifeq ($(SYSTEM_SDL_HEADERS),1)
  GAME_FLAGS := -DNORMA_SYSTEM_SDL_HEADERS $(shell sdl2-config --cflags 2>/dev/null || pkg-config --cflags sdl2 2>/dev/null)
endif

# --- исходники ---
CORE_SRC := src/core/balance.cpp src/core/tasks.cpp src/core/scenarios.cpp src/core/game_state.cpp
GAME_SRC := src/main.cpp \
            src/engine/gl_min.cpp src/engine/font.cpp src/engine/texgen.cpp \
            src/engine/renderer.cpp src/engine/audio.cpp \
            src/game/level.cpp src/game/terminal.cpp src/game/game.cpp src/game/scenes.cpp
TEST_SRC := tests/core_tests.cpp

CORE_OBJ := $(CORE_SRC:%.cpp=$(BUILD)/%.o)
GAME_OBJ := $(GAME_SRC:%.cpp=$(BUILD)/%.o)
TEST_OBJ := $(TEST_SRC:%.cpp=$(BUILD)/%.o)

.PHONY: all run test clean

all: $(GAME) $(TESTS)

$(GAME): $(GAME_OBJ) $(CORE_OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(SDL_LIBS) $(LDFLAGS)

$(TESTS): $(TEST_OBJ) $(CORE_OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

# Ядро и тесты не зависят от SDL; игре — флаги SDL, если заданы.
$(BUILD)/src/core/%.o: src/core/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/tests/%.o: tests/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/src/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(GAME_FLAGS) -c $< -o $@

run: $(GAME)
	./$(GAME)

test: $(TESTS)
	./$(TESTS) data/balance.ini

clean:
	rm -rf $(BUILD) $(GAME) $(TESTS)

-include $(CORE_OBJ:.o=.d) $(GAME_OBJ:.o=.d) $(TEST_OBJ:.o=.d)
