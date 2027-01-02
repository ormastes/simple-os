// Narrow Linux transfer adapter. All policy after transfer belongs to main.spl.
#include <curl/curl.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <sys/prctl.h>
#include "resume.h"

#define SET(opt, value) do { if (curl_easy_setopt(handle, opt, value) != CURLE_OK) goto done; } while (0)

int main(int argc, char **argv) {
    // A killed queue worker must not leave a provider writing into a future retry.
    pid_t owner = getppid();
    if (owner <= 1 || prctl(PR_SET_PDEATHSIG, SIGTERM) || getppid() != owner) return 1;
    if ((argc != 3 && argc != 4) || curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return 1;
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
    SET(CURLOPT_PROTOCOLS_STR, "https");
    SET(CURLOPT_DISALLOW_USERNAME_IN_URL, 1L);
    SET(CURLOPT_SSL_VERIFYPEER, 1L);
    SET(CURLOPT_SSL_VERIFYHOST, 2L);
    if (ca && *ca) SET(CURLOPT_CAINFO, ca);
    SET(CURLOPT_FOLLOWLOCATION, 0L);
    SET(CURLOPT_FAILONERROR, 1L);
    SET(CURLOPT_CONNECTTIMEOUT, 15L);
    SET(CURLOPT_TIMEOUT, 1800L);
    SET(CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)MAX_BYTES);
    SET(CURLOPT_WRITEFUNCTION, write_body);
    SET(CURLOPT_WRITEDATA, &r);
    if (argc == 4 && !load_prefix(&r, argv[3], argv[1])) goto done;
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
    if (result == CURLE_OK && (status == 200 ||
        (status == 206 && r.offset && lseek(fd, 0, SEEK_CUR) == r.total)) &&
        !fsync(fd)) {
        failed = 0;
        if (r.offset) unlink(argv[3]);
    } else if (argc == 4 && !r.offset && status == 200 &&
               (result == CURLE_PARTIAL_FILE || result == CURLE_RECV_ERROR ||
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
