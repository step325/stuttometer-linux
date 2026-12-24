/*
 * Stands in for pkexec in the test VM, which has no polkit: setuid root, it runs the program as root in the same
 * process with PKEXEC_UID of the caller and an empty environment. E2E_PKEXEC=dismiss ends like pkexec does when the user
 * closes the password window. Never installed on a real system.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    const char *wanted = getenv("E2E_PKEXEC");
    int dismissed = wanted && !strcmp(wanted, "dismiss"), first = 1;
    char uid[32];

    while (first < argc && argv[first][0] == '-')
        first++;
    if (first == argc || argv[first][0] != '/')
        return 127;
    if (dismissed) {
        fprintf(stderr, "Error executing command as another user: Request dismissed\n");
        return 126;
    }
    snprintf(uid, sizeof(uid), "%u", (unsigned)getuid());
    if (setresgid(0, 0, 0) || setresuid(0, 0, 0) || clearenv() || setenv("PKEXEC_UID", uid, 1)
        || setenv("PATH", "/usr/bin", 1) || chdir("/"))
        return 127;
    execv(argv[first], argv + first);
    return 127;
}
