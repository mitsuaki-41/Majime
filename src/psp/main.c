#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspge.h>
#include <psppower.h>
#include <psprtc.h>
#include "app.h"
#include "storage.h"

PSP_MODULE_INFO("Majime", PSP_MODULE_USER, MAJIME_MAJOR, MAJIME_MINOR);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);

enum { FRAME_SIZE = 512 * 272 * 4 };
static PspGeContext context __attribute__((aligned(64)));
static unsigned int commands[131072] __attribute__((aligned(64)));
static volatile int exiting;

static int request_exit(int arg, int status, void *data)
{
    (void)arg;
    (void)status;
    (void)data;
    exiting = 1;
    return 0;
}

static void init_display(void)
{
    sceGuInit();
    sceGuStart(GU_DIRECT, commands);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, 512);
    sceGuDispBuffer(480, 272, (void *)FRAME_SIZE, 512);
    sceGuOffset(2048 - 240, 2048 - 136);
    sceGuViewport(2048, 2048, 480, 272);
    sceGuScissor(0, 0, 480, 272);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDepthMask(GU_TRUE);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuClearColor(0);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
    sceDisplayWaitVblankStart();
    sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512, PSP_DISPLAY_PIXEL_FORMAT_8888,
                          PSP_DISPLAY_SETBUF_NEXTVSYNC);
    sceDisplayWaitVblankStart();
}

static int present(void)
{
    // Choose the inactive surface from actual scanout, including after resume.
    unsigned char *vram = sceGeEdramGetAddr();
    void *visible = NULL;
    int stride, format;
    if (sceDisplayGetFrameBuf(&visible, &stride, &format, PSP_DISPLAY_SETBUF_IMMEDIATE) < 0)
        return 0;
    uintptr_t offset = ((uintptr_t)visible & 0x1fffffff) == (uintptr_t)vram ? FRAME_SIZE : 0;

    // Finish building the frame and updating the glyph cache before GE execution.
    sceGuStart(GU_SEND, commands);
    sceGuDrawBufferList(GU_PSM_8888, (void *)offset, 512);
    sceGuDisable(GU_DITHER);
    sceGuAlphaFunc(GU_GREATER, 0, 0xff);
    sceGuEnable(GU_ALPHA_TEST);
    draw();
    sceGuFinish();
    sceKernelDcacheWritebackAll();
    if (sceGuSendList(GU_TAIL, commands, &context) < 0)
        return 0;
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
    return sceDisplaySetFrameBuf(vram + offset, 512, PSP_DISPLAY_PIXEL_FORMAT_8888,
                                 PSP_DISPLAY_SETBUF_NEXTVSYNC) >= 0;
}

static volatile int sleep_requested, wake_requested;

static int power_event(int slot, int flags, void *data)
{
    (void)slot;
    (void)data;
    if (flags & PSP_POWER_CB_SUSPENDING)
        sleep_requested = 1;
    if (flags & PSP_POWER_CB_RESUME_COMPLETE)
        wake_requested = 1;
    return 0;
}

static int64_t local_time(void)
{
    ScePspDateTime date;
    u64 tick;
    if (sceRtcGetCurrentClockLocalTime(&date) < 0 || sceRtcGetTick(&date, &tick) < 0)
        return app.now;
    return (int64_t)(tick / sceRtcGetTickResolution()) - 62135596800LL;
}

int main(void)
{
    int callback = sceKernelCreateCallback("MajimeExit", request_exit, NULL);
    if (callback >= 0)
        sceKernelRegisterExitCallback(callback);
    int power = sceKernelCreateCallback("MajimePower", power_event, NULL);
    int slot = power < 0 ? -1 : scePowerRegisterCallback(-1, power);
    init_display();
    app.now = local_time();
    if (!storage_init()) {
        sceKernelExitGame();
        return 1;
    }
    start_app();
    if (slot < 0)
        message(1, "[Power] Callback unavailable");
    fonts_init();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
    unsigned previous = ~0u;
    const unsigned arrows = PSP_CTRL_UP | PSP_CTRL_DOWN | PSP_CTRL_LEFT | PSP_CTRL_RIGHT;
    uint64_t repeat = 0;
    int asleep = 0, mirror = 0;
    while (!exiting) {
        if (sleep_requested) {
            sleep_requested = 0;
            suspend_app();
            asleep = 1;
        }
        if (asleep && !wake_requested) {
            sceKernelDelayThreadCB(50000);
            continue;
        }
        app.now = local_time();
        if (wake_requested || study_day(app.now) != app.day) {
            if (!asleep)
                suspend_app();
            wake_requested = asleep = 0;
            resume_app();
            previous = ~0u;
            repeat = 0;
        }
        uint64_t now = sceKernelGetSystemTimeWide();
        SceCtrlData pad = {0};
        sceCtrlPeekBufferPositive(&pad, 1);
        unsigned pressed = pad.Buttons & ~previous;
        previous = pad.Buttons;
        unsigned scroll = app.logs ? arrows : (app.scene == STUDY || app.scene == DECKS) ?
                          (PSP_CTRL_UP | PSP_CTRL_DOWN) : 0;
        if (pressed & scroll)
            repeat = now + 400000;
        else if (!(previous & scroll))
            repeat = 0;
        else if (repeat && now >= repeat) {
            pressed |= previous & scroll;
            repeat = now + 90000;
        }
        if (pressed)
            input(pressed);
        if (app.debug)
            sample_stats(now);
        if (app.dirty || mirror || (app.picture_next && now >= app.picture_next) ||
            (app.marquee_next && now >= app.marquee_next) ||
            (app.notice_next && now >= app.notice_next)) {
            // After a change, refresh both scanout buffers on successive blanks.
            // New input supersedes a pending mirror. Static screens stay idle.
            mirror = app.dirty;
            app.dirty = 0;
            uint64_t start = app.debug ? sceKernelGetSystemTimeWide() : 0;
            int presented = present();
            if (!presented)
                app.dirty = 1;
            if (app.debug)
                app.busy += sceKernelGetSystemTimeWide() - start;
            sceDisplayWaitVblankStart();
            if (app.debug && presented && app.gif_decoded)
                record_gif_frame(sceKernelGetSystemTimeWide(), app.gif_decode_us);
        }
        service_close();
        sceKernelDelayThreadCB(audio_update() ? 4000 : 16000);
    }
    suspend_app();
    fonts_close();
    sceGuTerm();
    sceKernelExitGame();
    return 0;
}
