CXX ?= c++
CXXFLAGS ?= -std=c++17 -O2 -DNDEBUG -Dunix
CPPFLAGS ?= -Ivendor/zpaq
ifneq ($(filter arm64 aarch64,$(shell uname -m)),)
override CPPFLAGS += -DNOJIT
endif
ifeq ($(shell uname -s),Linux)
override LDFLAGS += -static -pthread
endif

zfm: Makefile $(wildcard src/*.h) vendor/zpaq/franz_block.inc src/terminal_input.h src/screen_buffer.h src/console_gui.h src/zpaqfm.cpp src/console_gui.cpp src/archive_engine.cpp vendor/zpaq/libzpaq.cpp vendor/zpaq/libzpaq.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) src/zpaqfm.cpp src/console_gui.cpp src/archive_engine.cpp vendor/zpaq/libzpaq.cpp $(LDFLAGS) -o zfm

clean:
	rm -f zfm
