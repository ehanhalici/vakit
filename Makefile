CXX ?= g++
CC ?= gcc
CXXFLAGS = -std=c++17 -O2 -Wall -Wextra
SOFA = sofa/20231011/c/src
BUILD = build

SOFA_OBJS = $(patsubst $(SOFA)/%.c,$(BUILD)/sofa/%.o,$(filter-out $(SOFA)/t_sofa_c.c,$(wildcard $(SOFA)/*.c)))
CORE_OBJS = $(BUILD)/sun.o $(BUILD)/moon.o $(BUILD)/prayer.o $(BUILD)/hijri.o $(BUILD)/places.o \
	$(BUILD)/settings.o
LIB = $(BUILD)/libvakit.a
TESTS = $(BUILD)/test_settings $(BUILD)/test_places $(BUILD)/test_sun $(BUILD)/test_moon $(BUILD)/test_hijri $(BUILD)/test_prayer \
	$(BUILD)/test_diyanet

# ImGui arayüzü. Silinince bu bölüm, main.cpp, ui/ ve imgui/ gider.
UI_SRCS = main.cpp ui/map.cpp imgui/imgui.cpp imgui/imgui_draw.cpp imgui/imgui_tables.cpp \
	imgui/imgui_widgets.cpp imgui/backends/imgui_impl_glfw.cpp \
	imgui/backends/imgui_impl_opengl3.cpp
UI_OBJS = $(patsubst %.cpp,$(BUILD)/ui/%.o,$(UI_SRCS))

.PHONY: all run lib test clean moon-data

all: main

run: main
	./main

lib: $(LIB)

# `make -j5 test` hepsini aynı anda çalıştırır.
test: $(TESTS:%=run-%)

run-$(BUILD)/test_%: $(BUILD)/test_%
	$<

main: $(UI_OBJS) $(LIB)
	$(CXX) $^ -lglfw -lGL -ldl -lpthread -o $@

$(LIB): $(CORE_OBJS) $(SOFA_OBJS)
	rm -f $@
	ar rcs $@ $^

$(BUILD)/sofa/%.o: $(SOFA)/%.c
	@mkdir -p $(@D)
	$(CC) -O2 -c $< -o $@

$(BUILD)/%.o: src/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -MMD -I$(SOFA) -c $< -o $@

$(BUILD)/ui/%.o: %.cpp
	@mkdir -p $(@D)
	$(CXX) -std=c++17 -O2 -Wall -MMD -Iimgui -Iimgui/backends -c $< -o $@

$(BUILD)/test_%: tests/test_%.cpp tests/check.hpp $(LIB)
	$(CXX) $(CXXFLAGS) -I$(SOFA) -pthread $< $(LIB) -o $@

# src/moon_data.inc depoda durur; yalnız yeniden üretmek için (önce tools/fetch_moon_vectors.py).
moon-data: tools/build_moon.cpp $(SOFA_OBJS)
	$(CXX) $(CXXFLAGS) -I$(SOFA) $^ -o $(BUILD)/build_moon
	$(BUILD)/build_moon 16 17 src/moon_data.inc

clean:
	rm -rf $(BUILD) main

-include $(CORE_OBJS:.o=.d) $(UI_OBJS:.o=.d)
