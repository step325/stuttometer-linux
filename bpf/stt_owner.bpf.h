/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Limits a program to the processes of one user.
 *
 * The kernel does not check who owns the target of a uprobe. These programs read
 * values from the observed process, so the check is made here as well: the user is
 * fixed before loading and read-only afterwards, also for the loader itself.
 */
#ifndef STT_OWNER_BPF_H
#define STT_OWNER_BPF_H

#include "stt_common.bpf.h"

const volatile __u32 stt_owner_uid = STT_NO_PROCESS; /* (uid_t)-1 is never a user */

/* Real, effective and saved uid: a setuid program started by the user is not theirs. */
static __always_inline bool stt_is_owned(void)
{
	const struct cred *cred = BPF_CORE_READ(bpf_get_current_task_btf(), cred);
	__u32 owner = stt_owner_uid;

	return owner != STT_NO_PROCESS && BPF_CORE_READ(cred, uid.val) == owner &&
	       BPF_CORE_READ(cred, euid.val) == owner && BPF_CORE_READ(cred, suid.val) == owner;
}

#endif /* STT_OWNER_BPF_H */
