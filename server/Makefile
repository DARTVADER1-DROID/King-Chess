# Dev build (no external dependencies). CMake is the canonical build; this Makefile mirrors it.
CXX      ?= g++
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -Isrc
BUILD    ?= build
LDFLAGS  ?= -pthread

SRC_UTIL  := $(wildcard src/util/*.cpp)
SRC_DOM   := $(wildcard src/domain/*.cpp)
SRC_APP   := $(wildcard src/application/*.cpp)
SRC_INFRA := $(wildcard src/infrastructure/*.cpp)
SRC_TRANS := $(wildcard src/transport/*.cpp)

obj = $(patsubst src/%.cpp,$(BUILD)/obj/%.o,$(1))

LIB_UTIL  := $(BUILD)/libkc_util.a
LIB_DOM   := $(BUILD)/libkc_domain.a
LIB_APP   := $(BUILD)/libkc_application.a
LIB_INFRA := $(BUILD)/libkc_infrastructure.a
LIB_TRANS := $(BUILD)/libkc_transport.a
LIBS_ALL  := $(LIB_TRANS) $(LIB_INFRA) $(LIB_APP) $(LIB_DOM) $(LIB_UTIL)

TESTS := $(patsubst tests/%.cpp,%,$(wildcard tests/test_*.cpp))

.PHONY: all test clean layers e2e
all: $(BUILD)/king-chess-server $(BUILD)/fake_uci_engine

$(BUILD)/obj/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/obj/tests/%.o: tests/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -Wno-maybe-uninitialized -Itests -MMD -MP -c $< -o $@

$(LIB_UTIL):  $(call obj,$(SRC_UTIL))
$(LIB_DOM):   $(call obj,$(SRC_DOM))
$(LIB_APP):   $(call obj,$(SRC_APP))
$(LIB_INFRA): $(call obj,$(SRC_INFRA))
$(LIB_TRANS): $(call obj,$(SRC_TRANS))
$(BUILD)/lib%.a:
	@mkdir -p $(BUILD)
	@rm -f $@
	ar rcs $@ $^

$(BUILD)/king-chess-server: src/bootstrap/main.cpp $(LIBS_ALL)
	$(CXX) $(CXXFLAGS) $< -Wl,--start-group $(LIBS_ALL) -Wl,--end-group $(LDFLAGS) -o $@

$(BUILD)/fake_uci_engine: tests/fake_uci_engine.cpp $(LIB_DOM) $(LIB_UTIL)
	$(CXX) $(CXXFLAGS) $< $(LIB_DOM) $(LIB_UTIL) $(LDFLAGS) -o $@

$(BUILD)/test_%: $(BUILD)/obj/tests/test_%.o $(LIBS_ALL)
	$(CXX) $< -Wl,--start-group $(LIBS_ALL) -Wl,--end-group $(LDFLAGS) -o $@

layers:
	python3 tools/check_layers.py

test: layers $(BUILD)/fake_uci_engine $(addprefix $(BUILD)/,$(TESTS))
	@fail=0; for t in $(TESTS); do echo "== $$t"; KC_FIXTURES=$(abspath ../protocol/fixtures) KC_FAKE_ENGINE=$(abspath $(BUILD))/fake_uci_engine $(BUILD)/$$t || fail=1; done; exit $$fail

clean:
	rm -rf $(BUILD)

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)

# Sanitizer build: make sanitize  (ASan + UBSan, runs unit tests)
.PHONY: sanitize
sanitize:
	$(MAKE) BUILD=build-asan CXXFLAGS="-std=c++20 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -Wall -Wextra -Wpedantic -Werror -Isrc" LDFLAGS="-pthread -fsanitize=address,undefined" test

e2e: all
	KC_SERVER_BIN=$(abspath $(BUILD))/king-chess-server KC_FAKE_ENGINE_BIN=$(abspath $(BUILD))/fake_uci_engine python3 tests/e2e/test_e2e.py
