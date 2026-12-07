/* Host for the Project DIVA recompilation.
 *
 * Loads the game's executable into guest memory, opens a window and calls
 * module_start. The game's own threads do the rest.
 *
 *   diva.exe <elf> <disc dir> <data dir> [seconds]
 *
 * <disc dir> holds PSP_GAME, <data dir> receives what the game writes (saves go
 * to <data dir>/ms). With [seconds] the run ends itself after printing a report
 * and capturing the screen to <data dir>/last_frame.ppm; 0 runs until the window
 * is closed.
 *
 * The report runs on a thread of its own. The game may never return from
 * module_start or may be stuck inside it, and that is when the report matters. */

#include "audio_out.h"
#include "hooks.h"
#include "extras.h"
#include "language.h"
#include "letters.h"
#include "controls.h"
#include "system_dialogs.h"
#include "language_screen.h"
#include "mods.h"
#include "module_skins.h"
#include "note_skins.h"
#include "screenshot.h"
#include "presence.h"

/* Project DIVA Recomp's application on Discord. */
#define DISCORD_APPLICATION_ID "1568866146696958012"
#include "options.h"
#include "host_settings.h"
#include "settings.h"
#include "translation.h"
#include "lifesearch.h"
#include "watch.h"
#include "ui_text.h"

#include <psprecomp/cpu.h>
#include <psprecomp/dispatch.h>
#include <psprecomp/hle.h>
#include <psprecomp/mem.h>
#include <psprecomp/module.h>
#include <psprecomp/render.h>
#include <psprecomp/window.h>

#include <direct.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

void psp_recomp_register(void);   /* in the generated diva_register.c */

/* The ceiling on how wide a module's own mapping may be, for a module linked
 * below the console's RAM window. Project Diva 1 is statically linked inside
 * RAM and pays no attention to this; Extend's dump is a relocatable PRX linked
 * at address 0, so it gets a mapping of its own. The loader now makes that
 * mapping exactly as wide as the module, and this only stops it reaching over
 * the video memory at 0x04000000, which the module mapping is checked before
 * and would otherwise swallow: 24 MB sent the game's own memory scan, which
 * writes until a write goes missing, running to 0x01800000 and back. */
#define MODULE_SPAN      0x04000000u
#define USER_MEMORY_END  0x0A000000u
#define START_STACK_SIZE 0x00040000u

/* Sound the game may have queued ahead of the card; see audio_out.c. */
#define AUDIO_LEAD_US 46000u

/* The PSP's refresh rate, and so how the game was written to run. */
#define ORIGINAL_REFRESH_HZ 59.94

static char     g_data_dir[1024];
static unsigned g_seconds;
static volatile LONG g_reporting;
static ULONGLONG g_started_ms;
static int g_mod_files;

