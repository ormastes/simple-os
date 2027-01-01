// Narrow Linux transfer adapter. All policy after transfer belongs to main.spl.
#include <curl/curl.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define SET(opt, value) do { if (curl_easy_setopt(handle, opt, value) != CURLE_OK) goto done; } while (0)

int main(int argc, char **argv) {
    if (argc != 3 || curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return 1;
    CURL *handle = curl_easy_init();
    if (!handle) return 1;
    int fd = open(argv[2], O_CREAT | O_EXCL | O_NOFOLLOW | O_WRONLY, 0600);
    if (fd < 0) return 1;
    FILE *stream = fdopen(fd, "wb");
    if (!stream) return 1;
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
    SET(CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)10737418240LL);
    SET(CURLOPT_WRITEDATA, stream);
    if (curl_easy_perform(handle) == CURLE_OK &&
        curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status) == CURLE_OK &&
        status == 200 && fflush(stream) == 0 && fsync(fd) == 0) failed = 0;
done:
    if (fclose(stream)) failed = 1;
    curl_easy_cleanup(handle);
    curl_global_cleanup();
    return failed;
}
