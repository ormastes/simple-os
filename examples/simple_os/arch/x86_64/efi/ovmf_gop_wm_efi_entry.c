#include <stdint.h>

typedef uint64_t UINT64;
typedef uint64_t UINTN;
typedef uint32_t UINT32;
typedef uint16_t UINT16;
typedef uint8_t  UINT8;
typedef void*    EFI_HANDLE;

typedef struct { uint32_t Data1; uint16_t Data2; uint16_t Data3; uint8_t Data4[8]; } EFI_GUID;
typedef struct { uint64_t Signature; uint32_t Revision, HeaderSize, CRC32, Reserved; } EFI_TABLE_HEADER;
typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *RaiseTPL, *RestoreTPL;
    UINTN (*AllocatePages)(UINT32 Type, UINT32 MemoryType, UINTN Pages, uint64_t *Memory);
    UINTN (*FreePages)(uint64_t Memory, UINTN Pages);
} EFI_BOOT_SERVICES_MIN;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    uint16_t *FirmwareVendor;
    uint32_t FirmwareRevision;
    EFI_HANDLE ConsoleInHandle; void *ConIn;
    EFI_HANDLE ConsoleOutHandle; void *ConOut;
    EFI_HANDLE StandardErrorHandle; void *StdErr;
    void *RuntimeServices;
    EFI_BOOT_SERVICES_MIN *BootServices;
} EFI_SYSTEM_TABLE;

#ifndef SIMPLEOS_OVMF_THEME
#define SIMPLEOS_OVMF_THEME 0
#endif

__attribute__((sysv_abi))
extern int64_t simpleos_ovmf_wm_render(int64_t fb_addr, int64_t width, int64_t height,
                                       int64_t pitch_px, int64_t theme_id, int64_t mode);

