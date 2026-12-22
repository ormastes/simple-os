/* A kernel that moves 3 bytes a call: fread and fwrite still move all. */
#include <stdint.h>
#include "src/os/libc/include/errno.h"
typedef unsigned int useconds_t;
int errno = 0;
int64_t simpleos_syscall(int64_t a,int64_t b,int64_t c,int64_t d,int64_t e,int64_t f){return -ENOSYS;}
#include "src/os/libc/simpleos_fs.c"
static size_t left = 10;
ssize_t read(int fd, void *b, size_t n){ size_t k = n<3?n:3; if(k>left)k=left; left-=k; return k; }
ssize_t write(int fd, const void *b, size_t n){ return n<3?n:3; }
int main(void){ struct __simpleos_FILE s={.fd=7}; char b[16];
 if (fread(b,2,4,&s)!=4 || s.eof) return 1;
 if (fread(b,1,8,&s)!=2 || !s.eof) return 2;
 if (fwrite(b,2,8,&s)!=8 || s.error) return 3;
 return 0; }