static void report(const char *why) {
    /* Whichever failure gets here first owns the report. */
    if (InterlockedExchange(&g_reporting, 1)) {
        Sleep(INFINITE);
    }
    watch_dump();
    fprintf(stderr, "\n==== report: %s ====\n", why);
    fprintf(stderr, "frames %llu  ge commands %llu  ge vertices %llu  ge pixels %llu\n",
            (unsigned long long)psp_display_vblanks(),
            (unsigned long long)psp_ge_command_count(),
            (unsigned long long)psp_ge_vertex_count(),
            (unsigned long long)psp_ge_pixels());
    const double run_us = (double)(GetTickCount64() - g_started_ms) * 1000.0;
    fprintf(stderr, "renderer %s\n", psp_render_current()->name);
    fprintf(stderr, "of %.0f s: %.1f presented fps, GE thread busy %.1f%%, sound gaps %llu\n",
            run_us / 1e6, (double)psp_display_flips() * 1e6 / run_us,
            100.0 * (double)psp_ge_busy_us() / run_us,
            (unsigned long long)audio_out_underruns());
    double queued, at_card;
    audio_out_waits(&queued, &at_card);
    fprintf(stderr, "sound waits %.0f ms in its queue and %.0f ms at the card, on average\n", queued, at_card);
    unsigned input_peak, mixed_peak;
    audio_out_peaks(&input_peak, &mixed_peak);
    fprintf(stderr, "audio peaks (out of 32768): guest PCM %u, host mix %u\n", input_peak, mixed_peak);
    fprintf(stderr, "framebuffer 0x%08X  audio blocks %llu  bytes read %llu  ge callbacks %llu\n",
            psp_display_framebuffer(),
            (unsigned long long)psp_audio_blocks(),
            (unsigned long long)psp_io_bytes_read(),
            (unsigned long long)psp_ge_callbacks_delivered());
    fprintf(stderr, "threads created %llu started %llu  switches %llu  parks %llu  vtime %llu us\n",
            (unsigned long long)psp_threadman_created(),
            (unsigned long long)psp_threadman_started(),
            (unsigned long long)psp_threadman_switches(),
            (unsigned long long)psp_threadman_parks(),
            (unsigned long long)psp_threadman_vtime_us());
    fprintf(stderr, "bad memory accesses %llu  dispatch misses %llu  dispatch calls %llu\n",
            (unsigned long long)psp_mem_bad_access,
            (unsigned long long)psp_dispatch_misses(),
            (unsigned long long)psp_dispatch_calls());
    fprintf(stderr, "unimplemented firmware calls %llu  free user memory %u\n",
            (unsigned long long)psp_hle_unimplemented_calls(), psp_sysmem_free());
    psp_threadman_dump(stderr);
    psp_threadman_dump_times(stderr);
    psp_display_dump_frames(stderr);
    psp_sched_dump(stderr, 90);
    {
        uint64_t decoded = 0, decode_us = 0, worst = 0;
        psp_render_gl_texture_stats(&decoded, &decode_us, &worst);
        fprintf(stderr, "textures decoded %llu in %llu ms, slowest %llu ms\n", (unsigned long long)decoded,
                (unsigned long long)(decode_us / 1000), (unsigned long long)(worst / 1000));
    }
    psp_ge_dump_stats(stderr);
    psp_hle_dump_counts(stderr, 80);
    psp_hle_dump_recent(stderr);
    psp_trace_dump();

    char path[1200];
    snprintf(path, sizeof path, "%s/last_frame.ppm", g_data_dir);
    if (psp_display_capture(path) == 0) fprintf(stderr, "captured %s\n", path);
    else fprintf(stderr, "no frame to capture\n");
    fflush(stderr);
    fflush(stdout);
}

/* What is worth telling the player of what the system's save screens would have said, in the
 * language of the game. Loading says nothing when it works. Having no save says nothing either:
 * the game asks at every start, and a new player has no use for hearing it. */

static void on_savedata_event(int event) {
    switch (event) {
    case PSP_SAVEDATA_SAVED:
        psp_render_gl_show_message(ui_text("save.saved"));
        break;
    case PSP_SAVEDATA_DELETED:
        psp_render_gl_show_message(ui_text("save.deleted"));
        break;
    case PSP_SAVEDATA_FAILED:
        psp_render_gl_show_message(ui_text("save.failed"));
        break;
    case PSP_SAVEDATA_UNREADABLE:
        /* Playing on would start from nothing, and saving would then overwrite it. */
        psp_render_gl_show_held_message(ui_text("save.unreadable"));
        break;
    default:
        break;
    }
}

static void on_dispatch_miss(uint32_t addr) {
    char why[64];
    snprintf(why, sizeof why, "jump to unknown address 0x%08X", addr);
    /* The target is named, but what solves a miss is who jumped there. The
     * report below lists 4,096 function entries, which buries that answer, so
     * name the last function entered first. DIVA_LOG_INDIRECT=1 makes the
     * indirect calls leading up to this one print as they succeed. */
    printf("last function entered: 0x%08X\n", psp_trace_last());
    fflush(stdout);
    report(why);
    _Exit(3);
}

/* The first thing Windows looks at when anything faults: a vectored handler is
 * consulted before the game's own handler, before the unhandled filter and
 * before error reporting, so it speaks even when the game has taken the filter
 * away from us -- which is what happened last time: the process died of an
 * access violation inside the C runtime and none of the lines below reached
 * the log. Four of them name who faulted, what it tried to touch, on which
 * thread, and how far the game got. An access the runtime handles itself
 * arrives here too, so anything past the fourth is counted and not printed. */
static volatile LONG g_first_chance;