static inline void outb(uint16_t p, uint8_t v) { __asm__ volatile("outb %0, %1" :: "a"(v), "Nd"(p)); }
static inline uint8_t inb(uint16_t p) { uint8_t v; __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(p)); return v; }
static inline void outw(uint16_t p, uint16_t v) { __asm__ volatile("outw %0, %1" :: "a"(v), "Nd"(p)); }
static inline uint16_t inw(uint16_t p) { uint16_t v; __asm__ volatile("inw %1, %0" : "=a"(v) : "Nd"(p)); return v; }
static inline void outl(uint16_t p, uint32_t v) { __asm__ volatile("outl %0, %1" :: "a"(v), "Nd"(p)); }
static inline uint32_t inl(uint16_t p) { uint32_t v; __asm__ volatile("inl %1, %0" : "=a"(v) : "Nd"(p)); return v; }
static inline uint64_t read_tsc(void) {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

static void serial_c(char c) { while ((inb(0x3FD) & 0x20) == 0) {} outb(0x3F8, (uint8_t)c); }
static void serial_s(const char *s) { while (*s) { if (*s == '\n') serial_c('\r'); serial_c(*s++); } }
static void serial_u(uint64_t v) {
    char buf[32]; int n = 0;
    if (!v) { serial_c('0'); return; }
    while (v) { buf[n++] = (char)('0' + (v % 10)); v /= 10; }
    while (n--) serial_c(buf[n]);
}
static void serial_hex(uint64_t v) {
    serial_s("0x");
    for (int i = 60; i >= 0; i -= 4) {
        uint8_t n = (v >> i) & 0xF;
        serial_c((char)(n < 10 ? ('0' + n) : ('a' + n - 10)));
    }
}

static uint32_t pci_r32(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off) {
    uint32_t addr = 0x80000000U | ((uint32_t)bus << 16) | ((uint32_t)dev << 11) | ((uint32_t)fn << 8) | (off & 0xFCU);
    outl(0xCF8, addr);
    return inl(0xCFC);
}
static void pci_w32(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off, uint32_t val) {
    uint32_t addr = 0x80000000U | ((uint32_t)bus << 16) | ((uint32_t)dev << 11) | ((uint32_t)fn << 8) | (off & 0xFCU);
    outl(0xCF8, addr);
    outl(0xCFC, val);
}

/* SysV ABI runtime primitives called directly by compiled Pure-Simple guest */
__attribute__((sysv_abi))
void bm_lfb_write32(int64_t fb_addr, int64_t idx, int64_t argb) {
    volatile uint32_t *p = (volatile uint32_t *)(uintptr_t)fb_addr;
    p[idx] = (uint32_t)argb;
}

__attribute__((sysv_abi))
void bm_lfb_write64(int64_t fb_addr, int64_t idx, int64_t pair_argb) {
    volatile uint64_t *p = (volatile uint64_t *)(uintptr_t)(fb_addr + idx * 4);
    *p = (uint64_t)pair_argb;
}

__attribute__((sysv_abi))
int64_t bm_lfb_read32(int64_t fb_addr, int64_t idx) {
    volatile uint32_t *p = (volatile uint32_t *)(uintptr_t)fb_addr;
    return (int64_t)(uint64_t)p[idx];
}

/* Crisp 5x7 scaled into 8x16 cell so labels in SimpleOS WM telemetry are legible */
static void glyph_5x7_bits(uint8_t ch, uint8_t rows[7]) {
    for (int i = 0; i < 7; i++) rows[i] = 0;
    if (ch >= 'a' && ch <= 'z') ch = (uint8_t)(ch - 'a' + 'A');
    switch (ch) {
        case 'A': rows[0]=0x0E;rows[1]=0x11;rows[2]=0x11;rows[3]=0x1F;rows[4]=0x11;rows[5]=0x11;rows[6]=0x11; break;
        case 'B': rows[0]=0x1E;rows[1]=0x11;rows[2]=0x11;rows[3]=0x1E;rows[4]=0x11;rows[5]=0x11;rows[6]=0x1E; break;
        case 'C': rows[0]=0x0E;rows[1]=0x11;rows[2]=0x10;rows[3]=0x10;rows[4]=0x10;rows[5]=0x11;rows[6]=0x0E; break;
        case 'D': rows[0]=0x1C;rows[1]=0x12;rows[2]=0x11;rows[3]=0x11;rows[4]=0x11;rows[5]=0x12;rows[6]=0x1C; break;
        case 'E': rows[0]=0x1F;rows[1]=0x10;rows[2]=0x10;rows[3]=0x1E;rows[4]=0x10;rows[5]=0x10;rows[6]=0x1F; break;
        case 'F': rows[0]=0x1F;rows[1]=0x10;rows[2]=0x10;rows[3]=0x1E;rows[4]=0x10;rows[5]=0x10;rows[6]=0x10; break;
        case 'G': rows[0]=0x0E;rows[1]=0x11;rows[2]=0x10;rows[3]=0x17;rows[4]=0x11;rows[5]=0x11;rows[6]=0x0F; break;
        case 'H': rows[0]=0x11;rows[1]=0x11;rows[2]=0x11;rows[3]=0x1F;rows[4]=0x11;rows[5]=0x11;rows[6]=0x11; break;
        case 'I': rows[0]=0x0E;rows[1]=0x04;rows[2]=0x04;rows[3]=0x04;rows[4]=0x04;rows[5]=0x04;rows[6]=0x0E; break;
        case 'J': rows[0]=0x07;rows[1]=0x02;rows[2]=0x02;rows[3]=0x02;rows[4]=0x12;rows[5]=0x12;rows[6]=0x0C; break;
        case 'K': rows[0]=0x11;rows[1]=0x12;rows[2]=0x14;rows[3]=0x18;rows[4]=0x14;rows[5]=0x12;rows[6]=0x11; break;
        case 'L': rows[0]=0x10;rows[1]=0x10;rows[2]=0x10;rows[3]=0x10;rows[4]=0x10;rows[5]=0x10;rows[6]=0x1F; break;
        case 'M': rows[0]=0x11;rows[1]=0x1B;rows[2]=0x15;rows[3]=0x15;rows[4]=0x11;rows[5]=0x11;rows[6]=0x11; break;
        case 'N': rows[0]=0x11;rows[1]=0x19;rows[2]=0x15;rows[3]=0x13;rows[4]=0x11;rows[5]=0x11;rows[6]=0x11; break;
        case 'O': rows[0]=0x0E;rows[1]=0x11;rows[2]=0x11;rows[3]=0x11;rows[4]=0x11;rows[5]=0x11;rows[6]=0x0E; break;
        case 'P': rows[0]=0x1E;rows[1]=0x11;rows[2]=0x11;rows[3]=0x1E;rows[4]=0x10;rows[5]=0x10;rows[6]=0x10; break;
        case 'Q': rows[0]=0x0E;rows[1]=0x11;rows[2]=0x11;rows[3]=0x11;rows[4]=0x15;rows[5]=0x12;rows[6]=0x0D; break;
        case 'R': rows[0]=0x1E;rows[1]=0x11;rows[2]=0x11;rows[3]=0x1E;rows[4]=0x14;rows[5]=0x12;rows[6]=0x11; break;
        case 'S': rows[0]=0x0F;rows[1]=0x10;rows[2]=0x10;rows[3]=0x0E;rows[4]=0x01;rows[5]=0x01;rows[6]=0x1E; break;
        case 'T': rows[0]=0x1F;rows[1]=0x04;rows[2]=0x04;rows[3]=0x04;rows[4]=0x04;rows[5]=0x04;rows[6]=0x04; break;
        case 'U': rows[0]=0x11;rows[1]=0x11;rows[2]=0x11;rows[3]=0x11;rows[4]=0x11;rows[5]=0x11;rows[6]=0x0E; break;
        case 'V': rows[0]=0x11;rows[1]=0x11;rows[2]=0x11;rows[3]=0x11;rows[4]=0x11;rows[5]=0x0A;rows[6]=0x04; break;
        case 'W': rows[0]=0x11;rows[1]=0x11;rows[2]=0x11;rows[3]=0x15;rows[4]=0x15;rows[5]=0x1B;rows[6]=0x11; break;
        case 'X': rows[0]=0x11;rows[1]=0x11;rows[2]=0x0A;rows[3]=0x04;rows[4]=0x0A;rows[5]=0x11;rows[6]=0x11; break;
        case 'Y': rows[0]=0x11;rows[1]=0x11;rows[2]=0x0A;rows[3]=0x04;rows[4]=0x04;rows[5]=0x04;rows[6]=0x04; break;
        case 'Z': rows[0]=0x1F;rows[1]=0x01;rows[2]=0x02;rows[3]=0x04;rows[4]=0x08;rows[5]=0x10;rows[6]=0x1F; break;
        case '0': rows[0]=0x0E;rows[1]=0x11;rows[2]=0x13;rows[3]=0x15;rows[4]=0x19;rows[5]=0x11;rows[6]=0x0E; break;
        case '1': rows[0]=0x04;rows[1]=0x0C;rows[2]=0x04;rows[3]=0x04;rows[4]=0x04;rows[5]=0x04;rows[6]=0x0E; break;
        case '2': rows[0]=0x0E;rows[1]=0x11;rows[2]=0x01;rows[3]=0x02;rows[4]=0x04;rows[5]=0x08;rows[6]=0x1F; break;
        case '3': rows[0]=0x1E;rows[1]=0x01;rows[2]=0x01;rows[3]=0x0E;rows[4]=0x01;rows[5]=0x01;rows[6]=0x1E; break;
        case '4': rows[0]=0x02;rows[1]=0x06;rows[2]=0x0A;rows[3]=0x12;rows[4]=0x1F;rows[5]=0x02;rows[6]=0x02; break;
        case '5': rows[0]=0x1F;rows[1]=0x10;rows[2]=0x1E;rows[3]=0x01;rows[4]=0x01;rows[5]=0x11;rows[6]=0x0E; break;
        case '6': rows[0]=0x06;rows[1]=0x08;rows[2]=0x10;rows[3]=0x1E;rows[4]=0x11;rows[5]=0x11;rows[6]=0x0E; break;
        case '7': rows[0]=0x1F;rows[1]=0x01;rows[2]=0x02;rows[3]=0x04;rows[4]=0x08;rows[5]=0x08;rows[6]=0x08; break;
        case '8': rows[0]=0x0E;rows[1]=0x11;rows[2]=0x11;rows[3]=0x0E;rows[4]=0x11;rows[5]=0x11;rows[6]=0x0E; break;
        case '9': rows[0]=0x0E;rows[1]=0x11;rows[2]=0x11;rows[3]=0x0F;rows[4]=0x01;rows[5]=0x02;rows[6]=0x0C; break;
        case '[': rows[0]=0x0E;rows[1]=0x08;rows[2]=0x08;rows[3]=0x08;rows[4]=0x08;rows[5]=0x08;rows[6]=0x0E; break;
        case ']': rows[0]=0x0E;rows[1]=0x02;rows[2]=0x02;rows[3]=0x02;rows[4]=0x02;rows[5]=0x02;rows[6]=0x0E; break;
        case ':': rows[0]=0x00;rows[1]=0x04;rows[2]=0x04;rows[3]=0x00;rows[4]=0x04;rows[5]=0x04;rows[6]=0x00; break;
        case '-': rows[0]=0x00;rows[1]=0x00;rows[2]=0x00;rows[3]=0x1F;rows[4]=0x00;rows[5]=0x00;rows[6]=0x00; break;
        case '+': rows[0]=0x00;rows[1]=0x04;rows[2]=0x04;rows[3]=0x1F;rows[4]=0x04;rows[5]=0x04;rows[6]=0x00; break;
        case '=': rows[0]=0x00;rows[1]=0x00;rows[2]=0x1F;rows[3]=0x00;rows[4]=0x1F;rows[5]=0x00;rows[6]=0x00; break;
        case '(': rows[0]=0x02;rows[1]=0x04;rows[2]=0x08;rows[3]=0x08;rows[4]=0x08;rows[5]=0x04;rows[6]=0x02; break;
        case ')': rows[0]=0x08;rows[1]=0x04;rows[2]=0x02;rows[3]=0x02;rows[4]=0x02;rows[5]=0x04;rows[6]=0x08; break;
        case '.': rows[0]=0x00;rows[1]=0x00;rows[2]=0x00;rows[3]=0x00;rows[4]=0x00;rows[5]=0x06;rows[6]=0x06; break;
        case '/': rows[0]=0x01;rows[1]=0x02;rows[2]=0x02;rows[3]=0x04;rows[4]=0x08;rows[5]=0x08;rows[6]=0x10; break;
        default: break;
    }
}

__attribute__((sysv_abi))
int64_t bm_glyph_row_bits(int64_t ch, int64_t row) {
    if (row < 2 || row >= 16) return 0;
    uint8_t rows[7];
    glyph_5x7_bits((uint8_t)(ch & 0x7F), rows);
    int r = (int)((row - 2) / 2);
    if (r < 0 || r >= 7) return 0;
    return (int64_t)(rows[r] << 2);
}

UINTN efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
    (void)ImageHandle;
    uint64_t bga_fb = 0;
    uint32_t bga_vendor = 0;
    for (uint8_t dev = 0; dev < 32; dev++) {
        uint32_t vd = pci_r32(0, dev, 0, 0x00);
        if (vd == 0x11111234U) {
            uint32_t cmd = pci_r32(0, dev, 0, 0x04);
            pci_w32(0, dev, 0, 0x04, cmd | 0x07U);
            uint32_t bar0 = pci_r32(0, dev, 0, 0x10);
            uint32_t bar1 = pci_r32(0, dev, 0, 0x14);
            bga_fb = (uint64_t)(bar0 & ~0xFULL);
            if ((bar0 & 0x6U) == 0x4U && bar1) bga_fb |= ((uint64_t)bar1 << 32);
            bga_vendor = vd;
            break;
        }
    }

    outw(0x01CE, 0);
    UINT16 bga_id = inw(0x01CF);
    const int64_t W = 1280;
    const int64_t H = 800;
    const int64_t theme = SIMPLEOS_OVMF_THEME;

    if ((bga_id & 0xFFF0) != 0xB0C0 || bga_fb == 0) {
        serial_s("SIMPLEOS_OVMF_WM_ERROR=no_bga_lfb\n");
        for (;;) __asm__ volatile("hlt");
    }

    outw(0x01CE, 4); outw(0x01CF, 0x00);
    outw(0x01CE, 1); outw(0x01CF, (UINT16)W);
    outw(0x01CE, 2); outw(0x01CF, (UINT16)H);
    outw(0x01CE, 3); outw(0x01CF, 32);
    outw(0x01CE, 4); outw(0x01CF, 0x41);

    /* Allocate cached 4 MiB RAM scratch buffer for C0/C1/C2 oracle verification */
    uint64_t scratch_addr = 0;
    UINTN pages = (W * H * 4 + 4095) / 4096;
    UINTN alloc_st = SystemTable->BootServices->AllocatePages(0 /* AnyPages */, 2 /* EfiLoaderData */, pages, &scratch_addr);
    if (alloc_st != 0 || scratch_addr == 0) scratch_addr = bga_fb;

    uint64_t t0 = read_tsc();
    int64_t h_c0 = simpleos_ovmf_wm_render((int64_t)scratch_addr, W, H, W, theme, 0);
    uint64_t c0_cycles = read_tsc() - t0;

    uint64_t t1 = read_tsc();
    int64_t h_c1 = simpleos_ovmf_wm_render((int64_t)scratch_addr, W, H, W, theme, 1);
    uint64_t c1_cycles = read_tsc() - t1;

    uint64_t t2 = read_tsc();
    int64_t h_c2 = simpleos_ovmf_wm_render((int64_t)scratch_addr, W, H, W, theme, 2);
    uint64_t c2_cycles = read_tsc() - t2;

    /* Present scratch buffer to physical Bochs BGA LFB using 64-bit packed stores */
    uint64_t t3 = read_tsc();
    volatile uint64_t *dst64 = (volatile uint64_t *)(uintptr_t)bga_fb;
    const uint64_t *src64 = (const uint64_t *)(uintptr_t)scratch_addr;
    if (scratch_addr != bga_fb) {
        int64_t pairs = (W * H) / 2;
        for (int64_t i = 0; i < pairs; i++) dst64[i] = src64[i];
    }
    uint64_t present_cycles = read_tsc() - t3;

    serial_s("SIMPLEOS_OVMF_WM_THEME="); serial_u((uint64_t)theme); serial_s("\n");
    serial_s("SIMPLEOS_OVMF_BGA_PCI="); serial_hex(bga_vendor); serial_s("\n");
    serial_s("SIMPLEOS_OVMF_BGA_ID="); serial_hex(bga_id); serial_s("\n");
    serial_s("SIMPLEOS_OVMF_LFB_ADDR="); serial_hex(bga_fb); serial_s("\n");
    serial_s("SIMPLEOS_OVMF_RES=1280x800x32\n");
    serial_s("SIMPLEOS_OVMF_C0_CYCLES="); serial_u(c0_cycles); serial_s("\n");
    serial_s("SIMPLEOS_OVMF_C1_MMX_SWAR_CYCLES="); serial_u(c1_cycles); serial_s("\n");
    serial_s("SIMPLEOS_OVMF_C2_RETAINED_CYCLES="); serial_u(c2_cycles); serial_s("\n");
    serial_s("SIMPLEOS_OVMF_PRESENT_CYCLES="); serial_u(present_cycles); serial_s("\n");
    serial_s("SIMPLEOS_OVMF_HASH_C0="); serial_hex((uint64_t)(uint32_t)h_c0); serial_s("\n");
    serial_s("SIMPLEOS_OVMF_HASH_C1="); serial_hex((uint64_t)(uint32_t)h_c1); serial_s("\n");
    serial_s("SIMPLEOS_OVMF_HASH_C2="); serial_hex((uint64_t)(uint32_t)h_c2); serial_s("\n");
    serial_s("SIMPLEOS_OVMF_PARITY_OK="); serial_u((h_c0 == h_c1 && h_c0 == h_c2) ? 1 : 0); serial_s("\n");
    serial_s("SIMPLEOS_OVMF_WM_SCREENDUMP_READY=1\n");

    for (;;) __asm__ volatile("hlt");
    return 0;
}
