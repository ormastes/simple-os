// Start a new Linux session with no inherited terminal, pipes or job locks.
// posix_spawn reports exec errors to the caller. Queue state remains in Simple.
#include <spawn.h>
extern char **environ;

static int launch_session(int argc, char **argv) {
    if ((argc != 5 && argc != 6) || argv[2][0] != '/') return 2;
    if (!strcmp(argv[3], "drain")) {
        if (strlen(argv[4]) != 1 || !strchr("1234", argv[4][0])) return 2;
        if (argc == 6 && (!*argv[5] || strlen(argv[5]) > 10 ||
            strspn(argv[5], "0123456789") != strlen(argv[5]))) return 2;
    } else if (argc != 5 || strcmp(argv[3], "run") || strlen(argv[4]) != 32 ||
               strspn(argv[4], "0123456789abcdef") != 32) return 2;
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attr;
    pid_t child;
    if (posix_spawn_file_actions_init(&actions)) return 1;
    if (posix_spawnattr_init(&attr)) {
        posix_spawn_file_actions_destroy(&actions);
        return 1;
    }
    int rc = posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSID) ||
             posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0) ||
             posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", O_WRONLY, 0) ||
             posix_spawn_file_actions_adddup2(&actions, 1, 2) ||
             posix_spawn_file_actions_addclosefrom_np(&actions, 3) ||
             posix_spawn(&child, argv[2], &actions, &attr, argv + 2, environ);
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&actions);
    return rc;
}
