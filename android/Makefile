SHELL := /bin/bash
.DELETE_ON_ERROR:
OUT ?= $(or $(XDG_CACHE_HOME),$(HOME)/.cache)/ushpar/android
override OUT := $(abspath $(OUT))
SDK ?= $(or $(ANDROID_HOME),$(ANDROID_SDK_ROOT),$(HOME)/Android/Sdk)
NDK ?= $(or $(ANDROID_NDK_HOME),$(ANDROID_NDK_ROOT),$(lastword $(sort $(wildcard $(SDK)/ndk/*))))
BUILD_TOOLS ?= $(SDK)/build-tools/36.0.0
JAR := $(SDK)/platforms/android-36/android.jar
TOOLCHAIN := $(NDK)/toolchains/llvm/prebuilt/linux-x86_64/bin
P := ../player
GEN := $(OUT)/gen
BASE := -std=c11 -O2 -ffp-contract=off -Wall -Wextra -Wpedantic -Werror
BASE += -DGW_ART_SIDE_PX=384 -Ishim -I$(GEN) -I$(P)/src -I$(P)/vendor -I$(P)/scenarios -I../include
NAMES := glasswave sleeve groove aurora
PLANS := $(addprefix $(OUT)/plans/,$(addsuffix .c,$(NAMES)))
RUN := $(addprefix ../src/,expr.c program.c evaluation.c thaw.c palette.c quality.c gesture.c projection.c path.c)
CORE := demo.c touch_layout.c $(RUN) $(PLANS) $(addprefix $(P)/src/,art.c layout.c profile.c input.c software.c \
        viscous.c loupe.c edition_cpu.c builtins.c schema.c gw_program.c platter.c)
HEADERS := $(wildcard ../include/ushpar/*.h ../src/*.h *.h shim/SDL3/*.h $(P)/src/*.h $(P)/vendor/*.h $(P)/scenarios/*.h)
GEN_DEPS := $(GEN)/profile.inc $(GEN)/glass_vert.inc $(GEN)/glass_frag.inc
GPU := offscreen.c swapchain.c
NATIVE := bridge.c $(GPU) $(CORE)
LIBS := lib/arm64-v8a/libushpar.so lib/x86_64/libushpar.so
APK := $(OUT)/ushpar-demo.apk
STORE := $(OUT)/demo.p12
TOOLS := $(BUILD_TOOLS)

.PHONY: all check
all: $(APK)

$(OUT) $(GEN):
	mkdir -p "$@"

$(PLANS) &: ../Makefile $(wildcard ../designs/*.ush ../src/*.c ../include/ushpar/*.h) $(P)/src/schema.c ../tools/bake.c
	$(MAKE) -C .. OUT=$(OUT)/plans SDL_CFLAGS=-I$(CURDIR)/shim plans

$(GEN)/glass_%.inc: $(P)/shaders/glass.% $(wildcard $(P)/shaders/*.glsl) | $(GEN)
	glslangValidator -V --spirv-val -x $< -o $@

$(GEN)/profile.inc: $(P)/tools/compile.py | $(GEN)
	python3 -IB $< > $@.new && mv $@.new $@

$(OUT)/classes.dex $(GEN)/org_ushpar_demo_Native.h &: $(wildcard src/*.java) Makefile | $(GEN)
	mkdir -p $(OUT)/classes
	find $(OUT)/classes -name '*.class' -delete
	javac --release 17 -encoding UTF-8 -Xlint:all -Werror -h $(GEN) -cp $(JAR) -d $(OUT)/classes $(wildcard src/*.java)
	$(TOOLS)/d8 --min-api 30 --lib $(JAR) --output $(OUT) $(OUT)/classes/org/ushpar/demo/*.class

$(OUT)/lib/arm64-v8a/libushpar.so: TARGET := aarch64
$(OUT)/lib/x86_64/libushpar.so: TARGET := x86_64
$(addprefix $(OUT)/,$(LIBS)): $(NATIVE) $(HEADERS) $(GEN_DEPS) $(GEN)/org_ushpar_demo_Native.h Makefile
	mkdir -p $(@D)
	$(TOOLCHAIN)/$(TARGET)-linux-android30-clang $(BASE) -fPIC -fvisibility=hidden -shared -Wl,--no-undefined \
		-Wl,-z,max-page-size=16384 -Wl,-soname,libushpar.so $(NATIVE) -lvulkan -landroid -llog -lm -o $@

$(OUT)/base.apk: AndroidManifest.xml Makefile | $(OUT)
	$(TOOLS)/aapt2 link -I $(JAR) --manifest $< -o $@

$(STORE): | $(OUT)
	umask 077 && keytool -genkeypair -keystore $@ -storetype PKCS12 -storepass android -keypass android \
		-alias demo -dname CN=UshparDemo -keyalg RSA -keysize 2048 -validity 3650

$(APK): $(OUT)/base.apk $(OUT)/classes.dex $(addprefix $(OUT)/,$(LIBS)) $(STORE)
	cp $< $(OUT)/package.apk
	cd $(OUT) && zip -q package.apk classes.dex $(LIBS)
	$(TOOLS)/zipalign -f 4 $(OUT)/package.apk $(OUT)/aligned.apk
	$(TOOLS)/apksigner sign --v4-signing-enabled false --ks $(STORE) --ks-pass pass:android --out $@.new $(OUT)/aligned.apk
	$(TOOLS)/apksigner verify --verbose $@.new
	mv $@.new $@

$(OUT)/check: check.c $(CORE) $(GPU) $(HEADERS) $(GEN_DEPS) Makefile
	$(CC) $(BASE) $(CHECK_FLAGS) check.c $(CORE) $(GPU) -lvulkan -lm -o $@

check: $(OUT)/check
	$<

.PHONY: check-present check-vulkan
check-present: $(OUT)/check
	$< --present

check-vulkan: $(OUT)/check
	$< --vulkan

JDK := $(or $(JAVA_HOME),$(shell dirname $$(dirname $$(readlink -f "$$(command -v javac)"))))
HOST := $(OUT)/jni
JAVA_CHECK := java --enable-native-access=ALL-UNNAMED -Xcheck:jni -ea -Djava.library.path=$(HOST) -cp $(HOST) org.ushpar.demo.PlayerView
$(HOST)/org_ushpar_demo_Native.h: src/Native.java tests/PlayerView.java Makefile
	mkdir -p $(HOST)
	javac --release 17 -Xlint:all -Werror -h $(HOST) -d $(HOST) src/Native.java tests/PlayerView.java

$(HOST)/libushpar.so: $(HOST)/org_ushpar_demo_Native.h $(NATIVE) $(HEADERS) $(GEN_DEPS) Makefile
	$(CC) -I$(HOST) -I$(JDK)/include -I$(JDK)/include/linux $(BASE) -fPIC -shared -Wl,--no-undefined $(NATIVE) -lvulkan -lm -o $@

.PHONY: check-jni check-jni-vulkan check-jni-present
check-jni-present: $(HOST)/libushpar.so
	$(JAVA_CHECK) --present
check-jni: $(HOST)/libushpar.so
	VK_DRIVER_FILES=/dev/null VK_ICD_FILENAMES=/dev/null $(JAVA_CHECK)
check-jni-vulkan: $(HOST)/libushpar.so
	$(JAVA_CHECK) --vulkan
