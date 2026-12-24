/* A riscv64 kernel that waits 5 seconds by its own clock. Judged by rv64_clock.shs. */
#include <stdint.h>

extern void rv64_console_putc(char);
extern int64_t rt_time_now_unix_micros(void);

static void print(const char *line)
{
    while (*line) rv64_console_putc(*line++);
    rv64_console_putc('\r');
    rv64_console_putc('\n');
}

static void say(const char *what, int64_t number)
{
    static char line[64];
    char digits[24];
    int n = 0, at = 0;
    while (what[at]) { line[at] = what[at]; at++; }
    do { digits[n++] = (char)('0' + number % 10); number /= 10; } while (number > 0);
    while (n > 0) line[at++] = digits[--n];
    line[at] = 0;
    print(line);
}

int64_t spl_start(void)
{
    int64_t start = rt_time_now_unix_micros(), now = start;
    if (start == 0) {
        print("[clock] none");
        return 0;
    }
    print("[clock] start");
    while (now - start < 5000000) {
        int64_t next = rt_time_now_unix_micros();
        if (next < now) {
            print("[clock] ran backwards");
            return 1;
        }
        now = next;
    }
    say("[clock] end ", now - start);
    return 0;
}
