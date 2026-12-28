APPNAME = orca
LIBNAME = orca
BUILDDIR = build
SOURCEDIR = source
PLUGINDIR = plugins
DATADIR = data
RESOURCEDIR = share
OBJECTDIR = $(BUILDDIR)/obj
SHAREDIR = $(BUILDDIR)/share
BINDIR = $(BUILDDIR)/bin
LIBDIR = $(BUILDDIR)/lib
PLUGINLIBDIR = $(LIBDIR)/liborca
TARGET = $(BINDIR)/$(APPNAME)
TARGETLIB = $(LIBDIR)/lib$(LIBNAME).so
PLATFORM_LIBDIR = libs/platform
LIBS = -ldl -lpthread -lcurl -lplatform
CC = gcc
UNAME_S := $(shell uname -s)
HOST_ARCH := $(shell uname -m)
ifeq ($(UNAME_S),Darwin)
DARWIN_ARM_CAPABLE := $(shell sysctl -in hw.optional.arm64 2>/dev/null)
ifeq ($(DARWIN_ARM_CAPABLE),1)
ARCH ?= arm64
else
ARCH ?= $(HOST_ARCH)
endif
else
ARCH ?= $(HOST_ARCH)
endif
ARCH_FLAGS :=

ifeq ($(UNAME_S),Darwin)
ifeq ($(ARCH),arm64)
ARCH_FLAGS += -arch arm64
else ifeq ($(ARCH),x86_64)
ARCH_FLAGS += -arch x86_64
endif
endif

