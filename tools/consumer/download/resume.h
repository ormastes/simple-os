// A cache entry is a private prefix with one transport metadata xattr.
// Never append to it in place. Copy a matching prefix to private staging.
#include <errno.h>
#include <string.h>
#include <sys/file.h>
#include <sys/sendfile.h>
#include <sys/stat.h>
#include <sys/xattr.h>

#define MAX_BYTES 10737418240LL
#define ATTRIBUTE "user.simple.https.v1"

struct request {
    CURL *handle;
    int output;
    int prefix;
    off_t offset;
    long long total;
    char tag[258];
    int started;
};

static const char *header(CURL *handle, const char *name) {
    struct curl_header *field;
    if (curl_easy_header(handle, name, 0, CURLH_HEADER, -1, &field) != CURLHE_OK ||
        field->amount != 1) return NULL;
    return field->value;
}

static int strong(const char *tag) {
    if (!tag || tag[0] != '"') return 0;
    size_t n = strlen(tag);
    if (n < 2 || n > 256 || tag[n-1] != '"') return 0;
    for (size_t i = 1; i + 1 < n; ++i)
        if (tag[i] <= ' ' || tag[i] >= 127 || tag[i] == '"') return 0;
    return 1;
}

static int load_prefix(struct request *r, const char *path, const char *url) {
    r->prefix = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (r->prefix < 0) return errno == ENOENT;
    struct stat st;
    if (fstat(r->prefix, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() ||
        (st.st_mode & 077) || st.st_nlink != 1 || st.st_size <= 0 ||
        flock(r->prefix, LOCK_EX | LOCK_NB)) return 0;
    char data[4096];
    ssize_t n = fgetxattr(r->prefix, ATTRIBUTE, data, sizeof data - 1);
    if (n <= 0 || memchr(data, 0, n)) return 0;
    data[n] = 0;
    int pos = 0;
    if (sscanf(data, "%11lld\n%256[^\n]%n", &r->total, r->tag, &pos) != 2 ||
        data[pos] != '\n' || strcmp(data + pos + 1, url) || !strong(r->tag) ||
        r->total > MAX_BYTES || st.st_size >= r->total) return 0;
    r->offset = st.st_size;
    return 1;
}

static int checkpoint(struct request *r, const char *url, const char *file, const char *path) {
    const char *tag = header(r->handle, "ETag");
    curl_off_t total;
    off_t received = lseek(r->output, 0, SEEK_CUR);
    if (!strong(tag) || received <= 0 ||
        curl_easy_getinfo(r->handle, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &total) ||
        total <= received || total > MAX_BYTES) return 0;
    char data[4096];
    int n = snprintf(data, sizeof data, "%lld\n%s\n%s", (long long)total, tag, url);
    return n > 0 && (size_t)n < sizeof data &&
           !fsetxattr(r->output, ATTRIBUTE, data, n, XATTR_CREATE) &&
           !fsync(r->output) && !link(file, path);
}

static int begin_body(struct request *r) {
    long status;
    if (curl_easy_getinfo(r->handle, CURLINFO_RESPONSE_CODE, &status)) return 0;
    if (status == 200) return 1; // Server ignored Range or replaced the object.
    if (status != 206 || !r->offset) return 0;
    const char *tag = header(r->handle, "ETag");
    const char *range = header(r->handle, "Content-Range");
    char expected[100];
    snprintf(expected, sizeof expected, "bytes %lld-%lld/%lld",
             (long long)r->offset, r->total - 1, r->total);
    if (!tag || strcmp(tag, r->tag) || !range || strcmp(range, expected)) return 0;
    off_t left = r->offset;
    while (left) {
        ssize_t count = sendfile(r->output, r->prefix, NULL, left);
        if (count <= 0) return 0;
        left -= count;
    }
    return 1;
}

static size_t write_body(char *bytes, size_t size, size_t nmemb, void *userdata) {
    struct request *r = userdata;
    if (!r->started && !begin_body(r)) return CURL_WRITEFUNC_ERROR;
    r->started = 1;
    size_t length = size * nmemb;
    off_t pos = lseek(r->output, 0, SEEK_CUR);
    if (pos < 0 || length > (size_t)(MAX_BYTES - pos)) return CURL_WRITEFUNC_ERROR;
    ssize_t n = write(r->output, bytes, length);
    return n < 0 ? CURL_WRITEFUNC_ERROR : (size_t)n;
}
