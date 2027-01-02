// FTPS and SFTP have no HTTP entity validator. A checkpoint is untrusted
// until Simple checks the entire combined file against its expected SHA-256.
#define REMOTE_ATTR "user.simple.remote.v1"

static int open_remote_prefix(struct request *r, const char *path, const char *url,
                              const char *user, char *control) {
    r->prefix = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (r->prefix < 0) return errno == ENOENT;
    struct stat st;
    if (fstat(r->prefix, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() ||
        (st.st_mode & 077) || st.st_nlink != 1 || st.st_size <= 0 ||
        flock(r->prefix, LOCK_EX | LOCK_NB)) return 0;
    char data[4096], expected[4096];
    ssize_t n = fgetxattr(r->prefix, REMOTE_ATTR, data, sizeof data - 1);
    if (n <= 0) return 0;
    data[n] = 0;
    if (sscanf(data, "%11lld", &r->total) != 1 || r->total > MAX_BYTES ||
        r->total <= st.st_size) return 0;
    int size = snprintf(expected, sizeof expected, "%lld\n%s\n%s", r->total, user, url);
    if (size != n || memcmp(expected, data, n)) return 0;
    off_t left = st.st_size;
    while (left > 0) {
        if (interrupted(control, 0, 0, 0, 0)) return 0;
        ssize_t copied = sendfile(r->output, r->prefix, NULL, left > 1048576 ? 1048576 : left);
        if (copied <= 0) return 0;
        left -= copied;
    }
    r->offset = st.st_size;
    return 1;
}

static int same_checkpoint(struct request *r, const char *path) {
    struct stat locked, current;
    return r->prefix >= 0 && !fstat(r->prefix, &locked) && !lstat(path, &current) &&
           locked.st_dev == current.st_dev && locked.st_ino == current.st_ino;
}

static int save_remote_prefix(struct request *r, const char *file, const char *path,
                              const char *url, const char *user) {
    off_t received = lseek(r->output, 0, SEEK_CUR);
    if (received <= r->offset) return 0;
    curl_off_t length;
    if (curl_easy_getinfo(r->handle, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &length) ||
        length <= 0 || length > MAX_BYTES - r->offset) return 0;
    long long total = r->offset + length;
    if (received >= total || (r->offset && r->total != total)) return 0;
    char data[4096];
    int n = snprintf(data, sizeof data, "%lld\n%s\n%s", total, user, url);
    if (n <= 0 || (size_t)n >= sizeof data ||
        fsetxattr(r->output, REMOTE_ATTR, data, n, XATTR_CREATE) || fsync(r->output)) return 0;
    // Job has exclusive ownership of the private staging directory. A
    // complete checkpoint atomically takes the place of its locked prefix.
    if (r->offset && !same_checkpoint(r, path)) return 0;
    return !renameat2(AT_FDCWD, file, AT_FDCWD, path, r->offset ? 0 : RENAME_NOREPLACE);
}
