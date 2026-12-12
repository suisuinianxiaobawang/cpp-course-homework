CXX ?= c++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic
CPPFLAGS += -Iinclude

COMMON := src/timetable.cpp src/storage.cpp
HEADERS := include/timetable.hpp include/storage.hpp

.PHONY: all test clean
all: build/timetable

build/timetable: src/main.cpp $(COMMON) $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) src/main.cpp $(COMMON) -o $@

build/test_timetable: tests/test_timetable.cpp $(COMMON) $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) tests/test_timetable.cpp $(COMMON) -o $@

build:
	mkdir -p $@

test: build/test_timetable build/timetable
	./build/test_timetable
	sh tests/test_console.sh ./build/timetable

clean:
	rm -rf build

.PHONY: web
build/web_solver: src/web_solver.cpp $(COMMON) $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) src/web_solver.cpp $(COMMON) -o $@

web: build/web_solver
	python3 web/server.py $(WEB_ARGS)

.PHONY: test-web
test-web: build/web_solver
	python3 tests/test_web.py
