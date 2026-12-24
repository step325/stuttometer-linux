# Builds the fake game and the fake graphics libraries. Usage: make [OUT=dir]
CC ?= cc
OUT ?= $(CURDIR)/.build
CFLAGS ?= -O2 -g
WARN := -std=gnu11 -D_GNU_SOURCE -Wall -Wextra -Werror -fno-omit-frame-pointer

ICD := $(OUT)/libfake_icd.so
LIBS := $(ICD) $(OUT)/libfakevulkan.so $(OUT)/libfakeegl.so $(OUT)/libfakegl.so
GAME_SRC := main.c api.c options.c stalls.c stall_memory.c stall_cpu.c stall_pipeline.c truth.c mangohud_log.c

all: $(OUT)/fake_game $(OUT)/fake_vkprobe $(LIBS)

$(OUT):
	mkdir -p $@

# $(1) file name, $(2) source, $(3) SONAME the real library has
define fake_lib
$(OUT)/$(1): $(2) present_delay.h | $(OUT)
	$$(CC) $$(CFLAGS) $$(WARN) -fPIC -shared -Wl,-soname,$(3) $$< -o $$@
	ln -sf $(1) $(OUT)/$(3)
endef

$(eval $(call fake_lib,libfakeegl.so,fake_egl.c,libEGL.so.1))
$(eval $(call fake_lib,libfakegl.so,fake_gl.c,libGL.so.1))

# The driver: no symbols for its present and pipeline functions (hidden, then stripped).
$(ICD): fake_icd.c fake_vk.h present_delay.h | $(OUT)
	$(CC) $(CFLAGS) $(WARN) -fPIC -shared -fvisibility=hidden -s -Wl,-soname,libfake_icd.so $< -o $@

$(OUT)/libfakevulkan.so: fake_vulkan.c fake_vk.h $(ICD) | $(OUT)
	$(CC) $(CFLAGS) $(WARN) -fPIC -shared -Wl,-soname,libvulkan.so.1 $< -o $@ \
		-L$(OUT) -lfake_icd -Wl,-rpath,'$$ORIGIN'
	ln -sf libfakevulkan.so $(OUT)/libvulkan.so.1

$(OUT)/fake_vkprobe: vkprobe.c fake_vk.h | $(OUT)
	$(CC) $(CFLAGS) $(WARN) $< -o $@ -ldl -Wl,-rpath,'$$ORIGIN'

$(OUT)/fake_game: $(GAME_SRC) game.h api.h fake_vk.h | $(OUT)
	$(CC) $(CFLAGS) $(WARN) -pthread $(GAME_SRC) -o $@ -ldl -Wl,-rpath,'$$ORIGIN'

test: all
	OUT='$(OUT)' ./test_fake_game.sh

clean:
	rm -f $(OUT)/fake_game $(OUT)/fake_vkprobe $(LIBS) $(OUT)/libvulkan.so.1 $(OUT)/libEGL.so.1 $(OUT)/libGL.so.1

.PHONY: all test clean
