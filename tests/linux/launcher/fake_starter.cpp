// Stands in for pkexec in the launcher tests: runs the program as the same user.
// FAKE_STARTER: "dismiss" and "deny" end like pkexec does in these cases, "wait" never gets an answer.

#include <cstdio>
#include <cstdlib>
#include <string>

#include <unistd.h>

int main(int argc, char** argv) {
    const char* value = std::getenv("FAKE_STARTER");
    const std::string mode = value != nullptr ? value : "";
    if (mode == "wait") pause();
    if (mode == "dismiss" || mode == "deny") {
        std::fprintf(stderr, "Error executing command as another user: %s\n", mode == "dismiss" ? "Request dismissed" : "Not authorized");
        return mode == "dismiss" ? 126 : 127;
    }
    int first = 1;
    while (first < argc && argv[first][0] == '-') ++first;
    if (first == argc) return 127;
    execv(argv[first], argv + first);
    return 127;
}
