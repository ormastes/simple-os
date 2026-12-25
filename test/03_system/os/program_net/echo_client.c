/* The host's side of a program that accepts: connects to 127.0.0.1:<port>, sends all
 * bytes back, and does so again when the connection ends, until it is killed.
 * Before the kernel listens, QEMU takes the connection and ends it at once. */
#include <arpa/inet.h>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons((unsigned short)atoi(argc > 1 ? argv[1] : "0"))};
    char part[4096];
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    signal(SIGPIPE, SIG_IGN);
    for (;; usleep(200000)) {
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        ssize_t n;
        if (connect(fd, (struct sockaddr *)&to, sizeof to) == 0)
            while ((n = read(fd, part, sizeof part)) > 0)
                for (ssize_t at = 0, w; at < n; at += w)
                    if ((w = write(fd, part + at, (size_t)(n - at))) <= 0) break;
        close(fd);
    }
}
