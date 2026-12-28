// Runs every function of module-template/psmtx_fast.h in a built main module twice, with
// the native version and with the recompiled PowerPC code, and compares the results bit by
// bit: memory and the whole CPUState, with the scratch registers, FPSCR and cycles.
//
//   zig cc -O2 -march=native -I<GXRuntime/include> -I<folder of StaticRecompABI.h>
//       tests/psmtx_fast_equivalence.c -o psmtx_test.exe
//   psmtx_test.exe <gGP7E01_recomp.dll, GP7P01 or GP7J01> [iterations per function and input class]
//
// It also compares where the module first gives control back to the host, because the host
// delivers interrupts there. With "patched" as the third argument every chunk runs as one
// that a patch changed (ppc_dispatch_patched), as with 16:9.
//
// The module holds game code, so this isn't part of the automatic tests.

#include <immintrin.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/cpu.h"
#include "StaticRecompABI.h"

#if defined(_WIN32)
#include <windows.h>
#define SET_ENV(name, value) _putenv_s(name, value)
#else
#include <dlfcn.h>
#define SET_ENV(name, value) setenv(name, value, 1)
#endif

typedef void (*SetFastDispatch)(const u8*, u32, const u32*, u32);
typedef const StaticRecompModuleDesc* (*GetModule)(void);
typedef void (*ChunkFunction)(CPUState*);
typedef void (*SetPatchedChunk)(CPUState*, u32, ChunkFunction);
typedef int (*DispatchPatched)(CPUState*, u32, ChunkFunction);

enum { WINDOW = 0x4000, BASE = 0x80500000, STACK = 0x80503000, RETURN = 0x80003100 };

typedef struct {
    const char* name;
    u32 offset;
    int array;  // minimum count, 0 for no array
} Function;

static const Function s_functions[] = {
    {"PSMTXIdentity", 0x000, 0},
    {"PSMTXCopy", 0x02C, 0},
    {"PSMTXConcat", 0x060, 0},
    {"PSMTXInverse", 0x17C, 0},
    {"PSMTXInvXpose", 0x274, 0},
    {"PSMTXTrans", 0x57C, 0},
    {"PSMTXTransApply", 0x5B0, 0},
    {"PSMTXScale", 0x5FC, 0},
    {"PSMTXScaleApply", 0x624, 0},
    {"PSMTXMultVec", 0x978, 0},
    {"PSMTXMultVecArray", 0x9CC, 2},
    {"PSMTXMultVecSR", 0xA58, 0},
    {"PSMTXMultVecArraySR", 0xAAC, 2},
    {"PSVECAdd", 0xD14, 0},
    {"PSVECSubtract", 0xD38, 0},
    {"PSVECScale", 0xD5C, 0},
    {"PSVECNormalize", 0xD78, 0},
    {"PSVECSquareMag", 0xDBC, 0},
    {"PSVECMag", 0xDD4, 0},
    {"PSVECDotProduct", 0xE18, 0},
    {"PSVECCrossProduct", 0xE38, 0},
    {"PSVECSquareDistance", 0x1020, 0},
    {"PSVECDistance", 0x1048, 0},
    {"PSMTXReorder", 0x16C4, 0},
    {"PSMTXROMultVecArray", 0x1710, 3},
};

static const char* const s_classes[] = {"game-like", "wide", "small integers and zeros",
                                        "singular", "subnormal edge", "infinities and NaNs"};

static u64 s_seed = 0x9E3779B97F4A7C15ull;
static u32 rnd(void)
{
    s_seed ^= s_seed << 13;
    s_seed ^= s_seed >> 7;
    s_seed ^= s_seed << 17;
    return (u32)(s_seed >> 16);
}

static u32 bits_of(f32 v)
{
    u32 b;
    memcpy(&b, &v, 4);
    return b;
}