# Allow CFLAGS to be passed from luarocks, but ensure we have base flags
CFLAGS ?= -O2 -g
# Always add these flags, even if CFLAGS is passed from outside
CFLAGS += -fpic -I. -I$(CURDIR) -Igenerated
LDFLAGS = -L$(LIBDIR)
CFLAGS += $(SANITIZER_FLAGS)
LDFLAGS += $(SANITIZER_FLAGS)
CFLAGS += $(ARCH_FLAGS)
LDFLAGS += $(ARCH_FLAGS)
MODULES = geometry orca platform sysutil console parsers debug network renderer filesystem core data media credentials notifications signin contacts location
PLUGINS = $(notdir $(wildcard $(PLUGINDIR)/*))
PLUGINLIBS = $(addprefix $(PLUGINLIBDIR)/,$(addsuffix .so,$(PLUGINS)))
PLUGIN_DEPS_SceneKit = $(PLUGINLIBDIR)/UIKit.so
SOURCEMODULES = $(addprefix ${SOURCEDIR}/, $(MODULES))
OBJECTS = $(patsubst %.c, %.o, $(foreach dir,$(SOURCEMODULES),$(shell find $(dir) -name "*.c" 2>/dev/null)))
HEADERS = $(wildcard *.h)
SOURCEMODULES2 = $(addprefix /, $(MODULES))
UNITEOBJECTS = $(addsuffix .o, $(MODULES))
UNITE = $(patsubst %.c, %.o, $(foreach dir,$(SOURCEMODULES),$(shell find $(dir) -name "*.c" 2>/dev/null)))
# Lua 5.4 comes from the libs/lua submodule, built as one shared library so that
# liborca, its plugins and the executables share a single copy of the runtime.
LUA_SRCDIR = libs/lua
LUA_LIB = $(LIBDIR)/liblua5.4.so
LUA_BIN = $(BINDIR)/lua
LUA_SOURCES = $(filter-out $(addprefix $(LUA_SRCDIR)/,lua.c onelua.c ltests.c),$(wildcard $(LUA_SRCDIR)/*.c))
LUA_OBJECTS = $(patsubst $(LUA_SRCDIR)/%.c,$(OBJECTDIR)/lua/%.o,$(LUA_SOURCES))
VENDOR_CFLAGS = -O2 -g -fpic $(SANITIZER_FLAGS) $(ARCH_FLAGS)
LUA_CFLAGS = $(VENDOR_CFLAGS) -DLUA_COMPAT_5_3
# LZ4 comes from the libs/lz4 submodule and compiles into liborca.
LZ4_SRCDIR = libs/lz4/lib
UNITEOBJECTS += lz4.o
CFLAGS += -I$(LUA_SRCDIR) -I$(LZ4_SRCDIR)
# zlib and libxml2 are built from their submodules; libxml2 by tools/libxml2/libxml2.mk.
LDFLAGS += -llua5.4 $(ZLIB_LIB) -lm
LIBXML2_ROOT =
LIBXML2_OBJDIR = $(OBJECTDIR)/libxml2
include tools/libxml2/libxml2.mk
CFLAGS += -I$(LIBXML2_GENDIR)/include -I$(LIBXML2_SRCDIR)/include
# FreeType is compiled from libs/freetype with the module list in
# source/renderer/third_party/freetype_modules.h. libpng and libjpeg are
# configured and built from their submodules into build/third-party.
THIRD_PARTY_DIR = $(BUILDDIR)/third-party
ZLIB_SRCDIR = libs/zlib
ZLIB_LIB = $(THIRD_PARTY_DIR)/libz.a
ZLIB_SRCS = adler32 compress crc32 deflate gzclose gzlib gzread gzwrite infback inffast inflate inftrees trees uncompr zutil
ZLIB_OBJS = $(addprefix $(OBJECTDIR)/zlib/,$(addsuffix .o,$(ZLIB_SRCS)))
FREETYPE_SRCDIR = libs/freetype
FREETYPE_MODULES_H = source/renderer/third_party/freetype_modules.h
FREETYPE_SRCS = base/ftbase.c base/ftinit.c base/ftsystem.c base/ftglyph.c base/ftbitmap.c base/ftdebug.c base/ftmm.c gzip/ftgzip.c autofit/autofit.c truetype/truetype.c cff/cff.c psaux/psaux.c psnames/psnames.c pshinter/pshinter.c sfnt/sfnt.c smooth/smooth.c raster/raster.c
FREETYPE_OBJS = $(patsubst %.c,$(OBJECTDIR)/freetype/%.o,$(FREETYPE_SRCS))
PNG_SRCDIR = libs/libpng
PNG_BUILDDIR = $(THIRD_PARTY_DIR)/libpng
PNG_LIB = $(PNG_BUILDDIR)/.libs/libpng16.a
JPEG_SRCDIR = libs/libjpeg
JPEG_BUILDDIR = $(THIRD_PARTY_DIR)/libjpeg
JPEG_LIB = $(JPEG_BUILDDIR)/.libs/libjpeg.a
CFLAGS += -I$(ZLIB_SRCDIR) -I$(FREETYPE_SRCDIR)/include -I$(PNG_SRCDIR) -I$(PNG_BUILDDIR) -I$(JPEG_SRCDIR) -I$(JPEG_BUILDDIR)

ifeq ($(UNAME_S),Darwin)
	CFLAGS += -DGL_SILENCE_DEPRECATION
	LIBS += -framework OpenGL -framework IOSurface
	LIBS += -framework ImageIO -framework CoreGraphics -framework CoreText -framework Foundation -framework Security -framework AVFoundation
	UNITEOBJECTS += media_apple.o macos_input.o
	UNITEOBJECTS += notifications_apple.o
	UNITEOBJECTS += signin_apple.o
	LIBS += -framework AppKit -framework UserNotifications -framework AuthenticationServices
	EXE_RPATH = -Wl,-rpath,@executable_path/../../$(LIBDIR)
	LUA_CFLAGS += -DLUA_USE_MACOSX
	LUA_SONAME = -Wl,-install_name,@rpath/liblua5.4.so
else
	LIBS += -lGL
	EXE_RPATH = -Wl,-rpath,'$$ORIGIN/../../$(LIBDIR)'
	LUA_CFLAGS += -DLUA_USE_LINUX
	LUA_SONAME = -Wl,-soname,liblua5.4.so
endif
LDFLAGS += $(EXE_RPATH)
ifeq ($(UNAME_S),Darwin)
LDFLAGS += -Wl,-headerpad_max_install_names
endif

.DEFAULT_GOAL := default

# Apple builds render with Metal (source/renderer/metal); RENDERER=gl keeps
# the system OpenGL framework.
RENDERER ?= $(if $(filter Darwin,$(UNAME_S)),metal,gl)
ifeq ($(RENDERER),metal)
	CFLAGS += -DORCA_METAL=1 -DAX_METAL=1
	LIBS := $(subst -framework OpenGL ,,$(LIBS)) -framework Metal -framework QuartzCore
	UNITEOBJECTS += metal.o
	PLATFORM_MAKEFLAGS += METAL=1
endif


# LuaRocks installation directories (can be overridden)
INST_PREFIX ?= /usr/local
INST_BINDIR ?= $(INST_PREFIX)/bin
INST_LIBDIR ?= $(INST_PREFIX)/lib/lua/5.4
INST_LUADIR ?= $(INST_PREFIX)/share/lua/5.4
INST_SHAREDIR ?= $(INST_PREFIX)/share/orca

ifeq ($(V),1)
Q =
else
Q = @
endif

.PHONY: default all CLEAN directories unite lua orca-fbx buildlib buildplugins app platform example editor weather install codegen-host codegen-clean codegen-sample modules modules-c-preview modules-c-diff test test-headless test-properties test-styles test-filesystem test-message-registry test-trigger-actions test-editor test-editor-app test-texture-downscale test-xml-serialization test-text-layout test-stack-layout test-grid-layout test-grid-tracks test-interaction test-adventure-header-hit test-node test-state-manager test-animations test-timers test-styles-lua test-body test-console-view test-widget test-router test-application test-geometry test-parsers test-object-hierarchy test-object-retention test-async test-tabbar test-tab-interaction test-layout test-listbox

default: directories modules unite
all: default
build: default

# Phony: a module target such as /media must not match an existing root directory.
.PHONY: $(SOURCEMODULES2)
$(SOURCEMODULES2): /%: $(PNG_LIB) $(JPEG_LIB) | modules directories
	$(Q)echo "Compiling $(notdir $@)"
	$(Q)find ${SOURCEDIR}$@ -name "*.c" 2>/dev/null | sed 's/.*/#include "&"/' | $(CC) $(CFLAGS) -x c -c -o $(OBJECTDIR)$@.o -

platform: | directories
	$(Q)$(MAKE) -C $(PLATFORM_LIBDIR) OUTDIR=../../$(LIBDIR) ARCH_FLAGS="$(ARCH_FLAGS)" $(PLATFORM_MAKEFLAGS)

$(SOURCEMODULES2): | directories

lua: $(LUA_LIB) $(LUA_BIN)

$(LUA_SRCDIR)/lua.h $(LZ4_SRCDIR)/lz4.c $(FREETYPE_SRCDIR)/src/base/ftbase.c $(PNG_SRCDIR)/configure $(JPEG_SRCDIR)/configure $(ZLIB_SRCDIR)/zlib.h:
	$(error Submodules are missing. Run: git submodule update --init --recursive)

$(OBJECTDIR)/freetype/%.o: $(FREETYPE_SRCDIR)/src/%.c $(FREETYPE_MODULES_H) | directories
	$(Q)mkdir -p $(dir $@)
	$(Q)$(CC) $(VENDOR_CFLAGS) -I. -I$(FREETYPE_SRCDIR)/include -DFT2_BUILD_LIBRARY -DFT_CONFIG_MODULES_H='"$(FREETYPE_MODULES_H)"' -c $< -o $@

$(OBJECTDIR)/zlib/%.o: $(ZLIB_SRCDIR)/%.c $(ZLIB_SRCDIR)/zlib.h | directories
	$(Q)mkdir -p $(dir $@)
	$(Q)$(CC) $(VENDOR_CFLAGS) -DHAVE_UNISTD_H=1 -I$(ZLIB_SRCDIR) -c $< -o $@

$(ZLIB_LIB): $(ZLIB_OBJS)
	$(Q)mkdir -p $(dir $@)
	$(Q)$(AR) rcs $@ $^

$(PNG_LIB): $(ZLIB_LIB) | directories
	$(Q)mkdir -p $(PNG_BUILDDIR)
	$(Q)cd $(PNG_BUILDDIR) && $(abspath $(PNG_SRCDIR))/configure --disable-shared --enable-static --with-pic CFLAGS="$(VENDOR_CFLAGS)" CPPFLAGS="-I$(abspath $(ZLIB_SRCDIR))" LDFLAGS="-L$(abspath $(THIRD_PARTY_DIR))" > configure.log 2>&1
	$(Q)$(MAKE) -C $(PNG_BUILDDIR) libpng16.la > build.log 2>&1

$(JPEG_LIB): | directories
	$(Q)mkdir -p $(JPEG_BUILDDIR)
	$(Q)cd $(JPEG_BUILDDIR) && $(abspath $(JPEG_SRCDIR))/configure --disable-shared --enable-static --with-pic CFLAGS="$(VENDOR_CFLAGS)" > configure.log 2>&1
	$(Q)$(MAKE) -C $(JPEG_BUILDDIR) libjpeg.la > build.log 2>&1

buildunite: $(OBJECTDIR)/lz4.o $(FREETYPE_OBJS) $(PNG_LIB) $(JPEG_LIB) $(ZLIB_LIB) $(LIBXML2_OBJS)
$(OBJECTDIR)/lz4.o: $(LZ4_SRCDIR)/lz4.c | directories
	$(Q)$(CC) $(VENDOR_CFLAGS) -c $< -o $@

$(OBJECTDIR)/lua/%.o: $(LUA_SRCDIR)/%.c $(LUA_SRCDIR)/lua.h | directories
	$(Q)mkdir -p $(dir $@)
	$(Q)$(CC) $(LUA_CFLAGS) -c $< -o $@

$(LUA_LIB): $(LUA_OBJECTS) | directories
	$(Q)echo "Linking $(notdir $@)"
	$(Q)$(CC) $(LUA_OBJECTS) -shared $(LUA_SONAME) $(SANITIZER_FLAGS) $(ARCH_FLAGS) -lm -ldl -o $@

$(LUA_BIN): $(LUA_SRCDIR)/lua.c $(LUA_LIB) | directories
	$(Q)echo "Linking lua"
	$(Q)$(CC) $(LUA_CFLAGS) $< -o $@ -L$(LIBDIR) -llua5.4 -lm -ldl $(EXE_RPATH)

buildunite: modules $(SOURCEMODULES2)

ifeq ($(UNAME_S),Darwin)
buildunite: $(OBJECTDIR)/macos_input.o
$(OBJECTDIR)/macos_input.o: source/macos_input.m include/orca_input.h plugins/UIKit/UIKit.cgen source/core/core.cgen | modules directories
	$(Q)$(CC) $(CFLAGS) -fobjc-arc -x objective-c -c $< -o $@
buildunite: $(OBJECTDIR)/media_apple.o
$(OBJECTDIR)/media_apple.o: source/media/media_apple.m source/media/media_native.h | directories
	$(Q)$(CC) $(CFLAGS) -x objective-c -c $< -o $@
buildunite: $(OBJECTDIR)/notifications_apple.o
$(OBJECTDIR)/notifications_apple.o: source/notifications/notifications_apple.m source/notifications/notifications_native.h | directories
	$(Q)$(CC) $(CFLAGS) -x objective-c -c $< -o $@
buildunite: $(OBJECTDIR)/signin_apple.o
# generated/UIKit/UIKit.h is the engine API; AuthenticationServices checks for
# Apple's UIKit with __has_include, so this file is built without generated/.
$(OBJECTDIR)/signin_apple.o: source/signin/signin_apple.m source/signin/signin_native.h | directories
	$(Q)$(CC) $(filter-out -Igenerated,$(CFLAGS)) -x objective-c -c $< -o $@
endif
ifeq ($(RENDERER),metal)
buildunite: $(OBJECTDIR)/metal.o
$(OBJECTDIR)/metal.o: source/renderer/metal/metal.m source/renderer/metal/metal.h source/renderer/metal/msl_program.h | directories
	$(Q)$(CC) $(filter-out -Igenerated,$(CFLAGS)) -fobjc-arc -x objective-c -c $< -o $@
endif

buildlib: platform lua buildunite
ifeq ($(shell uname -s),Darwin)
	$(Q)echo "Linking $(notdir $(TARGETLIB))"
	$(Q)$(CC) $(addprefix ${OBJECTDIR}/,$(UNITEOBJECTS)) $(FREETYPE_OBJS) $(PNG_LIB) $(JPEG_LIB) $(LIBXML2_OBJS) -shared -Wall $(LIBS) -o $(TARGETLIB) $(LDFLAGS) -Wl,-rpath,@loader_path
else
	$(Q)echo "Linking $(notdir $(TARGETLIB))"
	$(Q)$(CC) $(addprefix ${OBJECTDIR}/,$(UNITEOBJECTS)) $(FREETYPE_OBJS) $(PNG_LIB) $(JPEG_LIB) $(LIBXML2_OBJS) -shared -Wall $(LIBS) -o $(TARGETLIB) $(LDFLAGS) -Wl,-rpath,'$$ORIGIN'
endif

.SECONDEXPANSION:
buildplugins: buildlib $(PLUGINLIBS)

$(PLUGINLIBDIR)/%.so: buildlib $$(PLUGIN_DEPS_$$*) | directories
	$(Q)mkdir -p $(PLUGINLIBDIR)
	$(Q)echo "Building plugin $*"
ifeq ($(shell uname -s),Darwin)
	$(Q)find $(PLUGINDIR)/$* -name "*.c" | sed 's/.*/#include "&"/' | \
		$(CC) $(CFLAGS) -x c -c -o $(OBJECTDIR)/plugin_$*.o - && \
		$(CC) $(OBJECTDIR)/plugin_$*.o -shared -Wall $(LIBS) -lorca $(PLUGIN_EXTRA_LIBS_$*) -o $@ $(LDFLAGS) -Wl,-rpath,@loader_path
else
	$(Q)find $(PLUGINDIR)/$* -name "*.c" | sed 's/.*/#include "&"/' | \
		$(CC) $(CFLAGS) -x c -c -o $(OBJECTDIR)/plugin_$*.o - && \
		$(CC) $(OBJECTDIR)/plugin_$*.o -shared -Wall $(LIBS) -lorca $(PLUGIN_EXTRA_LIBS_$*) -o $@ $(LDFLAGS) -Wl,-rpath,'$$ORIGIN/..'
endif

app: modules platform lua $(ZLIB_LIB)
	$(Q)echo "Linking $(APPNAME)"
	$(Q)$(CC) $(CFLAGS) $(SOURCEDIR)/orca.c -Wall $(LIBS) -o $(TARGET) $(LDFLAGS)

unite: directories lua buildunite buildlib buildplugins app copyshare

# FBX -> .mesh converter used by tools/blender-export.py. Optional: needs the Autodesk FBX SDK.
FBX_SDK ?= /Applications/Autodesk/FBX SDK/2020.2
orca-fbx: directories $(ZLIB_LIB) $(LIBXML2_OBJS)
	$(CXX) -std=c++17 -O2 -w -I. -Igenerated -I$(LIBXML2_GENDIR)/include -I$(LIBXML2_SRCDIR)/include -I"$(FBX_SDK)/include" tools/fbx-import.cpp \
		"$(FBX_SDK)/lib/clang/release/libfbxsdk.a" $(LIBXML2_OBJS) -framework CoreFoundation -liconv $(ZLIB_LIB) \
		-o $(BINDIR)/orca-fbx

%.o: %.c $(HEADERS) | modules
	$(Q)$(CC) $(CFLAGS) -c $< -o $(addprefix $(OBJECTDIR)/,$(notdir $@))

directories:
	$(Q)mkdir -p ${OBJECTDIR}
	$(Q)mkdir -p ${BINDIR}
	$(Q)mkdir -p ${LIBDIR}
	$(Q)mkdir -p ${PLUGINLIBDIR}
	$(Q)mkdir -p ${SHAREDIR}

codegen-host:
	$(Q)$(MAKE) -f tools/Makefile MODULE_ROOT= codegen-host

codegen-sample:
	$(Q)$(MAKE) -f tools/Makefile MODULE_ROOT= codegen-sample

codegen-clean:
	$(Q)$(MAKE) -f tools/Makefile MODULE_ROOT= codegen-clean

copyshare:
	mkdir -p ${SHAREDIR}
	cp -r ${RESOURCEDIR}/* ${SHAREDIR}/

.PRECIOUS: $(TARGET) $(OBJECTS)

$(TARGET): $(OBJECTS)
	$(CC) $(addprefix ${OBJECTDIR}/,$(notdir $(OBJECTS))) -Wall $(LIBS) -o $@ $(LDFLAGS)

# paktool:
# 	gcc -o ${BINDIR}/paktool -I. ${SOURCEDIR}/targets/paktool.c

# writepaklist:
# 	echo

# buildpaks: paktool
# 	${BINDIR}/paktool $(SHAREDIR)/pak0.pak $(PAKS)

clean:
	-rm -f $(OBJECTDIR)/*.o
	-rm -f $(SHAREDIR)/*.pak
	-rm -f $(BINDIR)/paktool
	-rm -f $(BINDIR)/$(APPNAME)
	-rm -f $(TARGET)
	-rm -rf $(SHAREDIR)/*
	-rm -rf $(PLUGINLIBDIR)
	-rm -rf $(OBJECTDIR)/lua
	-rm -f $(LUA_LIB) $(LUA_BIN)
	$(MAKE) codegen-clean
	$(MAKE) -C $(PLATFORM_LIBDIR) OUTDIR=../../$(LIBDIR) clean

andrun: unite
	$(TARGET) $(DATADIR)

run:
	$(TARGET) $(DATADIR)

example:
	$(TARGET) apps/Example

# Build and launch the live project editor. PROJECT=apps/Weather preselects a project.
editor: unite
	$(if $(PROJECT),ORCA_EDITOR_PROJECT=$(abspath $(PROJECT))) $(TARGET) apps/Editor

weather: copyshare
	@if [ ! -x $(TARGET) ]; then \
		echo "Missing $(TARGET). Build the app before running 'make weather'."; \
		exit 1; \
	fi
	$(TARGET) apps/Book

.PHONY: chat test-chat test-chat-ui test-chat-appwrite test-network-headers test-octopus-cache
chat: copyshare
	$(TARGET) apps/chat

test-chat: copyshare $(LUA_BIN) test-chat-new-message
	$(LUA) tests/test_chat_push.lua
	$(TARGET) -test=tests/test_chat_diagnostics.lua
	$(TARGET) -test=tests/test_chat_polling.lua
	$(TARGET) -test=tests/test_chat_inbox.lua
	$(TARGET) -test=tests/test_chat_refresh_race.lua
	$(TARGET) -test=tests/test_chat_timeline.lua
	$(TARGET) -test=tests/test_chat_session_store.lua
	$(TARGET) -test=tests/test_chat_api.lua
	$(TARGET) -test=tests/test_chat_appwrite.lua
	$(TARGET) -test=tests/test_chat_mock.lua
	$(TARGET) -test=tests/test_chat_models.lua
	$(TARGET) -test=tests/test_chat_features.lua
	$(TARGET) -test=tests/test_chat_contacts.lua
	$(TARGET) -test=tests/test_chat_row_style.lua
	$(TARGET) -test=tests/test_chat_contact_matches.lua
	$(TARGET) -test=tests/test_chat_app.lua
	$(TARGET) -test=tests/test_chat_loading.lua
	$(TARGET) -test=tests/test_chat_session_ui.lua
	$(TARGET) -test=tests/test_chat_avatars.lua

# Fast offline presentation checks. Reuse the current binary for app-only edits;
# rebuild separately with `make unite` after native changes or on a fresh checkout.
test-chat-ui: copyshare $(LUA_BIN)
	$(TARGET) -test=tests/test_chat_avatars.lua
	$(TARGET) -test=tests/test_default_avatars.lua
	$(LUA) tests/test_chat_photo_policy.lua
	$(TARGET) -test=tests/test_chat_timeline.lua
	$(TARGET) -test=tests/test_chat_photo_viewer.lua
	$(TARGET) -test=tests/test_footer.lua

# Adapter unit tests need only Lua: no engine startup, resource copy or rebuild.
LUA ?= $(LUA_BIN)
test-chat-appwrite: $(LUA_BIN)
	$(LUA) tests/test_chat_appwrite.lua
	$(LUA) tests/test_chat_push.lua
	$(LUA) tests/test_chat_posts_session.lua

.PHONY: test-chat-social
test-chat-social: copyshare
	$(TARGET) -test=tests/test_chat_social.lua
	$(TARGET) -test=tests/test_chat_post_types.lua

.PHONY: test-chat-account-deletion
test-chat-account-deletion: copyshare
	$(TARGET) -test=tests/test_chat_account_deletion.lua

.PHONY: test-chat-safety
test-chat-safety: copyshare $(LUA_BIN)
	$(LUA) tests/test_chat_safety.lua
	$(TARGET) -test=tests/test_chat_safety_ui.lua

# Explicitly opted in: real native HTTP and secure session storage against
# Appwrite. Never make this a dependency of test/test-headless/test-chat.
.PHONY: test-chat-live
test-chat-live: copyshare
	$(TARGET) -test=tests/test_chat_live.lua

.PHONY: ledger
ledger: copyshare
	$(TARGET) apps/ledger

.PHONY: octopus test-octopus test-octopus-startup-api test-octopus-backend test-octopus-theme
octopus: copyshare
	$(TARGET) apps/octopus

test-octopus: copyshare test-octopus-cache test-octopus-startup-api test-octopus-backend test-octopus-theme
	$(TARGET) -test=tests/test_octopus_api.lua
	$(TARGET) -test=tests/test_octopus_pagination.lua
	$(TARGET) -test=tests/test_octopus_photos.lua
	$(TARGET) -test=tests/test_octopus_templates.lua
	$(TARGET) -test=tests/test_octopus_composer.lua
	$(TARGET) -test=tests/test_octopus_alignment.lua
	$(TARGET) -test=tests/test_octopus_row_style.lua
	$(MAKE) test-octopus-app
	$(TARGET) -test=tests/test_octopus_safety.lua
	$(TARGET) -test=tests/test_octopus_safety_ui.lua

NODE ?= node
.PHONY: test-octopus-safety
test-octopus-safety: copyshare
	$(TARGET) -test=tests/test_octopus_safety.lua
	$(TARGET) -test=tests/test_octopus_safety_ui.lua

test-octopus-theme: $(LUA_BIN)
	$(LUA) tests/test_octopus_theme.lua

test-editor-app: $(LUA_BIN)
	$(LUA) tests/test_editor_app.lua

test-octopus-startup-api: $(LUA_BIN)
	$(LUA) tests/test_octopus_startup_api.lua
	$(LUA) tests/test_octopus_auth.lua

test-octopus-backend:
	$(NODE) --test apps/octopus/backend/test/*.test.js

.PHONY: test-chat-appwrite-backend test-media
test-chat-appwrite-backend:
	$(NODE) --test apps/chat/backend/appwrite/test/*.test.js

# Manual end-to-end checks against the deployed Chat backend; never part of CI or
# `make test`. See apps/chat/backend/appwrite/live/README.md.
CHAT_LIVE_DIR = apps/chat/backend/appwrite/live
.PHONY: test-live test-live-setup test-live-clean test-live-emulated
test-live:
	$(NODE) --test-reporter=spec $(CHAT_LIVE_DIR)/run.js

test-live-setup:
	$(NODE) $(CHAT_LIVE_DIR)/setup.js

test-live-clean:
	$(NODE) $(CHAT_LIVE_DIR)/setup.js --clean

# Offline self-check of the live suite against an in-memory Appwrite emulator.
test-live-emulated:
	$(NODE) --test-reporter=spec $(CHAT_LIVE_DIR)/emulated.js

ifeq ($(UNAME_S),Darwin)
$(BINDIR)/test_media: tests/test_media.m source/media/media.c source/media/media_filters.c source/media/media_apple.m source/media/media_native.h modules $(LUA_LIB) $(ZLIB_LIB) | directories
	$(CC) $(CFLAGS) tests/test_media.m source/media/media.c source/media/media_filters.c source/media/media_apple.m -O2 $(LDFLAGS) -framework Foundation -framework CoreGraphics -framework ImageIO -framework AVFoundation -o $@

test-media: $(BINDIR)/test_media
	$<

test-headless: test-media
endif

# iPhone/iPad .app bundles built directly with the Apple command-line tools.
# APP=<name> selects apps/<name>; without it, tools/ios/Makefile builds Chat.
.PHONY: ios ios-sim ios-run ios-install ios-devices test-ios-tools android
IOS_APP = $(if $(APP),PROJECT="$(or $(PROJECT),apps/$(APP))" BUNDLE_ID="$(or $(BUNDLE_ID),org.orca.$(APP)$(if $(EDITION),.$(EDITION)))" DISPLAY_NAME="$(or $(DISPLAY_NAME),ORCA $(APP))")
ios:
	$(Q)$(MAKE) --no-print-directory -f tools/ios/Makefile SDK=iphoneos $(IOS_APP) app

ios-sim:
	$(Q)$(MAKE) --no-print-directory -f tools/ios/Makefile SDK=iphonesimulator $(IOS_APP) app

ios-run:
	$(Q)$(MAKE) --no-print-directory -f tools/ios/Makefile SDK=iphonesimulator $(IOS_APP) run

ios-install:
	$(Q)$(MAKE) --no-print-directory -f tools/ios/Makefile SDK=iphoneos $(IOS_APP) install

# Build, sign, install and launch any apps/<name>/package.lua project.
.PHONY: ios-deploy-force
ios-deploy-force:

# Android: needs ANDROID_NDK_HOME, the Android SDK and Gradle; see docs/ANDROID.md.
android:
	$(Q)$(MAKE) --no-print-directory -f tools/android/Makefile apk
%-android:
	@test -f "$(or $(PROJECT),apps/$*)/package.lua" || { echo 'Expected an ORCA project at $(or $(PROJECT),apps/$*)'; exit 1; }
	$(Q)$(MAKE) --no-print-directory -f tools/android/Makefile PROJECT="$(or $(PROJECT),apps/$*)" APPLICATION_ID="$(or $(APPLICATION_ID),org.orca.$*)" DISPLAY_NAME="$(or $(DISPLAY_NAME),ORCA $*)" apk

%-ios: ios-deploy-force
	@test -f "$(or $(PROJECT),apps/$*)/package.lua" || { echo 'Expected an ORCA project at $(or $(PROJECT),apps/$*); set PROJECT=<directory> containing package.lua.'; exit 1; }
	$(Q)$(MAKE) --no-print-directory -f tools/ios/Makefile SDK=iphoneos PROJECT="$(or $(PROJECT),apps/$*)" BUNDLE_ID="$(or $(BUNDLE_ID),org.orca.$*$(if $(EDITION),.$(EDITION)))" DISPLAY_NAME="$(or $(DISPLAY_NAME),ORCA $*)" EDITION="$(EDITION)" DEVICE_TYPE="$(or $(DEVICE_TYPE),auto)" install

ios-devices:
	$(Q)$(MAKE) --no-print-directory -f tools/ios/Makefile list-devices

# make iphone|ipad APP=<name>: build, sign, install and launch apps/<name>
# (EDITION=<key> for one of its package.lua `Editions`, e.g. APP=weather EDITION=surf)
# on your device named by IPHONE_DEVICE or IPAD_DEVICE (UDID or name, e.g.
# exported in ~/.zshrc). DEVICE=<UDID-or-name> overrides it.
.PHONY: iphone ipad
iphone: DEVICE_FAMILY = iPhone
iphone: FAMILY_DEVICE = $(IPHONE_DEVICE)
ipad: DEVICE_FAMILY = iPad
ipad: FAMILY_DEVICE = $(IPAD_DEVICE)
iphone ipad:
	@test -n "$(APP)" || { echo 'Usage: make $@ APP=<name> (an apps/<name>/package.lua project)'; exit 1; }
	@test -n "$(or $(DEVICE),$(FAMILY_DEVICE))" || { echo 'Set $(shell echo $@ | tr a-z A-Z)_DEVICE=<UDID-or-name> (see make ios-devices) or pass DEVICE=.'; exit 1; }
	$(Q)$(MAKE) --no-print-directory $(APP)-ios DEVICE_TYPE=$(DEVICE_FAMILY) DEVICE="$(or $(DEVICE),$(FAMILY_DEVICE))"

test-ios-tools: test-ios-tmpname test-ios-message-frame test-ios-scroll-policy
	PYTHONPYCACHEPREFIX=build/ios/pycache python3 -m unittest discover -s tests -p 'test_ios_tools.py'

.PHONY: test-mesh-mcp test-fbx-import
test-fbx-import: orca-fbx
	ORCA_FBX="$(abspath $(BINDIR)/orca-fbx)" python3 -m unittest discover -s tests -p 'test_fbx_import.py'

test-mesh-mcp:
	PYTHONPYCACHEPREFIX=build/pycache python3 -m unittest discover -s tests -p 'test_mesh_mcp.py'

test-octopus-cache: $(LUA_BIN)
	$(LUA) tests/test_octopus_cache.lua

# Build the engine first with make unite after native changes. The C driver
# receives its loopback fixture URL from Python, so it is not a C_TEST_RULE case.
test-network-headers:
	$(Q)$(CC) $(CFLAGS) -Wall tests/test_network_fetch.c -o $(BINDIR)/test_network_fetch $(TEST_LDFLAGS)
	python3 tests/test_network_headers.py --binary $(TARGET) --native-binary $(BINDIR)/test_network_fetch

debug:
	gdb -ex "run $(DATADIR)" -ex "bt" -ex "quit" --args $(TARGET) $(DATADIR)

DATA_DIR = ../icui
PACK_DIR = ../icui_pz2
ICUI_DATA = find $(DATA_DIR) -type f -name "*.xdesc" | while read file; do dirname "$$(dirname "$$file")"; done | sort -u
# XDESC_DIRS := $(shell find $(DATA_DIR) -type f -name "*.xdesc" | while read file; do dirname $$(dirname $$file); done | sort -u)
XDESC_DIRS = $(shell find $(DATA_DIR) -type f -name "*.xdesc" | while read file; do dirname $$(dirname $$file); done | sort -u | grep -vE "^\\.$$")

font:
	xxd -i "images/vga8x12_extra_chars.png" > "source/renderer/builtin/r_builtin_charset2.c"

pak:
	Build/Debug/pz2 -gz -luac $(XDESC_DIRS)

DATA_DIR = ../icui
PACK_DIR = ../icui_pz2

move_pz2:
	find $(DATA_DIR) -type f -name "*.pz2" | while read file; do \
	    rel_path="$${file#$(DATA_DIR)/}"; \
	    mkdir -p "$(PACK_DIR)/$$(dirname "$$rel_path")"; \
	    mv "$$file" "$(PACK_DIR)/$$(dirname "$$rel_path")/"; \
	done

modules:
	$(Q)$(MAKE) -f tools/Makefile MODULE_ROOT=

skills: modules
	$(Q)mkdir -p .agents
	$(Q)cp -r skills/* .agents/

modules-c-preview:
	$(Q)$(MAKE) -f tools/Makefile MODULE_ROOT= modules-c-preview

modules-c-diff:
	$(Q)$(MAKE) -f tools/Makefile MODULE_ROOT= modules-c-diff

fonts:
	python3 cd tools && \
	../images/vga8x12_extra_chars.png \
	../source/renderer/builtin/r_builtin_charset2.c \
	images_vga8x12_extra_chars_png && cd ..

# Install target for LuaRocks
install: all
	mkdir -p $(INST_BINDIR)
	mkdir -p $(INST_LIBDIR)
	mkdir -p $(INST_LUADIR)/orca
	mkdir -p $(INST_SHAREDIR)
	# Install the binary
	install -m 0755 $(TARGET) $(INST_BINDIR)/
	# Install the shared library (rename for Lua's require system)
	install -m 0755 $(TARGETLIB) $(INST_LIBDIR)/orca.so
	# Install the platform library
	install -m 0755 $(LIBDIR)/libplatform.so $(INST_LIBDIR)/
	# Install the Lua runtime
	install -m 0755 $(LUA_LIB) $(INST_LIBDIR)/
	# Install Lua modules
	install -m 0644 source/core/behaviour.lua $(INST_LUADIR)/orca/behaviour.lua
	install -m 0644 main.lua $(INST_LUADIR)/orca/main.lua
	# Install shared data files (fonts, icons, Lua plugins)
	cp -r $(RESOURCEDIR)/* $(INST_SHAREDIR)/

TEST_PROPERTIES_BIN = $(BINDIR)/test_properties
TEST_STYLES_BIN = $(BINDIR)/test_styles
TEST_FILESYSTEM_BIN = $(BINDIR)/test_filesystem
TEST_MESSAGE_REGISTRY_BIN = $(BINDIR)/test_message_registry
TEST_TRIGGER_ACTIONS_BIN = $(BINDIR)/test_trigger_actions
TEST_EDITOR_BIN = $(BINDIR)/test_editor
TEST_XML_SERIALIZATION_BIN = $(BINDIR)/test_xml_serialization
TEST_SHADER_UNIFORMS_BIN = $(BINDIR)/test_shader_uniforms
.PHONY: test-shader-uniforms
TEST_TEXTURE_DOWNSCALE_BIN = $(BINDIR)/test_texture_downscale
.PHONY: test-texture-downscale
TEST_SCREEN_SPACE_CAPTURE_BIN = $(BINDIR)/test_screen_space_capture
TEST_DEFERRED_GPU_RESOURCES_BIN = $(BINDIR)/test_deferred_gpu_resources
.PHONY: test-deferred-gpu-resources
# With RENDERER=metal, liborca draws with Metal and tests link no GL library.
TEST_GL_LIBS := $(if $(filter Darwin,$(UNAME_S)),$(if $(filter metal,$(RENDERER)),,-framework OpenGL),-lGL)
.PHONY: test-screen-space-capture
TEST_LDFLAGS = $(subst $$ORIGIN,$$$$ORIGIN,$(LDFLAGS)) -lorca -ldl -lpthread
EDITOR_PLUGIN_OBJECT = $(OBJECTDIR)/plugin_EditorKit.o
EDITOR_PLUGIN_SOURCES = $(shell find $(PLUGINDIR)/EditorKit -name "*.c" 2>/dev/null)

$(EDITOR_PLUGIN_OBJECT): $(EDITOR_PLUGIN_SOURCES) buildlib | directories
	$(Q)echo "Compiling plugin EditorKit"
	$(Q)find $(PLUGINDIR)/EditorKit -name "*.c" | sed 's/.*/#include "&"/' | $(CC) $(CFLAGS) -x c -c -o $@ -

# Darwin's two-level namespace bypasses allocator definitions in an executable.
# An injected dylib owns both the interpose tuples and the shared test counter.
ifeq ($(UNAME_S),Darwin)
TEST_MEMORY_DYLIB = $(LIBDIR)/liborca_test_memory.dylib
$(TEST_MEMORY_DYLIB): tests/mem_tracker_darwin.m tests/mem_tracker.h | directories
	$(Q)$(CC) $(CFLAGS) -dynamiclib tests/mem_tracker_darwin.m -framework Foundation -o $@ -Wl,-install_name,$(abspath $(TEST_MEMORY_DYLIB))
endif

define C_TEST_RULE
$(1): $(4) $(if $(filter -DTEST_MEMORY,$(5)),$(TEST_MEMORY_DYLIB))
	$(Q)echo "Building $(1)"
	$(Q)$(CC) $$(CFLAGS) $(5) -Wall $(2) -o $(3) $(6) $(if $(filter -DTEST_MEMORY,$(5)),$(TEST_MEMORY_DYLIB))
	$(Q)$(if $(and $(filter -DTEST_MEMORY,$(5)),$(TEST_MEMORY_DYLIB)),DYLD_INSERT_LIBRARIES="$(abspath $(TEST_MEMORY_DYLIB))") $(3)
endef

define LUA_TEST_RULE
$(1): $(3)
	$(Q)echo "Running $(1)"
	$(Q)$(TARGET) -test=$(2)
endef


.PHONY: test-ios-tmpname
$(eval $(call C_TEST_RULE,test-ios-tmpname,tests/test_ios_tmpname.c,$(BINDIR)/test_ios_tmpname,directories tools/ios/lua_config.h,,))

.PHONY: test-ios-scroll-policy
$(eval $(call C_TEST_RULE,test-ios-scroll-policy,tests/test_ios_scroll_policy.c,$(BINDIR)/test_ios_scroll_policy,directories,,-lm))

ifeq ($(UNAME_S),Darwin)
.PHONY: test-ios-message-frame
$(eval $(call C_TEST_RULE,test-ios-message-frame,tests/test_ios_message_frame.c source/sysutil/queue.c libs/platform/ios/ios_message_queue.m,$(BINDIR)/test_ios_message_frame,unite,-DORCA_IOS,$(TEST_LDFLAGS) -lplatform -framework CoreFoundation))
HEADLESS_IOS_TESTS = test-ios-message-frame test-macos-input
.PHONY: test-macos-input
$(eval $(call C_TEST_RULE,test-macos-input,tests/test_macos_input.m,$(BINDIR)/test_macos_input,unite,,$(PLUGINLIBDIR)/UIKit.so $(TEST_LDFLAGS) -framework AppKit))
else
.PHONY: test-ios-message-frame
test-ios-message-frame:
	@echo "iOS frame queue integration requires the Apple CoreFoundation framework"
endif

$(eval $(call C_TEST_RULE,test-properties,tests/test_properties.c,$(TEST_PROPERTIES_BIN),platform $(SOURCEMODULES2) buildlib,-DTEST_MEMORY,$(TEST_LDFLAGS)))
STRING_MEMORY_TEST_FLAGS ?= -DTEST_MEMORY
$(eval $(call C_TEST_RULE,test-string-properties,tests/test_string_properties.c,$(BINDIR)/test_string_properties,platform $(SOURCEMODULES2) buildlib,$(STRING_MEMORY_TEST_FLAGS),$(TEST_LDFLAGS)))
.PHONY: test-string-memory test-string-memory-sanitized
test-string-memory: test-string-properties test-string-bindings

test-string-memory-sanitized:
	ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
		LD_LIBRARY_PATH="$(abspath $(BUILDDIR)/string-sanitized/lib)" $(MAKE) \
		BUILDDIR=$(BUILDDIR)/string-sanitized \
		SANITIZER_FLAGS="-O1 -fsanitize=address,undefined -fno-omit-frame-pointer" \
		STRING_MEMORY_TEST_FLAGS= \
		test-string-memory
$(eval $(call C_TEST_RULE,test-styles,tests/test_styles.c,$(TEST_STYLES_BIN),platform $(SOURCEMODULES2) buildlib,-DTEST_MEMORY,$(TEST_LDFLAGS)))
$(eval $(call C_TEST_RULE,test-filesystem,tests/test_filesystem.c,$(TEST_FILESYSTEM_BIN),platform $(SOURCEMODULES2) buildlib,,$(TEST_LDFLAGS)))
$(eval $(call C_TEST_RULE,test-message-registry,tests/test_message_registry.c,$(TEST_MESSAGE_REGISTRY_BIN),platform $(SOURCEMODULES2) buildlib,,$(TEST_LDFLAGS)))
$(eval $(call C_TEST_RULE,test-collection-observers,tests/test_collection_observers.c,$(BINDIR)/test_collection_observers,platform $(SOURCEMODULES2) buildlib,,$(TEST_LDFLAGS)))
$(eval $(call C_TEST_RULE,test-message-payload,tests/test_message_payload.c,$(BINDIR)/test_message_payload,platform $(SOURCEMODULES2) buildlib,,$(TEST_LDFLAGS) -lplatform))
$(eval $(call C_TEST_RULE,test-trigger-actions,tests/test_trigger_actions.c,$(TEST_TRIGGER_ACTIONS_BIN),platform $(SOURCEMODULES2) buildlib,,$(TEST_LDFLAGS)))
$(eval $(call C_TEST_RULE,test-editor,tests/test_editor.c $(EDITOR_PLUGIN_OBJECT),$(TEST_EDITOR_BIN),$(EDITOR_PLUGIN_OBJECT),,$(TEST_LDFLAGS) -lplatform -lm))
$(eval $(call C_TEST_RULE,test-xml-serialization,tests/test_xml_serialization.c,$(TEST_XML_SERIALIZATION_BIN),platform $(SOURCEMODULES2) buildlib,-DTEST_MEMORY,$(TEST_LDFLAGS)))
$(eval $(call C_TEST_RULE,test-shader-uniforms,tests/test_shader_uniforms.c,$(TEST_SHADER_UNIFORMS_BIN),platform $(SOURCEMODULES2) buildlib,,$(TEST_LDFLAGS)))
$(eval $(call C_TEST_RULE,test-texture-downscale,tests/test_texture_downscale.c,$(TEST_TEXTURE_DOWNSCALE_BIN),platform $(SOURCEMODULES2) buildlib,,$(TEST_LDFLAGS)))
$(eval $(call C_TEST_RULE,test-screen-space-capture,tests/test_screen_space_capture.c,$(TEST_SCREEN_SPACE_CAPTURE_BIN),platform $(SOURCEMODULES2) buildlib,,$(TEST_LDFLAGS) $(TEST_GL_LIBS)))
$(eval $(call C_TEST_RULE,test-deferred-gpu-resources,tests/test_deferred_gpu_resources.c,$(TEST_DEFERRED_GPU_RESOURCES_BIN),platform $(SOURCEMODULES2) buildlib,,$(TEST_LDFLAGS) $(TEST_GL_LIBS)))

.PHONY: test-vectorview-density
$(eval $(call C_TEST_RULE,test-vectorview-density,tests/test_vectorview_density.c,$(BINDIR)/test_vectorview_density,unite,,$(PLUGINLIBDIR)/UIKit.so $(TEST_LDFLAGS) -llua5.4 -lplatform -lm $(TEST_GL_LIBS) $(if $(filter Darwin,$(UNAME_S)),,-rdynamic)))

# Opt-in desktop test: intentionally excluded from test-headless.
.PHONY: test-macos-retina
ifeq ($(UNAME_S),Darwin)
$(eval $(call C_TEST_RULE,test-macos-retina,tests/test_macos_retina.m,$(BINDIR)/test_macos_retina,unite,-Wno-deprecated-declarations,$(PLUGINLIBDIR)/UIKit.so $(TEST_LDFLAGS) -lplatform -framework AppKit $(if $(filter metal,$(RENDERER)),-framework QuartzCore,-framework OpenGL)))
else
test-macos-retina:
	$(Q)echo "test-macos-retina requires macOS and a desktop display"
endif

.PHONY: test-macos-offscreen
ifeq ($(UNAME_S),Darwin)
$(eval $(call C_TEST_RULE,test-macos-offscreen,tests/test_macos_offscreen.m,$(BINDIR)/test_macos_offscreen,unite,-Wno-deprecated-declarations,$(TEST_LDFLAGS) -lplatform -framework AppKit $(if $(filter metal,$(RENDERER)),,-framework OpenGL)))
else
test-macos-offscreen:
	$(Q)echo "test-macos-offscreen requires macOS"
endif

$(eval $(call C_TEST_RULE,test-scroll-layout,tests/test_scroll_layout.c,$(BINDIR)/test_scroll_layout,unite,,$(PLUGINLIBDIR)/UIKit.so $(TEST_LDFLAGS) -lplatform -lm))
.PHONY: test-animation-clock
$(eval $(call C_TEST_RULE,test-animation-clock,tests/test_animation_clock.c,$(BINDIR)/test_animation_clock,unite,,$(PLUGINLIBDIR)/UIKit.so $(TEST_LDFLAGS) -lplatform -lm))
.PHONY: test-text-leading
$(eval $(call C_TEST_RULE,test-text-leading,tests/test_text_leading.c,$(BINDIR)/test_text_leading,unite,,$(PLUGINLIBDIR)/UIKit.so $(TEST_LDFLAGS) -lplatform -lm))
.PHONY: test-text-emoji
$(eval $(call C_TEST_RULE,test-text-emoji,tests/test_text_emoji.c,$(BINDIR)/test_text_emoji,unite copyshare,,$(PLUGINLIBDIR)/UIKit.so $(TEST_LDFLAGS) -lplatform -lm))
.PHONY: test-image-decoding
$(eval $(call C_TEST_RULE,test-image-decoding,tests/test_image_decoding.c,$(BINDIR)/test_image_decoding,unite,,$(TEST_LDFLAGS) -lplatform -lm))
$(eval $(call C_TEST_RULE,test-touch-scroll-routing,tests/test_touch_scroll_routing.c,$(BINDIR)/test_touch_scroll_routing,unite,,$(PLUGINLIBDIR)/UIKit.so $(TEST_LDFLAGS)))
$(eval $(call C_TEST_RULE,test-timer-cancel,tests/test_timer_cancel.c,$(BINDIR)/test_timer_cancel,unite,,$(PLUGINLIBDIR)/UIKit.so $(TEST_LDFLAGS) -lplatform))

HEADLESS_LUA_TESTS = test-listbox test-layout test-state-manager test-animations test-timers test-styles-lua test-body test-console-view test-object-retention test-async test-widget test-router test-application test-url-for test-geometry test-parsers test-object-hierarchy test-tabbar test-tab-interaction test-metro test-text-layout test-stack-layout test-grid-layout test-grid-tracks test-interaction test-adventure-header-hit test-node test-pagehost-listbox
HEADLESS_LUA_TESTS += test-imageview test-image-decoding
HEADLESS_LUA_TESTS += test-localization
HEADLESS_LUA_TESTS += test-selection-controls
HEADLESS_LUA_TESTS += test-radio-group
HEADLESS_LUA_TESTS += test-text-leading test-text-emoji
HEADLESS_LUA_TESTS += test-markdown-view
HEADLESS_LUA_TESTS += test-node2d-scroll test-scroll-layout
HEADLESS_LUA_TESTS += test-animation-clock
HEADLESS_LUA_TESTS += test-screen-paint-lifecycle test-activity-indicator test-touch-scroll-routing test-timer-cancel
$(eval $(call LUA_TEST_RULE,test-activity-indicator,tests/test_activity_indicator.lua,unite))
HEADLESS_LUA_TESTS += test-page-control
$(eval $(call LUA_TEST_RULE,test-page-control,tests/test_page_control.lua,unite))

HEADLESS_LUA_TESTS += test-credentials
HEADLESS_LUA_TESTS += test-notifications
HEADLESS_LUA_TESTS += test-signin
HEADLESS_LUA_TESTS += test-string-bindings test-string-properties
HEADLESS_LUA_TESTS += test-vsomeip-protocol
$(eval $(call LUA_TEST_RULE,test-vsomeip-protocol,tests/test_vsomeip_protocol.lua,unite))
HEADLESS_LUA_TESTS += test-chart
HEADLESS_LUA_TESTS += test-two-way-bindings
HEADLESS_LUA_TESTS += test-data-collection
HEADLESS_LUA_TESTS += test-collection-observers test-message-payload
HEADLESS_LUA_TESTS += test-itemscontrol test-data-runtime test-data-lint
HEADLESS_LUA_TESTS += test-treeview test-treeview-interaction test-treeview-updates
HEADLESS_LUA_TESTS += test-startup-render-mode
HEADLESS_LUA_TESTS += test-event-args
.PHONY: test-event-args
HEADLESS_LUA_TESTS += test-event-serialization test-controllers
.PHONY: test-itemscontrol
HEADLESS_LUA_TESTS += test-scene-format
# XML loader and fixture tests keep their focused targets under tests/xml/.
XML_LUA_TESTS := $(patsubst tests/xml/test_%.lua,test-%,$(wildcard tests/xml/test_*.lua))
XML_LUA_TESTS := $(subst _,-,$(XML_LUA_TESTS))
$(foreach t,$(XML_LUA_TESTS),$(eval $(call LUA_TEST_RULE,$(t),tests/xml/$(subst -,_,$(t)).lua,unite)))
.PHONY: $(XML_LUA_TESTS)
HEADLESS_LUA_TESTS += $(XML_LUA_TESTS)
APP_LUA_TESTS = test-chat-polling test-chat-avatars test-ledger-example test-mvvm-form test-octopus-composer
APP_LUA_TESTS += test-chat-stress test-octopus-stress test-octopus-app test-octopus-startup-api
APP_LUA_TESTS += test-chat-localization test-octopus-localization
APP_LUA_TESTS += test-chat-account-deletion
APP_LUA_TESTS += test-chat-safety
APP_LUA_TESTS += test-octopus-safety
APP_LUA_TESTS += test-chat-theme
APP_LUA_TESTS += test-chat-social
APP_LUA_TESTS += test-chat-new-message
APP_LUA_TESTS += test-editor-panels test-editor-chrome test-editor-palette
APP_LUA_TESTS += test-editor-welcome test-editor-tabs
APP_LUA_TESTS += test-weather
# One per edition (apps/Weather/PLAN.md); each edition owns its file.
WEATHER_EDITIONS = fishing surf sailing hiking garden stargazing
APP_LUA_TESTS += $(addprefix test-weather-,$(WEATHER_EDITIONS)) test-weather-alerts test-weather-services
HEADLESS_LUA_TESTS += test-editor-projects
CHAT_STRESS_ROWS ?= 1000
OCTOPUS_STRESS_ROWS ?= 1000
# Keep routine regression fixtures small; the explicit stress target uses 1,000
# real XML rows per app, and accepts larger counts on the command line.
test-headless: CHAT_STRESS_ROWS = 100
test-headless: OCTOPUS_STRESS_ROWS = 100
.PHONY: test-view-stress
HEADLESS_LUA_TESTS += $(APP_LUA_TESTS)
.PHONY: test-chat-stress test-octopus-stress
test-chat-stress: copyshare
	ORCA_CHAT_STRESS_ROWS=$(CHAT_STRESS_ROWS) $(TARGET) -test=tests/test_chat_stress.lua
test-octopus-stress: copyshare
	OCTOPUS_STRESS_ROWS=$(OCTOPUS_STRESS_ROWS) $(TARGET) -test=tests/test_octopus_stress.lua
test-view-stress: test-chat-stress test-octopus-stress test-data-visibility test-viewport-observer-stress
	$(TARGET) -test=tests/xml/test_long_list_layout_xml.lua
.PHONY: test-scene-format
# Manual, offline timing benchmark; never part of test-headless/CI.
.PHONY: bench-bindings
bench-bindings: unite
	$(Q)$(TARGET) -test=tests/bench_bindings.lua

test-scene-format: unite
	$(Q)$(TARGET) -test=tests/test_scene_format.lua
HEADLESS_LUA_TESTS += test-footer test-safe-area test-css-materials test-shader-owned-uniforms test-viewport-observer test-avatar-loader
HEADLESS_LUA_TESTS += test-default-avatars
HEADLESS_LUA_TESTS += test-data-visibility test-viewport-observer-stress
.PHONY: test-data-visibility test-viewport-observer-stress
test-data-visibility: $(LUA_BIN)
	$(LUA) tests/test_data_visibility.lua
test-viewport-observer-stress: $(LUA_BIN)
	$(LUA) tests/test_viewport_observer_stress.lua

$(eval $(call LUA_TEST_RULE,test-viewport-observer,tests/test_viewport_observer.lua,unite))
$(eval $(call LUA_TEST_RULE,test-avatar-loader,tests/test_avatar_loader.lua,unite))
$(eval $(call LUA_TEST_RULE,test-default-avatars,tests/test_default_avatars.lua,copyshare))
$(eval $(call LUA_TEST_RULE,test-chat-avatars,tests/test_chat_avatars.lua,copyshare))
$(eval $(call LUA_TEST_RULE,test-chat-theme,tests/test_chat_theme.lua,copyshare))

$(eval $(call LUA_TEST_RULE,test-footer,tests/test_footer.lua,unite))
$(eval $(call LUA_TEST_RULE,test-safe-area,tests/test_safe_area.lua,unite))
$(eval $(call LUA_TEST_RULE,test-css-materials,tests/test_css_materials.lua,unite))
$(eval $(call LUA_TEST_RULE,test-shader-owned-uniforms,tests/test_shader_owned_uniforms.lua,unite))


$(eval $(call LUA_TEST_RULE,test-two-way-bindings,tests/test_two_way_bindings.lua,unite))
$(eval $(call LUA_TEST_RULE,test-data-collection,tests/test_data_collection.lua,unite))
$(eval $(call LUA_TEST_RULE,test-data-runtime,tests/test_data_runtime.lua,unite copyshare))
$(eval $(call LUA_TEST_RULE,test-data-lint,tests/test_data_lint.lua,unite copyshare))
$(eval $(call LUA_TEST_RULE,test-chat-new-message,tests/test_chat_new_message.lua,copyshare))
$(eval $(call LUA_TEST_RULE,test-ledger-example,tests/test_ledger_example.lua,unite copyshare))
$(eval $(call LUA_TEST_RULE,test-octopus-composer,tests/test_octopus_composer.lua,unite copyshare))
$(eval $(call LUA_TEST_RULE,test-mvvm-form,tests/test_mvvm_form_sample.lua,unite))
.PHONY: test-weather
$(eval $(call LUA_TEST_RULE,test-weather,tests/test_weather.lua,unite copyshare))
.PHONY: test-weather-alerts
$(eval $(call LUA_TEST_RULE,test-weather-alerts,tests/test_weather_alerts.lua,unite copyshare))
.PHONY: test-weather-services
$(eval $(call LUA_TEST_RULE,test-weather-services,tests/test_weather_services.lua,unite copyshare))
.PHONY: $(addprefix test-weather-,$(WEATHER_EDITIONS))
$(foreach e,$(WEATHER_EDITIONS),$(eval $(call LUA_TEST_RULE,test-weather-$(e),tests/test_weather_$(e).lua,unite copyshare)))

$(eval $(call LUA_TEST_RULE,test-string-bindings,tests/test_string_bindings.lua,unite))
.PHONY: test-chart
$(eval $(call LUA_TEST_RULE,test-chart,tests/test_chart.lua,unite))

.PHONY: test-chat-polling
test-chat-polling: unite
	$(TARGET) -test=tests/test_chat_polling.lua
	$(TARGET) -test=tests/test_chat_inbox.lua
	$(TARGET) -test=tests/test_chat_refresh_race.lua
	$(TARGET) -test=tests/test_chat_timeline.lua
	$(TARGET) -test=tests/test_chat_diagnostics.lua
	$(TARGET) -test=tests/test_chat_app.lua
	$(TARGET) -test=tests/test_chat_loading.lua

$(eval $(call LUA_TEST_RULE,test-credentials,tests/test_credentials.lua,unite))
.PHONY: test-notifications
$(eval $(call LUA_TEST_RULE,test-notifications,tests/test_notifications.lua,unite))
.PHONY: test-signin
$(eval $(call LUA_TEST_RULE,test-signin,tests/test_signin.lua,unite))
ifeq ($(UNAME_S),Darwin)
.PHONY: test-notifications-native
$(eval $(call C_TEST_RULE,test-notifications-native,tests/test_notifications.m,$(BINDIR)/test_notifications,unite,,$(TEST_LDFLAGS) -framework Foundation -framework UserNotifications))
test-headless: test-notifications-native
endif
.PHONY: test-imageview
$(eval $(call LUA_TEST_RULE,test-imageview,tests/test_imageview.lua,unite))
$(eval $(call LUA_TEST_RULE,test-selection-controls,tests/test_selection_controls.lua,unite))
$(eval $(call LUA_TEST_RULE,test-radio-group,tests/test_radio_group.lua,unite))
.PHONY: test-screen-paint-lifecycle
$(eval $(call LUA_TEST_RULE,test-screen-paint-lifecycle,tests/test_screen_paint_lifecycle.lua,unite))

$(eval $(call LUA_TEST_RULE,test-layout,tests/test_layout.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-state-manager,tests/test_state_manager.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-animations,tests/test_animations.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-timers,tests/test_timers.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-styles-lua,tests/test_styles_lua.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-body,tests/test_body.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-console-view,tests/test_console_view.lua,unite))
$(eval $(call LUA_TEST_RULE,test-object-retention,tests/test_object_retention.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-async,tests/test_async.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-widget,tests/widget_spec.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-router,tests/router_spec.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-application,tests/application_spec.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-url-for,tests/url_for_spec.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-geometry,tests/test_geometry.lua,unite))
$(eval $(call LUA_TEST_RULE,test-parsers,tests/test_parsers.lua,unite))
$(eval $(call LUA_TEST_RULE,test-object-hierarchy,tests/test_object_hierarchy.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-tabbar,tests/test_tabbar.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-tab-interaction,tests/test_tab_interaction.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-metro,tests/test_metro.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-markdown-view,tests/test_markdown_view.lua,unite))
$(eval $(call LUA_TEST_RULE,test-text-layout,tests/test_text_layout.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-node2d-scroll,tests/test_node2d_scroll.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-stack-layout,tests/test_stack_layout.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-grid-layout,tests/test_grid_layout.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-grid-tracks,tests/test_grid_tracks.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-interaction,tests/test_interaction.lua,unite))
$(eval $(call LUA_TEST_RULE,test-adventure-header-hit,tests/test_adventure_header_hit.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-node,tests/test_node.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-pagehost-listbox,tests/test_pagehost_listbox.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-listbox,tests/test_listbox.lua,app copyshare))
$(eval $(call LUA_TEST_RULE,test-itemscontrol,tests/test_itemscontrol.lua,unite))
$(eval $(call LUA_TEST_RULE,test-treeview,tests/test_treeview.lua,unite copyshare))
$(eval $(call LUA_TEST_RULE,test-treeview-interaction,tests/test_treeview_interaction.lua,unite copyshare))
$(eval $(call LUA_TEST_RULE,test-treeview-updates,tests/test_treeview_updates.lua,unite copyshare))
$(eval $(call LUA_TEST_RULE,test-startup-render-mode,tests/test_startup_render_mode.lua,unite copyshare))
.PHONY: test-treeviews
test-treeviews: test-treeview test-treeview-interaction test-treeview-updates
test-treeviews: test-treeview-xml
$(eval $(call LUA_TEST_RULE,test-localization,tests/test_localization.lua,unite))
$(eval $(call LUA_TEST_RULE,test-chat-localization,tests/test_chat_localization.lua,unite))
$(eval $(call LUA_TEST_RULE,test-octopus-localization,tests/test_octopus_localization.lua,unite))
$(eval $(call LUA_TEST_RULE,test-event-args,tests/test_event_args.lua,unite))
$(eval $(call LUA_TEST_RULE,test-event-serialization,tests/test_event_serialization.lua,unite))
$(eval $(call LUA_TEST_RULE,test-controllers,tests/test_controllers.lua,unite))
$(eval $(call LUA_TEST_RULE,test-editor-panels,tests/test_editor_panels.lua,unite copyshare))
$(eval $(call LUA_TEST_RULE,test-editor-palette,tests/test_editor_palette.lua,unite copyshare))
$(eval $(call LUA_TEST_RULE,test-editor-runtime,tests/test_editor_runtime.lua,unite copyshare))
$(eval $(call LUA_TEST_RULE,test-editor-chrome,tests/test_editor_chrome.lua,unite copyshare))
$(eval $(call LUA_TEST_RULE,test-editor-welcome,tests/test_editor_welcome.lua,unite copyshare))
$(eval $(call LUA_TEST_RULE,test-editor-tabs,tests/test_editor_tabs.lua,unite copyshare))
$(eval $(call LUA_TEST_RULE,test-editor-projects,tests/test_editor_projects.lua,unite copyshare))

test-headless: unite test-properties test-styles test-filesystem test-message-registry test-trigger-actions test-editor test-editor-app test-shader-uniforms test-texture-downscale $(HEADLESS_LUA_TESTS) $(HEADLESS_IOS_TESTS)

test: test-headless test-text-layout test-stack-layout test-grid-layout test-grid-tracks test-interaction test-tab-interaction test-node test-node2d-scroll
	$(Q)echo "Running test"
	$(Q)$(TARGET) -test=tests/test.xml

include Makefile.webgl

# Apply preprocessor flags after all ordinary flags, including command-line overrides.
override CFLAGS += $(CPPFLAGS)

.PHONY: test-octopus-app
test-octopus-app:
	$(TARGET) -test=tests/test_octopus_app.lua
