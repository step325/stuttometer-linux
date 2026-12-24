/* Probe specifications: SLOT:LIBRARY:SYMBOL or SLOT:LIBRARY@0xOFFSET. */
#ifndef SMOKE_PROBES_H
#define SMOKE_PROBES_H

#include "smoke.skel.h"

/* Attaches entry and return probes to a library mapped by the stopped process. */
int attach_probe(struct smoke_bpf *skel, int pid, const char *spec, int index);

#endif