/* Windows can name the code at an address. Doing that turns the stack dump in
 * the fault report into a list of the calls that were still open when the
 * stack ran out, which is the difference between guessing and knowing. */
#include <dbghelp.h>

static struct {
    IMAGEHLP_SYMBOL64 symbol;
    char name[1024];
} symbol_record;

static int symbols_ready;

/* The source file and line a return address came back from, as text. */
static const char *line_at(const void *address) {
    static char line_text[512];
    IMAGEHLP_LINE64 line;
    line.SizeOfStruct = sizeof(IMAGEHLP_LINE64);
    unsigned long displacement = 0;
    line_text[0] = '\0';
    if (SymGetLineFromAddr64(GetCurrentProcess(),
                             (ULONG64)(uintptr_t)address, &displacement,
                             &line) && line.FileName) {
        snprintf(line_text, sizeof line_text, "%s:%lu", line.FileName,
                 (unsigned long)line.LineNumber);
    }
    return line_text[0] != '\0' ? line_text : NULL;
}

static const char *symbol_at(const void *address) {
    symbol_record.symbol.SizeOfStruct = sizeof(IMAGEHLP_SYMBOL64);
    symbol_record.symbol.MaxNameLength = sizeof symbol_record.name;
    ULONG64 displacement = 0;
    if (SymGetSymFromAddr64(GetCurrentProcess(),
                            (ULONG64)(uintptr_t)address, &displacement,
                            &symbol_record.symbol) &&
        symbol_record.symbol.Name[0] != '\0') {
        return symbol_record.symbol.Name;
    }
    return NULL;
}

