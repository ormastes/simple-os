/* The host's side of tcp_client.shs. The first byte of a connection says what it
 * gets: E its next <total> bytes back and the end, B all of them back, R a reset, S nothing at all,
 * N nothing, and what comes after it is not read either; C: this side connects to <door>
 * VISITS times, says V each time and waits until it is closed; G: this side connects to <door>
 * GONE times and resets each time, says so, and after one more byte comes once as with C;
 * U: a UDP socket on <port>, which sends FLOOD datagrams back for each further byte.
 *   tcp_peer <port> <total> <door> */
#include <arpa/inet.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <signal.h>

static void echo(int fd, long left)
{
    static char part[65536];
    while (left > 0) {
        ssize_t n = read(fd, part, left < (long)sizeof part ? (size_t)left : sizeof part);
        if (n <= 0) return;
        for (ssize_t at = 0; at < n;) {
            ssize_t w = write(fd, part + at, (size_t)(n - at));
            if (w <= 0) return;
            at += w;
        }
        left -= n;
    }
}

#define VISITS 500                      /* as in tcp_client_probe_entry.spl */

static void visit(int door, int visits)
{
    time_t began = time(NULL);
    struct sockaddr_in there = {.sin_family = AF_INET, .sin_port = htons((unsigned short)door),
                                .sin_addr = {htonl(INADDR_LOOPBACK)}};
    for (int i = 0; i < visits; i++) {
        char what = 'V';
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0 || connect(fd, (struct sockaddr *)&there, sizeof there) || write(fd, &what, 1) != 1) { perror("visit"); return; }
        while (read(fd, &what, 1) > 0) {}
        close(fd);
        if (i % 100 == 99) { printf("%ld s: %d visits\n", (long)(time(NULL) - began), i + 1); fflush(stdout); }
    }
}

#define GONE 150                        /* more than the backlog of 128 */
#define FLOOD 400                       /* more than the 256 that may wait */

static void reset_at_once(int fd)
{
    struct linger now = {1, 0};
    setsockopt(fd, SOL_SOCKET, SO_LINGER, &now, sizeof now);
}

static void leave(int fd, int door)
{
    struct sockaddr_in there = {.sin_family = AF_INET, .sin_port = htons((unsigned short)door),
                                .sin_addr = {htonl(INADDR_LOOPBACK)}};
    char what = 'D';
    for (int i = 0; i < GONE; i++) {
        int one = socket(AF_INET, SOCK_STREAM, 0);
        if (one < 0 || connect(one, (struct sockaddr *)&there, sizeof there)) { perror("leave"); return; }
        reset_at_once(one);
        usleep(100000);                 /* the kernel answers, and it lies in the queue */
        close(one);
    }
    sleep(1);
    if (write(fd, &what, 1) == 1 && read(fd, &what, 1) == 1) visit(door, 1);
}

static void flood(int fd, int port)
{
    struct sockaddr_in here = {.sin_family = AF_INET, .sin_port = htons((unsigned short)port),
                               .sin_addr = {htonl(INADDR_LOOPBACK)}}, from;
    socklen_t size = sizeof from;
    int udp = socket(AF_INET, SOCK_DGRAM, 0);
    unsigned char data[8];
    char what = 'r';
    memset(data, 'U', sizeof data);
    if (udp < 0 || bind(udp, (struct sockaddr *)&here, sizeof here)) { perror("flood"); return; }
    if (write(fd, &what, 1) != 1 || recvfrom(udp, &what, 1, 0, (struct sockaddr *)&from, &size) != 1) return;
    if (write(fd, &what, 1) != 1) return;
    while (read(fd, &what, 1) == 1) {
        for (int i = 0; i < FLOOD; i++) {
            data[0] = (unsigned char)(i >> 8); data[1] = (unsigned char)i;
            sendto(udp, data, sizeof data, 0, (struct sockaddr *)&from, size);
            usleep(2000);
        }
        if (write(fd, &what, 1) != 1) return;
    }
}

int main(int argc, char **argv)
{
    if (argc != 4) return 2;
    setpgid(0, 0);                      /* one signal to the group ends the children too */
    struct sockaddr_in here = {.sin_family = AF_INET, .sin_port = htons((unsigned short)atoi(argv[1])),
                               .sin_addr = {htonl(INADDR_LOOPBACK)}};
    int one = 1, listener = socket(AF_INET, SOCK_STREAM, 0);
    signal(SIGCHLD, SIG_IGN);
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(listener, (struct sockaddr *)&here, sizeof here) || listen(listener, 8)) { perror("tcp_peer"); return 2; }
    puts("ready"); fflush(stdout);
    for (;;) {
        int fd = accept(listener, NULL, NULL);
        if (fd < 0) continue;
        if (fork() == 0) {
            char what = 0;
            alarm(600);
            close(listener);        /* the port is free when the server ends */
            if (read(fd, &what, 1) == 1 && what == 'E') echo(fd, atol(argv[2]));
            if (what == 'B') echo(fd, LONG_MAX);
            if (what == 'C') visit(atoi(argv[3]), VISITS);
            if (what == 'N') pause();
            if (what == 'S') while (read(fd, &what, 1) > 0) {}
            if (what == 'G') leave(fd, atoi(argv[3]));
            if (what == 'U') flood(fd, atoi(argv[1]));
            if (what == 'R') reset_at_once(fd);
            _exit(0);
        }
        close(fd);
    }
}
