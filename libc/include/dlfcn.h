#ifndef SIMPLEOS_DLFCN_H
#define SIMPLEOS_DLFCN_H

#define RTLD_LAZY   0x00001
#define RTLD_NOW    0x00002
#define RTLD_GLOBAL 0x00100
#define RTLD_LOCAL  0x00000

#ifndef NULL
#define NULL ((void *)0)
#endif

#define RTLD_DEFAULT ((void *)0)
#define RTLD_NEXT    ((void *)-1)

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *dli_fname;  /* path of the object; "" on SimpleOS: not known */
    void       *dli_fbase;  /* where its code starts */
    const char *dli_sname;  /* always NULL */
    void       *dli_saddr;  /* always NULL */
} Dl_info;

int   dladdr(const void *addr, Dl_info *info);
void *dlopen(const char *path, int mode);
void *dlsym(void *handle, const char *name);
int   dlclose(void *handle);
char *dlerror(void);

#ifdef __cplusplus
}
#endif
#endif
