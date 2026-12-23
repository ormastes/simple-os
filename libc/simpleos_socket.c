#include "include/sys/socket.h"
#include "include/errno.h"

static int socket_enosys(void) {
    errno = ENOSYS;
    return -1;
}

int socket(int domain, int type, int protocol) {
    (void)domain; (void)type; (void)protocol;
    return socket_enosys();
}

int connect(int sockfd, const struct sockaddr *addr, socklen_t addrlen) {
    (void)sockfd; (void)addr; (void)addrlen;
    return socket_enosys();
}

int bind(int sockfd, const struct sockaddr *addr, socklen_t addrlen) {
    (void)sockfd; (void)addr; (void)addrlen;
    return socket_enosys();
}

int listen(int sockfd, int backlog) {
    (void)sockfd; (void)backlog;
    return socket_enosys();
}

int accept(int sockfd, struct sockaddr *addr, socklen_t *addrlen) {
    (void)sockfd; (void)addr; (void)addrlen;
    return socket_enosys();
}

int shutdown(int sockfd, int how) {
    (void)sockfd; (void)how;
    return socket_enosys();
}

int setsockopt(int sockfd, int level, int optname, const void *optval,
               socklen_t optlen) {
    (void)sockfd; (void)level; (void)optname; (void)optval; (void)optlen;
    return socket_enosys();
}

long send(int sockfd, const void *buf, unsigned long len, int flags) {
    (void)sockfd; (void)buf; (void)len; (void)flags;
    return socket_enosys();
}

long recv(int sockfd, void *buf, unsigned long len, int flags) {
    (void)sockfd; (void)buf; (void)len; (void)flags;
    return socket_enosys();
}

long sendto(int sockfd, const void *buf, unsigned long len, int flags,
            const struct sockaddr *dest_addr, socklen_t addrlen) {
    (void)sockfd; (void)buf; (void)len; (void)flags; (void)dest_addr; (void)addrlen;
    return socket_enosys();
}

long recvfrom(int sockfd, void *buf, unsigned long len, int flags,
              struct sockaddr *src_addr, socklen_t *addrlen) {
    (void)sockfd; (void)buf; (void)len; (void)flags; (void)src_addr; (void)addrlen;
    return socket_enosys();
}

int getsockopt(int sockfd, int level, int optname, void *optval, socklen_t *optlen) {
    (void)sockfd; (void)level; (void)optname; (void)optval; (void)optlen;
    return socket_enosys();
}

int getsockname(int sockfd, struct sockaddr *addr, socklen_t *addrlen) {
    (void)sockfd; (void)addr; (void)addrlen;
    return socket_enosys();
}

int getpeername(int sockfd, struct sockaddr *addr, socklen_t *addrlen) {
    (void)sockfd; (void)addr; (void)addrlen;
    return socket_enosys();
}
