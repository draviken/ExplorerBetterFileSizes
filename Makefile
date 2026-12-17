ARCH    ?= x64
ifeq ($(ARCH),x86)
TARGET  = i686-w64-mingw32
HDE     = hde/hde32.c
else ifeq ($(ARCH),x64)
TARGET  = x86_64-w64-mingw32
HDE     = hde/hde64.c
else
$(error ARCH must be x64 or x86)
endif

CC      = clang
RC      = $(CC:clang=windres)
VERSION = 0.0.0
CFLAGS  = --target=$(TARGET) -std=c17 -O2 -Wall -Wextra -Wno-unused-parameter \
          -ffunction-sections -fdata-sections -Isrc -Ivendor/minhook/include
LDFLAGS = -shared -s -Wl,--gc-sections
LDLIBS  = -lole32 -loleaut32 -luuid -lshell32 -luser32 -ladvapi32

VER     = $(subst ., ,$(VERSION))
RCFLAGS = -DVER=$(VERSION) -DVER_MAJOR=$(word 1,$(VER)) -DVER_MINOR=$(word 2,$(VER)) -DVER_PATCH=$(word 3,$(VER))

SRC = src/main.c src/runtime.c src/config.c src/log.c src/win_util.c src/path_util.c \
      src/hooks.c src/feature_plan.c src/size_cache.c \
      src/symbols/symbols.c src/symbols/symbols_pe.c src/symbols/symbols_cache.c src/symbols/symbols_pdb.c \
      src/explorer/folder_size.c src/explorer/folder_properties.c src/explorer/sorting.c \
      src/explorer/folder_views.c src/explorer/units.c src/explorer/shell_props.c \
      src/everything/everything.c src/everything/everything_ipc.c src/everything/everything_open.c \
      $(addprefix vendor/minhook/src/,buffer.c hook.c trampoline.c $(HDE))
DLL = build/$(ARCH)/ExplorerBetterFileSizes.dll

build:
	mkdir -p build/$(ARCH)
	$(RC) $(RCFLAGS) -o build/$(ARCH)/version.o src/version.rc
	$(CC) $(CFLAGS) $(LDFLAGS) -o $(DLL) $(SRC) build/$(ARCH)/version.o src/exports.def $(LDLIBS)

dist: build
	mkdir -p dist/LICENSES
	cp $(DLL) install.cmd uninstall.cmd README.md LICENSE dist/
	cp LICENSES/* dist/LICENSES/
	cp config.ini dist/

clean:
	rm -rf build dist

.PHONY: build dist clean