static u32 value(int kind)
{
    const u32 sign = rnd() & 0x80000000u;
    const u32 fraction = rnd() & 0x007FFFFFu;
    switch (kind) {
    case 1: return sign | ((70u + rnd() % 116u) << 23) | fraction;  // 2^-57 .. 2^58
    case 2: return rnd() % 3 ? bits_of((f32)((int)(rnd() % 9) - 4)) : sign;
    case 4:
        if (rnd() % 4 == 0)
            return sign | ((rnd() % 4u) << 23) | (rnd() % 2 ? fraction : 0x7FFFFFu - rnd() % 3u);
        return sign | ((50u + rnd() % 30u) << 23) | fraction;
    case 5:
        if (rnd() % 8 == 0)
            return sign | 0x7F800000u | (rnd() % 2 ? fraction : 0u);
        if (rnd() % 4 == 0)
            return sign | ((190u + rnd() % 65u) << 23) | fraction;
        return bits_of((f32)((int)(rnd() % 2000001) - 1000000) / 1000.0f);
    default: return bits_of((f32)((int)(rnd() % 2000001) - 1000000) / 1000.0f);
    }
}

static CPUState s_cpu;
static u8* s_ram;
static const StaticRecompModuleDesc* s_module;
static SetFastDispatch s_set;
static u8 s_states[65536];
static const u32* s_hits;
static bool s_patched;
static SetPatchedChunk s_set_patched;
static DispatchPatched s_dispatch_patched;
static CPUState s_first[2];  // when control first came back

// Stands for a patched version of a chunk: the module's own code for it.
static void original_chunk(CPUState* cpu)
{
    s_set(NULL, 0, NULL, 0);
    s_module->dispatch(cpu, cpu->pc);
    const u32 stop = RETURN;
    s_set(s_states, s_module->num_chunk_ranges, &stop, 1);
}

static void run(CPUState* cpu, bool fast)
{
    const u32 stop = RETURN;
    SET_ENV("GP7_NO_FAST_MATH", fast ? "0" : "1");
    s_set(s_states, s_module->num_chunk_ranges, &stop, 1);
    if (s_patched)
        s_set_patched(cpu, 0, original_chunk);
    for (int i = 0; cpu->pc != RETURN && !cpu->exception && i < 1000; ++i) {
        if (s_patched)
            s_dispatch_patched(cpu, cpu->pc, original_chunk);
        else
            s_module->dispatch(cpu, cpu->pc);
        if (i == 0)
            s_first[fast] = *cpu;
    }
}

