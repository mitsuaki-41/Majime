#include "app.h"
#include "frequency.h"
#include <pspkernel.h>
#include <pspiofilemgr_devctl.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>

char entries[LINES][96], metrics[96] = "CPU: --%, GU: --%, RAM free: -- MiB, Disk(mem0): --%";
int logged;

// Newlib reserves its heap in a single user partition block at startup.
// Remember its actual size: the kernel reports the whole block as occupied.
static SceSize heap_bytes;
SceUID __real_sceKernelAllocPartitionMemory(SceUID part, const char *name, int type,
                                            SceSize size, void *addr);
SceUID __wrap_sceKernelAllocPartitionMemory(SceUID part, const char *name, int type,
                                            SceSize size, void *addr)
{
    SceUID id = __real_sceKernelAllocPartitionMemory(part, name, type, size, addr);
    if (id > 0 && part == 2 && name && !strcmp(name, "heap_block"))
        heap_bytes = size;
    return id;
}

static void free_ram(char *value, size_t size)
{
    unsigned used = mallinfo().uordblks;
    if (!heap_bytes || used > heap_bytes) {
        snprintf(value, size, "--");
        return;
    }
    uint64_t bytes = (uint64_t)sceKernelTotalFreeMemSize() + (heap_bytes - used);
    unsigned tenths = (unsigned)((bytes * 10 + 524288) / 1048576);
    snprintf(value, size, "%u.%u", tenths / 10, tenths % 10);
}

// Only successful new GIF frames count. Exclude redraws and time in the log.
enum { GIF_WINDOW = 21 };
static struct {
    uint64_t time[GIF_WINDOW];
    unsigned decode[GIF_WINDOW];
    int count, next;
} gif;

void reset_gif_stats(void)
{
    gif.count = gif.next = 0;
}

void record_gif_frame(uint64_t now, unsigned decode_us)
{
    gif.time[gif.next] = now;
    gif.decode[gif.next] = decode_us;
    gif.next = (gif.next + 1) % GIF_WINDOW;
    if (gif.count < GIF_WINDOW)
        ++gif.count;
}

int gif_stats(char *text, size_t size)
{
    if (!gif.count)
        return 0;
    int first = gif.count == GIF_WINDOW ? gif.next : 0;
    int last = (gif.next + GIF_WINDOW - 1) % GIF_WINDOW;
    uint64_t elapsed = gif.time[last] - gif.time[first], sum = 0;
    for (int i = 0; i < gif.count; ++i)
        sum += gif.decode[i];
    unsigned tenths = (sum + 50 * gif.count) / (100 * gif.count);
    char rate[20] = "--";
    if (elapsed) {
        unsigned fps = ((gif.count - 1) * 10000000ULL + elapsed / 2) / elapsed;
        snprintf(rate, sizeof(rate), "%u.%u", fps / 10, fps % 10);
    }
    snprintf(text, size, "GIF %s FPS   Inflate %u.%u ms", rate, tenths / 10, tenths % 10);
    return 1;
}

void set_debug_mode(int enabled)
{
    app.debug = enabled;
    app.logs = app.offset = logged = 0;
    app.sampled = app.stats_start = app.stats_next = app.busy = 0;
    reset_gif_stats();
    if (!enabled)
        return;

    FILE *f = fopen(ROOT "log.txt", "w");
    if (f)
        fclose(f);
    else
        message(1, "[Log] Cannot create log.txt");
    message(0, "[Debug] Enabled");
}

void message(int error, const char *text)
{
    // Recoverable input warnings belong in the debug log only.
    if (error && error != LOG_ONLY_WARNING)
        blink_notice(text);
    if (!app.debug)
        return;
    char *line = entries[logged++ % LINES];
    int t = app.now % 86400;
    snprintf(line, 96, "%02d:%02d:%02d %s %.72s", t / 3600, t / 60 % 60,
             t % 60, error ? "WARN" : "INFO", text);
    if (error) {
        FILE *file = fopen(ROOT "log.txt", "a");
        if (file) {
            fprintf(file, "%s\n", line);
            fclose(file);
        }
    }
    if (app.logs)
        app.dirty = 1;
}

void sample_stats(uint64_t now)
{
    static uint64_t idle;
    if (!app.debug || now < app.stats_next)
        return;
    // Skip missed updates without accumulating frame jitter or polling in bursts.
    if (!app.stats_next)
        app.stats_start = now;
    unsigned phase = ui_phase(now - app.stats_start);
    app.stats_next = now + delay_us(UI_PERIOD_TICKS - phase);
    uint64_t prev = app.sampled, dt = now - prev;
    SceKernelSystemStatus status = {.size = sizeof(status)};
    char cpu[12] = "--%", disk[12] = "--%", gu[12] = "--%";
    if (sceKernelReferSystemStatus(&status) >= 0) {
        uint64_t ticks = ((uint64_t)status.idleClocks.hi << 32) | status.idleClocks.low;
        if (prev && dt && ticks - idle <= dt)
            snprintf(cpu, sizeof(cpu), "%d%%", (int)(100 - (ticks - idle) * 100 / dt));
        idle = ticks;
    }
    if (prev && dt && app.busy <= dt)
        snprintf(gu, sizeof(gu), "%d%%", (int)(app.busy * 100 / dt));
    app.sampled = now;
    app.busy = 0;
    SceDevInf info = {0};
    SceDevctlCmd cmd = {&info};
    if (app.logs && sceIoDevctl("ms0:", SCE_PR_GETDEV, &cmd, sizeof(cmd), NULL, 0) >= 0 &&
        info.maxClusters && info.freeClusters <= info.maxClusters)
        snprintf(disk, sizeof(disk), "%d%%",
                 (int)(100 - 100ULL * info.freeClusters / info.maxClusters));
    char ram[16];
    free_ram(ram, sizeof(ram));
    snprintf(metrics, sizeof(metrics), "CPU: %s, GU: %s, RAM free: %s MiB, Disk(mem0): %s",
             cpu, gu, ram, disk);
    if (app.logs)
        app.dirty = 1;
}
