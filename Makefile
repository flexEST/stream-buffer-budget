CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror
.PHONY: demo test clean
stream-buffer-budget: replay.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<
demo: stream-buffer-budget
	./stream-buffer-budget examples/jitter.csv 200:1 300:2 100:2
test: stream-buffer-budget
	sh tests/cli.sh
clean:
	rm -f stream-buffer-budget
