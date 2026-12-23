/* Host harness for the x86_64 boot runtime: raw rt_ptr_* scalars, and
 * rt_gui_set_fb leaving an already programmed scanout alone. The bodies under
 * test are extracted from the real boot sources by the .shs next to this file. */
#include <stdint.h>
#include <stdio.h>

typedef int64_t RuntimeValue;
RuntimeValue rt_ptr_read_u8(RuntimeValue, RuntimeValue);
RuntimeValue rt_ptr_read_i16(RuntimeValue, RuntimeValue);
RuntimeValue rt_ptr_read_i32(RuntimeValue, RuntimeValue);
RuntimeValue rt_ptr_read_i64(RuntimeValue, RuntimeValue);
RuntimeValue rt_ptr_write_i16(RuntimeValue, RuntimeValue, RuntimeValue);
RuntimeValue rt_ptr_write_i32(RuntimeValue, RuntimeValue, RuntimeValue);
RuntimeValue rt_ptr_write_i64(RuntimeValue, RuntimeValue, RuntimeValue);
RuntimeValue rt_gui_set_fb(RuntimeValue addr, RuntimeValue w);
extern uint64_t g_fb_addr, g_fb_w, g_fb_h;

/* Bochs dispi device model. */
static uint16_t dispi[16];
static uint16_t dispi_index;
static int dispi_writes;
void outw(uint16_t port, uint16_t v)
{
    if (port == 0x01CE) dispi_index = v;
    else { dispi[dispi_index & 15] = v; dispi_writes++; }
}
uint16_t inw(uint16_t port) { return port == 0x01CE ? dispi_index : dispi[dispi_index & 15]; }
uint64_t detect_vga_lfb(void) { return 0x80000000ULL; }
void serial_puts(const char *s) { (void)s; }
void serial_putchar(char c) { (void)c; }

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(void)
{
    int64_t mem[2] = {0, 0};
    RuntimeValue base = (RuntimeValue)(uintptr_t)mem;

    rt_ptr_write_i32(base, 4, 2054847231);
    CHECK(((int32_t *)mem)[1] == 2054847231); /* what the device sees */
    CHECK(((int32_t *)mem)[0] == 0);
    CHECK(rt_ptr_read_i32(base, 4) == 2054847231);
    rt_ptr_write_i32(base, 0, -5);
    CHECK(rt_ptr_read_i32(base, 0) == -5);
    CHECK(rt_ptr_read_u8(base, 0) == 0xFB && rt_ptr_read_u8(base, 1) == 0xFF);
    rt_ptr_write_i64(base, 8, 0x0123456789ABCDEFLL);
    CHECK(mem[1] == 0x0123456789ABCDEFLL);
    CHECK(rt_ptr_read_i64(base, 8) == 0x0123456789ABCDEFLL);
    rt_ptr_write_i16(base, 0, -8193);
    CHECK(((int16_t *)mem)[0] == -8193);
    CHECK(rt_ptr_read_i16(base, 0) == -8193);

    /* The desktop programmed 3840x2160 first: keep that mode. */
    dispi[1] = 3840; dispi[2] = 2160; dispi[3] = 32; dispi[4] = 0x41; dispi[6] = 3840;
    dispi_writes = 0;
    rt_gui_set_fb((RuntimeValue)0xC0000000LL, 3840);
    CHECK(dispi_writes == 0);
    CHECK(dispi[2] == 2160);
    CHECK(g_fb_h == 2160 && g_fb_w == 3840 && g_fb_addr == 0xC0000000ULL);

    /* Entries that use this call as their mode set still get one. */
    dispi[4] = 0;
    rt_gui_set_fb((RuntimeValue)0xFD000000LL, 1024);
    CHECK(dispi[1] == 1024 && dispi[2] == 768 && dispi[4] == 0x41);
    CHECK(g_fb_h == 768 && g_fb_w == 1024 && g_fb_addr == 0x80000000ULL);

    /* An enabled firmware mode of another width is not adopted. */
    dispi[1] = 1280; dispi[2] = 800; dispi[4] = 0x41;
    rt_gui_set_fb((RuntimeValue)0xFD000000LL, 1024);
    CHECK(dispi[1] == 1024 && dispi[2] == 768);

    if (failures) return 1;
    puts("PASS raw rt_ptr scalars and scanout adoption");
    return 0;
}
