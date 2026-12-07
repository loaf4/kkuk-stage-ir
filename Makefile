CXX ?= g++
CXXFLAGS ?= -O2
LDFLAGS ?=
BUILD ?= build

ALL_CXXFLAGS = -std=c++20 -Wall -Wextra -Wpedantic -Wshadow $(CXXFLAGS)
ALL_CPPFLAGS = -Isrc -isystem third_party -MMD -MP $(CPPFLAGS)

SRCS := $(wildcard src/*.cpp)
OBJS := $(SRCS:%.cpp=$(BUILD)/%.o)

SANITIZE := -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all

.PHONY: all debug clean

all: $(BUILD)/stage2

$(BUILD)/stage2: $(OBJS)
	$(CXX) $(ALL_CXXFLAGS) $^ -o $@ $(LDFLAGS)

$(BUILD)/%.o: %.cpp
	@mkdir -p $(@D)
	$(CXX) $(ALL_CPPFLAGS) $(ALL_CXXFLAGS) -c $< -o $@

debug:
	$(MAKE) BUILD=build-debug CXXFLAGS="-O1 -g $(SANITIZE)" LDFLAGS="$(SANITIZE)" all

clean:
	rm -rf build build-debug

-include $(OBJS:.o=.d)
