// This adapter runs in a short-lived process. Never emulate Trash by
// copying or deleting files. Only accept entries from local home Trash.
#ifdef WITH_DESKTOP
#include <gio/gio.h>
#include <sys/sysmacros.h>

static const char fields[] = "standard::name,trash::orig-path,unix::inode,unix::device";
static int home_data;
static char *cwd;

static GFileEnumerator *enumerate(void) {
    GFile *trash = g_file_new_for_uri("trash:///");
    return g_file_enumerate_children(trash, fields, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS,
                                     NULL, NULL);
}

static void desktop_id(const struct statx *s, const char *name, char id[65]) {
    char tagged[69] = "gio:";
    token(s, name, tagged + 4);
    unsigned char hash[SHA256_DIGEST_LENGTH];
    SHA256((unsigned char *)tagged, 68, hash);
    for (int i = 0; i < 32; ++i) sprintf(id + i * 2, "%02x", hash[i]);
}

static int locate(const char *wanted, const struct statx *moved, const char *source) {
    GFileEnumerator *items = enumerate();
    if (!items) return 9;
    int store = private_dir(home_data, "Trash");
    int files = store < 0 ? -1 : private_dir(store, "files");
    GError *error = NULL;
    GFileInfo *info;
    int count = 0;
    while ((info = g_file_enumerator_next_file(items, NULL, &error))) {
        if (++count > 4096) return 8;
        const char *orig = g_file_info_get_attribute_byte_string(info, G_FILE_ATTRIBUTE_TRASH_ORIG_PATH);
        if (!orig || strncmp(orig, cwd, strlen(cwd)) || orig[strlen(cwd)] != '/') {
            g_object_unref(info);
            continue;
        }
        const char *name = orig + strlen(cwd) + 1;
        if (!name_ok(name)) {
            g_object_unref(info);
            continue;
        }
        const char *stored = g_file_info_get_name(info);
        struct statx current;
        int fd = files < 0 || !stored ? -1 : get_file(files, stored, &current);
        if (fd < 0 || current.stx_ino != g_file_info_get_attribute_uint64(info, G_FILE_ATTRIBUTE_UNIX_INODE) ||
            makedev(current.stx_dev_major, current.stx_dev_minor) !=
            g_file_info_get_attribute_uint32(info, G_FILE_ATTRIBUTE_UNIX_DEVICE)) {
            if (fd >= 0) close(fd);
            g_object_unref(info);
            continue;
        }
        char id[65];
        desktop_id(&current, name, id);
        if (moved) {
            if (current.stx_ino == moved->stx_ino && !strcmp(name, source)) {
                puts(id);
                return 0;
            }
        } else if (!wanted) {
            show(id, &current, name);
        } else if (!strcmp(id, wanted)) {
            struct stat occupied;
            if (!fstatat(root, name, &occupied, AT_SYMLINK_NOFOLLOW) || errno != ENOENT) return 5;
            GFile *child = g_file_enumerator_get_child(items, info);
            GFile *dest = g_file_new_for_path(orig);
            if (!g_file_move(child, dest, G_FILE_COPY_NO_FALLBACK_FOR_MOVE | G_FILE_COPY_NOFOLLOW_SYMLINKS,
                             NULL, NULL, NULL, NULL)) return 5;
            struct statx after;
            if (get_file(root, name, &after) < 0 || after.stx_ino != current.stx_ino || fsync(root))
                return 6;
            printf("\"%s\"\n", name);
            return 0;
        }
        close(fd);
        g_object_unref(info);
    }
    if (error) return 9;
    if (moved) return 6;
    return wanted ? 4 : 0;
}

// Refuse symlinked or foreign stores before even asking the desktop to act.
// Missing components may be initialized by GIO in this trusted directory.
static int home_store_safe(void) {
    struct stat s;
    if (fstatat(home_data, "Trash", &s, AT_SYMLINK_NOFOLLOW)) return errno == ENOENT;
    int store = private_dir(home_data, "Trash");
    if (store < 0) return 0;
    const char *dirs[] = {"files", "info"};
    for (int i = 0; i < 2; i++) {
        if (fstatat(store, dirs[i], &s, AT_SYMLINK_NOFOLLOW)) {
            if (errno == ENOENT) continue;
            return 0;
        }
        int dir = private_dir(store, dirs[i]);
        if (dir < 0) return 0;
        close(dir);
    }
    close(store);
    return 1;
}

static int desktop(int argc, char **argv) {
    struct open_how how = {.flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC,
                           .resolve = RESOLVE_NO_SYMLINKS};
    home_data = syscall(SYS_openat2, AT_FDCWD, g_get_user_data_dir(), &how, sizeof how);
    struct statx data;
    cwd = getcwd(NULL, 0);
    if (!cwd || !stat_fd(home_data, &data) || data.stx_mnt_id != base.stx_mnt_id ||
        (data.stx_mode & 0022) || !home_store_safe()) return 9;
    if (!strcmp(argv[1], "desktop-list") && argc == 2) return locate(NULL, NULL, NULL);
    if (!strcmp(argv[1], "desktop-restore") && argc == 3 && id_ok(argv[2]))
        return locate(argv[2], NULL, NULL);
    int browsing = !strcmp(argv[1], "desktop-browse") && argc == 2;
    int preview = !strcmp(argv[1], "desktop-preview") && argc == 3;
    if (!browsing && !preview && (strcmp(argv[1], "desktop-move") || argc != 4 || !id_ok(argv[3]))) return 2;
    GFileEnumerator *available = enumerate();
    if (!available) return 9;
    GError *error = NULL;
    GFileInfo *info;
    int total = 0;
    while ((info = g_file_enumerator_next_file(available, NULL, &error))) {
        g_object_unref(info);
        if (++total >= 4096) return 8;
    }
    if (error) return 9;
    g_object_unref(available);
    if (browsing) return browse(1);
    const char *name = argv[2];
    struct statx s;
    int fd = get_file(root, name, &s);
    if (fd < 0) return 3;
    char id[65];
    desktop_id(&s, name, id);
    if (preview) {
        show(id, &s, name);
        return 0;
    }
    if (strcmp(argv[3], id)) return 4;
    GFile *target = g_file_new_for_path(name);
    if (!g_file_trash(target, NULL, NULL)) return 5;
    if (fsync(root)) return 6;
    return locate(NULL, &s, name) ? 6 : 0;
}
#endif
