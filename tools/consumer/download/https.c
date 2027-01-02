// Narrow Linux transfer adapter. All policy after transfer belongs to main.spl.
#define _GNU_SOURCE
#include <curl/curl.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include <sys/prctl.h>
#include "resume.h"
#include "detach.h"

#define SET(opt, value) do { if (curl_easy_setopt(handle, opt, value) != CURLE_OK) goto done; } while (0)

static int interrupted(void *path, curl_off_t total, curl_off_t received,
                       curl_off_t upload, curl_off_t sent) {
    (void)total; (void)received; (void)upload; (void)sent;
    // One provider per job. Bound metadata reads on high-throughput transfers.
    static long long next_check;
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now)) return 1;
    long long ms = now.tv_sec * 1000LL + now.tv_nsec / 1000000;
    if (ms < next_check) return 0;
    next_check = ms + 100;
    static const char active[] = "state: transferring\n";
    char line[sizeof active - 1];
    int fd = open(path, O_RDONLY | O_NOFOLLOW);
    if (fd < 0) return 1;
    ssize_t n = read(fd, line, sizeof line);
    close(fd);
    return n != sizeof line || memcmp(line, active, sizeof line);
}

static int known_host(CURL *handle, const struct curl_khkey *known,
                      const struct curl_khkey *found, enum curl_khmatch match,
                      void *context) {
    (void)handle; (void)context;
    return known && found && match == CURLKHMATCH_OK
        ? CURLKHSTAT_FINE : CURLKHSTAT_REJECT;
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--background")) return launch_session(argc, argv);
    // A killed queue worker must not leave a provider writing into a future retry.
    pid_t owner = getppid();
    if (owner <= 1 || prctl(PR_SET_PDEATHSIG, SIGTERM) || getppid() != owner) return 1;
    if ((argc < 3 || argc > 6 || argc == 5) || curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return 1;
    CURL *handle = curl_easy_init();
    if (!handle) return 1;
    int fd = open(argv[2], O_CREAT | O_EXCL | O_NOFOLLOW | O_WRONLY, 0600);
    if (fd < 0) return 1;
    struct request r = {.handle = handle, .output = fd, .prefix = -1};
    struct curl_slist *headers = NULL;
    long status = 0;
    int failed = 1;
    const char *ca = getenv("SSL_CERT_FILE");
    SET(CURLOPT_URL, argv[1]);
    int ftp = argc == 6 && !strncmp(argv[1], "ftp://", 6);
    int ftps = argc == 6 && !strncmp(argv[1], "ftps://", 7);
    int sftp = argc == 6 && !strncmp(argv[1], "sftp://", 7);
    int remote_file = ftp || ftps || sftp;
    SET(CURLOPT_PROTOCOLS_STR, ftp ? "ftp" : ftps ? "ftps" : sftp ? "sftp" : "https");
    if (remote_file) {
        // No HTTP gateway translation or server-directed PASV host changes.
        SET(CURLOPT_PROXY, "");
        SET(CURLOPT_FTP_SKIP_PASV_IP, 1L);
        if (ftps) SET(CURLOPT_USE_SSL, (long)CURLUSESSL_ALL);
        if (sftp) {
            const char *hosts = getenv("SIMPLE_SFTP_KNOWN_HOSTS");
            const char *user = getenv("SIMPLE_SFTP_USER");
            if (!hosts || hosts[0] != '/' || !user || !*user) goto done;
            SET(CURLOPT_USERNAME, user);
            SET(CURLOPT_SSH_AUTH_TYPES, CURLSSH_AUTH_AGENT);
            SET(CURLOPT_SSH_KNOWNHOSTS, hosts);
            SET(CURLOPT_SSH_KEYFUNCTION, known_host);
        }
    }
    SET(CURLOPT_DISALLOW_USERNAME_IN_URL, 1L);
    SET(CURLOPT_SSL_VERIFYPEER, 1L);
    SET(CURLOPT_SSL_VERIFYHOST, 2L);
    if (ca && *ca) SET(CURLOPT_CAINFO, ca);
    SET(CURLOPT_FOLLOWLOCATION, 0L);
    SET(CURLOPT_FAILONERROR, 1L);
    SET(CURLOPT_CONNECTTIMEOUT, 15L);
    SET(CURLOPT_TIMEOUT, 1800L);
    if (argc == 6) {
        if (*argv[5]) {
            char *end;
            long long rate = strtoll(argv[5], &end, 10);
            if (*end || rate <= 0 || rate > 9999999999LL) goto done;
            SET(CURLOPT_MAX_RECV_SPEED_LARGE, (curl_off_t)rate);
            SET(CURLOPT_TIMEOUT, 0L);
            SET(CURLOPT_LOW_SPEED_LIMIT, 1L);
            SET(CURLOPT_LOW_SPEED_TIME, 60L);
        }
        SET(CURLOPT_NOPROGRESS, 0L);
        SET(CURLOPT_XFERINFOFUNCTION, interrupted);
        SET(CURLOPT_XFERINFODATA, argv[4]);
    }
    SET(CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)MAX_BYTES);
    // Only HTTP responses have range and entity headers.
    r.started = remote_file;
    SET(CURLOPT_WRITEFUNCTION, write_body);
    SET(CURLOPT_WRITEDATA, &r);
    if (!remote_file && argc >= 4 && !load_prefix(&r, argv[3], argv[1])) goto done;
    if (r.offset) {
        char condition[280], range[32];
        snprintf(condition, sizeof condition, "If-Range: %s", r.tag);
        snprintf(range, sizeof range, "%lld-", (long long)r.offset);
        headers = curl_slist_append(NULL, condition);
        if (!headers) goto done;
        SET(CURLOPT_HTTPHEADER, headers);
        SET(CURLOPT_RANGE, range);
    }
    CURLcode result = curl_easy_perform(handle);
    if (curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status)) goto done;
    if (result == CURLE_OK && (remote_file || status == 200 ||
        (status == 206 && r.offset && lseek(fd, 0, SEEK_CUR) == r.total)) &&
        !fsync(fd)) {
        failed = 0;
        if (r.offset) unlink(argv[3]);
    } else if (!remote_file && argc >= 4 && !r.offset && status == 200 &&
               (result == CURLE_ABORTED_BY_CALLBACK || result == CURLE_PARTIAL_FILE || result == CURLE_RECV_ERROR ||
                result == CURLE_OPERATION_TIMEDOUT) &&
               checkpoint(&r, argv[1], argv[2], argv[3])) {
        failed = 6;
    }
done:
    if (r.prefix >= 0) close(r.prefix);
    if (close(fd)) failed = 1;
    curl_slist_free_all(headers);
    curl_easy_cleanup(handle);
    curl_global_cleanup();
    return failed;
}
