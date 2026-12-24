# Builds the smoke probe. vmlinux.h comes from the running kernel and stays in OUT.
CC ?= cc
CLANG ?= clang
BPFTOOL ?= bpftool
OUT ?= $(CURDIR)/../.build/smoke
BIN ?= $(OUT)

all: $(BIN)/smoke_probe

$(OUT) $(filter-out $(OUT),$(BIN)):
	mkdir -p $@

$(OUT)/vmlinux.h: | $(OUT)
	$(BPFTOOL) btf dump file /sys/kernel/btf/vmlinux format c > $@.tmp
	mv $@.tmp $@

$(OUT)/smoke.bpf.o: smoke.bpf.c smoke.h $(OUT)/vmlinux.h
	$(CLANG) -g -O2 -Wall -Werror -Wno-missing-declarations -target bpf -D__TARGET_ARCH_x86 -I$(OUT) -c $< -o $@

$(OUT)/smoke.skel.h: $(OUT)/smoke.bpf.o
	$(BPFTOOL) gen skeleton $< name smoke_bpf > $@.tmp
	mv $@.tmp $@

$(BIN)/smoke_probe: smoke.c probes.c target.c smoke.h probes.h target.h $(OUT)/smoke.skel.h | $(BIN)
	$(CC) -O2 -g -std=gnu11 -Wall -Wextra -Werror -I$(OUT) smoke.c probes.c target.c -o $@ -lbpf

.PHONY: all