static LONG WINAPI on_crash_first(EXCEPTION_POINTERS *e) {
    const LONG seen = InterlockedIncrement(&g_first_chance);
    if (seen <= 4) {
        const EXCEPTION_RECORD *r = e->ExceptionRecord;
        fprintf(stderr, "\nfirst chance host exception 0x%08lX at %p on thread %lu%s\n",
                r->ExceptionCode, r->ExceptionAddress, GetCurrentThreadId(),
                seen == 4 ? ", further ones counted and not printed" : "");
        fprintf(stderr, "  it tried to %s address 0x%016llX\n",
                ((r->ExceptionInformation[0] >> 63) & 1) ? "write" : "read",
                r->ExceptionInformation[1]);
        fprintf(stderr, "  frames %llu  ge commands %llu  bad memory accesses %llu  "
                "dispatch misses %llu  last function entered 0x%08X\n",
                (unsigned long long)psp_display_vblanks(), (unsigned long long)psp_ge_command_count(),
                (unsigned long long)psp_mem_bad_access, (unsigned long long)psp_dispatch_misses(),
                psp_trace_last());
        /* Where in this program the fault sits and what the stack of the thread
         * that faulted holds. An overflow shows the same handful of addresses
         * repeating all the way down past the end of the stack; a wild jump
         * shows a stop that is not part of the program at all. The numbers
         * marked "the program plus" can be looked up in the linker's map. */
        const BYTE *image = (const BYTE *)GetModuleHandleA(NULL);
        /* VirtualQuery only reports one region, which is far smaller than the
         * whole program, so the size of the image comes from its own header. */
        const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)image;
        const IMAGE_NT_HEADERS *nt =
            (const IMAGE_NT_HEADERS *)(image + dos->e_lfanew);
        const size_t image_size = (size_t)nt->OptionalHeader.SizeOfImage;
        const BYTE *const where = (const BYTE *)r->ExceptionAddress;
        fprintf(stderr, "  this program is %llu bytes at %p, so the faulting code is the program plus 0x%llX\n",
                (unsigned long long)image_size, (const void *)image,
                (unsigned long long)(where - image));
        const BYTE *const stop_at = (const BYTE *)e->ContextRecord->Rsp;
        MEMORY_BASIC_INFORMATION page;
        fprintf(stderr, "  its stack pointer stopped at %p\n", (const void *)stop_at);
        if (VirtualQuery((LPCVOID)stop_at, &page, sizeof page)) {
            fprintf(stderr, "  that address sits in a %s region %p..%p that is %s\n",
                    page.State == MEM_COMMIT ? "committed"
                        : (page.State == MEM_RESERVE ? "reserved but unused" : "free"),
                    (const void *)page.BaseAddress,
                    (const void *)((BYTE *)page.BaseAddress + page.RegionSize),
                    (page.Protect & PAGE_GUARD) ? "guarded, so reading it fails" : "readable");
        }
        /* The page the stack pointer landed on is the guarded one, so the words
         * worth reading begin one page above it. Walking upwards from there
         * recovers the calls that were still on the stack when it ran out. */
        const BYTE *sp = (const BYTE *)(((uintptr_t)stop_at + 0x1000) & ~(uintptr_t)0xFFF);
        const BYTE *const scan_stop = stop_at + 8 * 200000;   /* 1.6 MiB of stack */
        int shown = 0;
        int scanned = 0;
        for (; sp < scan_stop; sp += 8, scanned++) {
            if (((uintptr_t)sp & 0xFFF) == 0 &&
                (!VirtualQuery((LPCVOID)sp, &page, sizeof page) ||
                 page.State != MEM_COMMIT || (page.Protect & PAGE_GUARD))) {
                break;
            }
            const BYTE *value = *(const BYTE *const *)sp;
            if (value >= image && value < image + image_size) {
                const char *name = symbols_ready ? symbol_at(value) : NULL;
                const char *source = symbols_ready ? line_at(value) : NULL;
                if (name || source) {
                    fprintf(stderr,
                            "    %llu bytes above where it stopped holds %s at %s\n",
                            (unsigned long long)(sp - stop_at),
                            name ? name : "(unnamed)",
                            source ? source : "an unknown place in the source");
                } else {
                    fprintf(stderr,
                            "    %llu bytes above where it stopped holds the program plus 0x%llX\n",
                            (unsigned long long)(sp - stop_at),
                            (unsigned long long)(value - image));
                }
                shown++;
            }
        }
        fprintf(stderr, "  %d words read, %d of them point into this program\n",
                scanned, shown);
        fflush(stderr);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static LONG WINAPI on_crash(EXCEPTION_POINTERS *e) {
    char why[128];
    snprintf(why, sizeof why, "host exception 0x%08lX at %p",
             e->ExceptionRecord->ExceptionCode, e->ExceptionRecord->ExceptionAddress);
    report(why);
    _Exit(4);
}

static const char *g_disc_dir;
static int g_ask_language, g_ask_at_title;

/* The game waits here, in the middle of reading the title screen's picture, until there is an answer. */
static void at_title(void) {
    if (!g_ask_at_title) return;
    if (g_ask_language) language_apply(language_screen_run(g_options.language, g_disc_dir));
    /* DIVA_ASK_CONFIRM, a test switch, asks again even with a choice saved. */
    if (g_options.confirm_cross < 0 || getenv("DIVA_ASK_CONFIRM")) controls_ask_confirm();
    options_save(g_data_dir);
}

static unsigned __stdcall watchdog(void *arg) {
    (void)arg;
    host_settings_start(g_data_dir);
    const ULONGLONG start = GetTickCount64();
    ULONGLONG next_beat = start + 5000;
    for (;;) {
        Sleep(20);
        host_settings_poll();
        const ULONGLONG now = GetTickCount64();
        if (psp_window_closed()) { report("window closed"); _Exit(0); }
        if (psp_exit_requested()) { report("the game asked to exit"); _Exit(0); }
        if (g_seconds && now - start >= g_seconds * 1000ull) { report("time limit"); _Exit(0); }
        if (now >= next_beat) {
            next_beat += 5000;
            watch_dump();
            static uint64_t last_trims;
            const uint64_t trims = audio_out_trims();
            if (trims != last_trims) {
                fprintf(stderr, "[%3llus] sound trimmed %llu times\n", (unsigned long long)((now - start) / 1000),
                        (unsigned long long)(trims - last_trims));
                last_trims = trims;
            }
            static uint64_t last_flips, last_busy, last_gaps;
            const uint64_t flips = psp_display_flips(), busy = psp_ge_busy_us(), gaps = audio_out_underruns();
            static uint64_t last_life, last_asleep, last_sema, last_queue, last_decoded, last_decode_us;
            uint64_t life = 0, asleep = 0, sema = 0, queue = 0, decoded = 0, decode_us = 0, worst = 0;
            psp_threadman_times("user_main", &life, &asleep, &sema, &queue);
            psp_render_gl_texture_stats(&decoded, &decode_us, &worst);
            const double span = life > last_life ? (double)(life - last_life) : 1.0;
            fprintf(stderr, "[%3llus] %2llu fps  GE %2llu%%  gaps %llu  main run %2.0f%% sema %2.0f%% queue %2.0f%%"
                            "  tex %llu in %llu ms\n",
                    (unsigned long long)((now - start) / 1000),
                    (unsigned long long)((flips - last_flips) / 5),
                    (unsigned long long)((busy - last_busy) / 50000),
                    (unsigned long long)(gaps - last_gaps),
                    100.0 * (span - (double)(asleep - last_asleep) - (double)(queue - last_queue)) / span,
                    100.0 * (double)(sema - last_sema) / span,
                    100.0 * (double)(queue - last_queue) / span,
                    (unsigned long long)(decoded - last_decoded),
                    (unsigned long long)((decode_us - last_decode_us) / 1000));
            last_life = life;
            last_asleep = asleep;
            last_sema = sema;
            last_queue = queue;
            last_decoded = decoded;
            last_decode_us = decode_us;
            last_flips = flips;
            last_busy = busy;
            last_gaps = gaps;
            /* DIVA_CAPTURE_DIR: keep the game's own picture at every beat, for finding where a run goes wrong. */
            const char *capture_dir = getenv("DIVA_CAPTURE_DIR");
            if (capture_dir) {
                char shot[MAX_PATH + 32];
                snprintf(shot, sizeof shot, "%s/frame_%03llu.ppm", capture_dir, (unsigned long long)((now - start) / 1000));
                psp_display_capture(shot);
            }
            fprintf(stderr, "       frames %llu  ge %llu  read %llu  switches %llu  bad %llu\n",
                    (unsigned long long)psp_display_vblanks(),
                    (unsigned long long)psp_ge_command_count(),
                    (unsigned long long)psp_io_bytes_read(),
                    (unsigned long long)psp_threadman_switches(),
                    (unsigned long long)psp_mem_bad_access);
        }
    }
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s <elf> <disc dir> <data dir> [seconds]\n", argv[0]);
        return 2;
    }
    const char *elf = argv[1];
    snprintf(g_data_dir, sizeof g_data_dir, "%s", argv[3]);
    g_seconds = argc > 4 ? (unsigned)strtoul(argv[4], NULL, 10) : 0;

    setvbuf(stderr, NULL, _IONBF, 0);
    settings_load_dev(g_data_dir);
    settings_load(g_data_dir);
    /* Both: the vectored handler speaks first even if the game takes the
     * filter away, and the filter still owns the full report when it survives. */
    /* Read the debug information that sits next to this program so the fault
     * report can name the code it finds on the stack. */
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_LOAD_LINES);
    symbols_ready = SymInitialize(GetCurrentProcess(), NULL, TRUE) != 0;
    int win32_error = (int)GetLastError();
    /* Whether this works decides if the fault report names functions or only
     * gives offsets, so say which it is going to do. */
    fprintf(stderr, "symbol reader for %s: %s (windows error %d)\n", argv[0],
            symbols_ready ? "ready" : "unavailable", win32_error);
    if (symbols_ready) {
        const char *self = symbol_at((const void *)main);
        const char *source = line_at((const void *)main);
        fprintf(stderr, "  a known function names as %s and its source as %s\n",
                self ? self : "nothing", source ? source : "nothing");
    }
    AddVectoredExceptionHandler(1, on_crash_first);
    SetUnhandledExceptionFilter(on_crash);

    char ms[1100];
    snprintf(ms, sizeof ms, "%s/ms", g_data_dir);
    _mkdir(g_data_dir);
    _mkdir(ms);

    if (psp_mem_init() != 0) { fprintf(stderr, "memory init failed\n"); return 1; }
    psp_module m;
    if (psp_module_load(elf, MODULE_SPAN, &m) != 0) return 1;

    psp_cpu_reset();
    psp_hle_init();
    psp_threadman_set_realtime(1);
    psp_set_miss_handler(on_dispatch_miss);
    /* The twelve indirect calls that work, each with the function that made
     * them, are the context for the first one that does not. */
    extern int psp_log_indirect;
    if (getenv("DIVA_LOG_INDIRECT")) psp_log_indirect = 1;
    /* DIVA_FPS is for tests: the game's speed follows this rate. */
    const char *fps = getenv("DIVA_FPS");
    psp_display_set_refresh_rate(fps ? strtod(fps, NULL) : ORIGINAL_REFRESH_HZ);
    /* The name other copies see ad hoc; the computer's name when not given. */
    if (getenv("DIVA_NICKNAME")) psp_netadhoc_set_nickname(getenv("DIVA_NICKNAME"));

    /* Everything past the image is the game's to allocate. The module's mapping
     * now ends with the image, so the heap cannot start below the RAM window:
     * there its writes would fall outside every region. On a real PSP the game
     * allocates inside RAM too, so this is the shape the firmware had. */
    uint32_t heap_lo = (m.mem_end + 0xFFFu) & ~0xFFFu;
    if (heap_lo < PSP_RAM_BASE) heap_lo = PSP_RAM_BASE;
    psp_sysmem_set_range(heap_lo, USER_MEMORY_END);
    const uint32_t stack = psp_sysmem_alloc(START_STACK_SIZE, 1);
    if (!stack) { fprintf(stderr, "no memory for the start stack\n"); return 1; }
    m.stack_top = stack + START_STACK_SIZE - 16;

    psp_io_set_root(g_data_dir);
    psp_io_set_disc_root(argv[2]);

    psp_recomp_register();

    fprintf(stderr, "module 0x%08X..0x%08X  entry 0x%08X  gp 0x%08X  %d constructors  %u functions\n",
            m.base, m.mem_end, m.entry, m.gp, m.nctors, psp_dispatch_count());
    fprintf(stderr, "user memory free %u  disc %s  data %s\n", psp_sysmem_free(), argv[2], g_data_dir);

    if (psp_window_start("Project DIVA Recomp", 2) != 0) {
        fprintf(stderr, "could not open a window\n");
        return 1;
    }

    hooks_start();
    {
        const char *lang_dir = getenv("DIVA_LANG_DIR");
        ui_text_start(lang_dir ? lang_dir : "lang");
    }
    int chosen = 0;
    if (g_settings.translations || g_settings.extras) chosen = options_load(g_data_dir);
    if (g_settings.extras && g_options.ask_language >= 0) g_settings.language_prompt = g_options.ask_language;
    if (g_settings.extras) {
        if (g_options.render_scale && !getenv("DIVA_RENDER_SCALE")) g_settings.render_scale = g_options.render_scale;
        if (g_options.smoothing >= 0) g_settings.present_linear = g_options.smoothing;
        psp_window_set_mode(g_options.display_mode);
        controls_start(argv[2]);
        system_dialogs_start();
    }
    language_start(g_data_dir);
    if (g_settings.translations) {
        const char *lang_dir = getenv("DIVA_LANG_DIR");
        translation_start(lang_dir ? lang_dir : "lang", g_data_dir);
        language_apply(g_options.language);
        /* The picture the title screen starts with: the intros have been and gone by then. */
        /* DIVA_SKIP_LANGUAGE, a test switch, goes on with the language saved, for runs left alone. */
        g_ask_language = (g_settings.language_prompt || !chosen) && !(chosen && getenv("DIVA_SKIP_LANGUAGE"));
        if (g_ask_language || (g_settings.extras && (g_options.confirm_cross < 0 || getenv("DIVA_ASK_CONFIRM")))) {
            g_disc_dir = argv[2];
            g_ask_at_title = 1;
        }
    }
    if (g_settings.extras) {
        char romaji[1100];
        snprintf(romaji, sizeof romaji, "%s\\..\\lang\\romaji", g_data_dir);
        translation_romaji_start(romaji);
        extras_start(g_data_dir);
    }
    if (g_ask_at_title) mods_on_first_read("title.png", at_title);

    /* By default beside the game's data. */
    const char *mods_dir = getenv("DIVA_MODS");
    if (g_settings.mods) {
        char default_mods[1100];
        snprintf(default_mods, sizeof default_mods, "%s\\..\\mods", g_data_dir);
        g_mod_files = mods_init(mods_dir ? mods_dir : default_mods);
        module_skins_scan(mods_dir ? mods_dir : default_mods, argv[2], g_data_dir);
        /* Note skins are more choices in Options, so they come with the extras. */
        if (g_settings.extras && note_skins_scan(mods_dir ? mods_dir : default_mods, g_data_dir) && g_options.note_skin[0]) {
            const int skin = note_skins_find(g_options.note_skin);
            if (skin >= 0) g_options.note_style = OPTIONS_NOTES_COUNT + skin;
        }
    }

    if (strcmp(g_settings.renderer, "software") != 0) {
        psp_render_gl_set_scale(g_settings.render_scale);
        /* The edition with no extras keeps to the PSP's screen. */
        if (g_settings.extras || getenv("DIVA_WIDE")) {
            psp_render_gl_set_wide(1);
            psp_render_gl_set_wide_view(g_options.wide_view);
            psp_render_gl_set_blur(g_options.blur);
            /* title.png: the title screen's logo and words sit on its 3D scene, which is not moved. */
            psp_render_gl_keep_in_place(0x6EDA8883u);
        }
        psp_render_gl_set_present_filter(g_settings.present_linear);
        if (g_settings.extras) psp_render_gl_set_background_dim(g_options.background_dim);
        if (g_settings.extras) language_notes_changed();
        /* What the renderer learns, kept for the next game: where the footer's pieces go. */
        psp_render_gl_set_state_dir(g_data_dir);
        /* DIVA_SAVE_TEXTURES saves what is still at the game's own resolution. */
        if (getenv("DIVA_SAVE_TEXTURES")) {
            char dump_dir[1100];
            snprintf(dump_dir, sizeof dump_dir, "%s\\texture_cache", g_data_dir);
            _mkdir(dump_dir);
            psp_render_gl_set_dump_dir(dump_dir);
        }
        if (g_settings.hd_textures) {
            char hd_dir[1100];
            snprintf(hd_dir, sizeof hd_dir, "%s\\..\\textures_hd", g_data_dir);
            psp_render_gl_set_replacement_dir(hd_dir);
            letters_load(hd_dir);
        }
        const char *overlay = getenv("DIVA_SHOW_FPS");
        if (overlay) psp_render_gl_set_overlay(overlay[0] && overlay[0] != '0');
        else psp_render_gl_set_overlay(g_settings.extras && g_options.show_fps);
        if (psp_render_select("gl") == 0) {
            psp_window_set_external(1);
            /* The game's own screenshots, kept in the player's Pictures folder. */
            psp_utility_set_screenshot_handler(screenshot_take);
        }
    }
    /* What the player is doing, on their Discord profile. The application's id is public: it is the
     * name Discord shows, not a secret. DIVA_DISCORD_ID in dev.ini can name another for testing. */
    const char *discord_id = getenv("DIVA_DISCORD_ID");
    presence_start(discord_id ? discord_id : DISCORD_APPLICATION_ID);
    psp_ge_set_async(1);

    g_started_ms = GetTickCount64();
    audio_out_start();
    if (g_settings.save_messages) psp_savedata_set_event_handler(on_savedata_event);
    if (g_mod_files) {
        char line[64];
        snprintf(line, sizeof line, "Mods: %d", g_mod_files);
        psp_render_gl_show_message(line);
    }
    psp_audio_set_sink(audio_out_submit);
    psp_audio_set_lead(AUDIO_LEAD_US);
    _beginthreadex(NULL, 0x01000000, watchdog, NULL, 0, NULL);

    watch_start();
    lifesearch_start();
    const uint32_t result = psp_module_start(&m);
    fprintf(stderr, "module_start returned 0x%08X\n", result);

    /* The game's threads keep running. This one is the vblank interrupt. The
     * watchdog ends the process.
     *
     * The game wakes on the interrupt, works, then waits for the next refresh. With
     * both at the same moment it misses that refresh every frame and runs at 30, so
     * how long the interrupt comes after a refresh is a setting. */
    for (;;) {
        psp_display_wait_vblank();
        if (g_settings.interrupt_offset_us) psp_threadman_sleep_us(g_settings.interrupt_offset_us);
        psp_sched_note("vblank interrupt", NULL, 0);
        psp_intr_tick();
    }
}