int main(int argc, char** argv)
{
    if (argc < 2)
        return 2;
    const int iterations = argc > 2 ? atoi(argv[2]) : 4000;
#if defined(_WIN32)
    HMODULE lib = LoadLibraryA(argv[1]);
    if (!lib) {
        printf("can't load %s\n", argv[1]);
        return 2;
    }
    GetModule get = (GetModule)(void*)GetProcAddress(lib, "staticrecomp_get_module");
    s_set = (SetFastDispatch)(void*)GetProcAddress(lib, "ppc_set_fast_dispatch");
#else
    void* lib = dlopen(argv[1], RTLD_NOW);
    if (!lib)
        return 2;
    GetModule get = (GetModule)dlsym(lib, "staticrecomp_get_module");
    s_set = (SetFastDispatch)dlsym(lib, "ppc_set_fast_dispatch");
#endif
#if defined(_WIN32)
    s_hits = (const u32*)(void*)GetProcAddress(lib, "g_fast_math_hits");
#else
    s_hits = (const u32*)dlsym(lib, "g_fast_math_hits");
#endif
    if (!s_hits)
        printf("module built without -DMODULE_FAST_MATH_COUNT: no shares\n");
#if defined(_WIN32)
    s_set_patched = (SetPatchedChunk)(void*)GetProcAddress(lib, "ppc_set_patched_chunk");
    s_dispatch_patched = (DispatchPatched)(void*)GetProcAddress(lib, "ppc_dispatch_patched");
#else
    s_set_patched = (SetPatchedChunk)dlsym(lib, "ppc_set_patched_chunk");
    s_dispatch_patched = (DispatchPatched)dlsym(lib, "ppc_dispatch_patched");
#endif
    s_patched = argc > 3 && strcmp(argv[3], "patched") == 0;
    s_module = get();
    memset(s_states, 1, sizeof(s_states));
    u32 library = 0x800A6DF0u, r2 = 0x802FBDC0u, unit = 0x802F26A8u;
    if (strcmp(s_module->game_id, "GP7P01") == 0) {
        library = 0x800ABD3Cu;
        r2 -= 8u;  // the constants are 8 further from r2, whose value doesn't matter
        unit = 0x80315468u;
    } else if (strcmp(s_module->game_id, "GP7J01") == 0) {
        library = 0x800A737Cu;
        r2 -= 8u;
        unit = 0x802F34A8u;
    } else if (strcmp(s_module->game_id, "GP7E01") != 0) {
        printf("not for %s\n", s_module->game_id);
        return 2;
    }

    s_ram = calloc(1, GC_MAIN_RAM_SIZE);
    if (s_patched) {  // the functions are checked against the real code
        FILE* dol = argc > 4 ? fopen(argv[4], "rb") : NULL;
        u8 head[0xD8];
        if (!dol || fread(head, 1, sizeof(head), dol) != sizeof(head)) {
            printf("\"patched\" needs main.dol as the fourth argument\n");
            return 2;
        }
        for (int i = 0; i < 7; ++i) {
            const u32 size = read_be32(head + 0x90 + 4 * i);
            fseek(dol, (long)read_be32(head + 4 * i), SEEK_SET);
            if (size && fread(s_ram + (read_be32(head + 0x48 + 4 * i) - 0x80000000u), 1, size, dol) != size)
                return 2;
        }
        fclose(dol);
    }
    // The constants the functions read
    const u32 k = r2 - (strcmp(s_module->game_id, "GP7E01") == 0 ? 0x7148u : 0x7140u);
    write_be32(s_ram + k + 0x04u - 0x80000000u, bits_of(0.0f));
    write_be32(s_ram + k - 0x80000000u, bits_of(1.0f));
    write_be32(s_ram + k + 0x34u - 0x80000000u, bits_of(0.5f));
    write_be32(s_ram + k + 0x38u - 0x80000000u, bits_of(3.0f));
    write_be32(s_ram + unit + 4u - 0x80000000u, bits_of(1.0f));
    u8* window = s_ram + (BASE - 0x80000000u);
    static u8 before[WINDOW], slow[WINDOW];

    int failures = 0;
    const u32 csr = _mm_getcsr();
    for (size_t f = 0; f < sizeof(s_functions) / sizeof(s_functions[0]); ++f) {
        const Function* fn = &s_functions[f];
        printf("%-20s", fn->name);
        for (int kind = 0; kind < 6; ++kind) {
            int native = 0, bad = 0;
            for (int n = 0; n < iterations; ++n) {
                for (u32 i = 0; i < 0x1000u; i += 4)
                    write_be32(window + i, value(kind));
                memset(window + 0x1000, 0xA5, WINDOW - 0x1000);
                // r3, r4, r5: separate, the same, or overlapping by a part
                const u32 slot[3] = {BASE, BASE + 0x400u, BASE + 0x800u};
                u32 p[3] = {slot[0], slot[1], slot[2]};
                switch (rnd() % 8) {
                case 0: p[2] = p[0]; break;
                case 1: p[2] = p[1]; break;
                case 2: p[1] = p[0]; break;
                case 3: p[1] = p[2] = p[0]; break;
                case 4: p[2] = p[rnd() % 2] + 4u * (rnd() % 13u); break;
                case 5: p[1] = p[0] + 4u * (rnd() % 13u); break;
                }
                if (rnd() % 16 == 0)
                    p[rnd() % 3] |= 0x40000000u;
                if (kind == 3) {  // a row that is a multiple of another, or zero
                    const u32 factor = rnd() % 3;
                    for (u32 i = 0; i < 4; ++i) {
                        const u32 v = bits_of((f32)((int)(rnd() % 65) - 32));
                        f32 x;
                        memcpy(&x, &v, 4);
                        u8* m = s_ram + (p[0] & 0x01FFFFFFu);
                        write_be32(m + 4 * i, v);
                        write_be32(m + 32 + 4 * i, bits_of(x * (f32)factor));
                    }
                    if (rnd() % 4 == 0)
                        memset(s_ram + (p[0] & 0x01FFFFFFu), 0, 48);
                }

                CPUState* cpu = &s_cpu;
                memset(cpu, 0, sizeof(*cpu));
                cpu->ram = s_ram;
                cpu->ram_size = GC_MAIN_RAM_SIZE;
                cpu->msr = PPC_MSR_FP;
                cpu->hid2 = PPC_HID2_LSQE | PPC_HID2_PSE;
                for (u32 i = 0; i < 32; ++i) {
                    cpu->gpr[i] = rnd();
                    cpu->fpr[i] = (f64)rnd() + 0.25;
                    cpu->ps1[i] = (f64)rnd() + 0.25;
                }
                for (u32 i = 1; i <= 3; ++i) {
                    f32 x;
                    const u32 v = value(kind == 3 ? 2 : kind);
                    memcpy(&x, &v, 4);
                    cpu->fpr[i] = cpu->ps1[i] = rnd() % 32 ? (f64)x : (f64)x * 1.000000001;
                }
                cpu->gpr[1] = STACK;
                cpu->gpr[2] = r2;
                cpu->gpr[3] = p[0];
                cpu->gpr[4] = p[1];
                cpu->gpr[5] = p[2];
                if (fn->array)
                    cpu->gpr[6] = (u32)fn->array + rnd() % (rnd() % 4 ? 14u : 70u);
                cpu->pc = library + fn->offset;
                cpu->lr = RETURN;
                cpu->cr = rnd();
                cpu->downcount = rnd() % 4 ? 0 : -(s64)(rnd() % 400);
                cpu->cycle_budget = rnd() % 8 ? -20000 : cpu->downcount - 1 - (s64)(rnd() % 60);
                // Both modes of FPSCR[NI], with and without the host's matching mode
                const u32 mode = rnd() % 4;
                cpu->fpscr = (mode & 1u) ? 4u : 0u;
                const u32 host = (0x1F80u | ((mode & 2u) ? 0x8040u : 0u));

                CPUState a = *cpu, b = *cpu;
                memcpy(before, window, WINDOW);
                _mm_setcsr(host);
                run(&a, false);
                memcpy(slow, window, WINDOW);
                memcpy(window, before, WINDOW);
                const u32 hits = s_hits ? *s_hits : 0;
                run(&b, true);
                _mm_setcsr(csr);

                const bool ran = s_hits ? *s_hits != hits : false;
                native += ran;

                const char* what = NULL;
                if (a.pc != RETURN || b.pc != RETURN)
                    what = "no return";
                else if (memcmp(slow, window, WINDOW) != 0)
                    what = "memory";
                else if (a.downcount != b.downcount)
                    what = "cycles";
                else if (memcmp(a.gpr, b.gpr, sizeof(a.gpr)) != 0)
                    what = "integer registers";
                else if (memcmp(a.fpr, b.fpr, sizeof(a.fpr)) != 0 ||
                         memcmp(a.ps1, b.ps1, sizeof(a.ps1)) != 0)
                    what = "float registers";
                else if (a.fpscr != b.fpscr)
                    what = "FPSCR";
                else if (memcmp(&a, &b, sizeof(a)) != 0)
                    what = "other registers";
                else if (memcmp(&s_first[0], &s_first[1], sizeof(a)) != 0)
                    what = "states at the first return to the host";
                if (what && strstr(what, "float")) {
                    for (int i = 0; i < 32 && bad == 0; ++i)
                        if (memcmp(&a.fpr[i], &b.fpr[i], 8) || memcmp(&a.ps1[i], &b.ps1[i], 8))
                            printf("\n  f%d (%g, %g) should be (%g, %g)", i, b.fpr[i], b.ps1[i],
                                   a.fpr[i], a.ps1[i]);
                }
                if (what && bad++ == 0)
                    printf("\n  %s, #%d: %s differ (r3 %08X r4 %08X r5 %08X n %u mode %u, native %d)\n",
                           s_classes[kind], n, what, cpu->gpr[3], cpu->gpr[4], cpu->gpr[5],
                           cpu->gpr[6], mode, ran);
            }
            failures += bad;
            printf(" %3d%%", native * 100 / iterations);
        }
        printf("\n");
    }
    printf("columns: share run natively for %s, %s, %s, %s, %s, %s inputs\n", s_classes[0],
           s_classes[1], s_classes[2], s_classes[3], s_classes[4], s_classes[5]);
    printf("%d iterations per cell, %d mismatches\n", iterations, failures);
    return failures ? 1 : 0;
}
