CXX ?= c++
CPPFLAGS += -Ithird_party
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++20 -Wall -Wextra -Wno-misleading-indentation
PREFIX ?= $(HOME)/.local/bin
.PHONY: all test install clean
all: build/dvdmax
build/dvdmax: src/main.cpp third_party/nlohmann/json.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@
build/tests: tests/test.cpp src/main.cpp third_party/nlohmann/json.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@
test: build/dvdmax build/tests
	./build/tests
	./build/dvdmax --version
install: build/dvdmax
	install -d "$(PREFIX)"
	install -m 755 build/dvdmax "$(PREFIX)/dvdmax"
clean:
	rm -rf build
