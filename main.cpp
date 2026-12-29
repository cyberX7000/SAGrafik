// Lem AML: info mod + hook eglSwapBuffers. ABI mengikuti mod/amlmod.h & mod/iaml.h milik RusJJ.
#include "gfx.h"
#include <dlfcn.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
 
// android/log.h bukan bagian dari header bionic
extern "C" int __android_log_write(int prio, const char* tag, const char* text);
#define ANDROID_LOG_INFO  4
#define ANDROID_LOG_ERROR 6

#define EXPORT extern "C" __attribute__((visibility("default")))

struct ModInfo { char guid[48], name[48], version[24], author[48]; unsigned short major, minor, revision, build; };
static ModInfo g_info = { "id.sagrafik.mod", "SAGrafik", "0.1", "Claude", 0, 1, 0, 0 };
EXPORT ModInfo* __GetModInfo() { return &g_info; }

// 16 fungsi virtual pertama IAML, urutan WAJIB sama dengan iaml.h
class IAML {
public:
    virtual const char* GetCurrentGame();
    virtual const char* GetConfigPath();
    virtual bool        HasMod(const char*);
    virtual bool        HasModOfVersion(const char*, const char*);
    virtual uintptr_t   GetLib(const char*);
    virtual uintptr_t   GetSym(void*, const char*);
    virtual bool        Hook(void* target, void* replacement, void** original);
    virtual bool        HookPLT(void*, void*, void**);
    virtual int         Unprot(uintptr_t, size_t);
    virtual void        Write(uintptr_t, uintptr_t, size_t);
    virtual void        Read(uintptr_t, uintptr_t, size_t);
    virtual int         PlaceNOP(uintptr_t, size_t);
    virtual int         PlaceJMP(uintptr_t, uintptr_t);
    virtual int         PlaceRET(uintptr_t);
    virtual const char* GetDataPath();
    virtual const char* GetAndroidDataPath();
};

static char g_dir[384], g_ini[448], g_logPath[448], g_dump[448];
static Settings g_set;

void Log(const char* fmt, ...) {
    char msg[768];
    va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof msg, fmt, ap); va_end(ap);
    __android_log_write(ANDROID_LOG_INFO, "SAGrafik", msg);
    if (g_logPath[0]) { FILE* f = fopen(g_logPath, "a"); if (f) { fprintf(f, "%s\n", msg); fclose(f); } }
}

static EGLBoolean (*o_swap)(EGLDisplay, EGLSurface);
static EGLBoolean hk_swap(EGLDisplay dpy, EGLSurface surf) {
    // Hanya satu thread render yang diproses. Thread lain (UI/iklan/video) dilewatkan apa adanya;
    // kalau pemilik diam selama 300 swap (thread game dibuat ulang), kepemilikan pindah.
    static pthread_t owner; static bool hasOwner = false; static unsigned idle = 0;
    pthread_t self = pthread_self();
    if (!hasOwner || pthread_equal(self, owner)) idle = 0;
    else if (++idle < 300) return o_swap(dpy, surf);
    owner = self; hasOwner = true;
    static unsigned frame = 0;
    if (++frame % 300 == 0) LoadSettings(g_ini, g_set);
    if (frame == 1) Log("hook aktif, frame pertama");
    if (g_set.dumpShader && frame % 600 == 0) GfxDumpShaders(g_dump);
    GfxFrame(dpy, surf, g_set);
    return o_swap(dpy, surf);
}

EXPORT void OnModLoad() {
    void* lib = dlopen("libAML.so", RTLD_NOW);
    auto getInterface = lib ? (void* (*)(const char*))dlsym(lib, "GetInterface") : nullptr;
    IAML* aml = getInterface ? (IAML*)getInterface("AMLInterface") : nullptr;
    if (!aml) { __android_log_write(ANDROID_LOG_ERROR, "SAGrafik", "AML tidak ditemukan"); return; }

    const char* base = aml->GetAndroidDataPath();   // .../Android/data/<paket>/files/
    if (base && base[0]) {
        snprintf(g_dir, sizeof g_dir, "%s%sSAGrafik", base, base[strlen(base) - 1] == '/' ? "" : "/");
        mkdir(g_dir, 0777);
        snprintf(g_ini, sizeof g_ini, "%s/sagrafik.ini", g_dir);
        snprintf(g_logPath, sizeof g_logPath, "%s/sagrafik.log", g_dir);
        snprintf(g_dump, sizeof g_dump, "%s/shaders_dump.txt", g_dir);
        remove(g_logPath);
        if (!LoadSettings(g_ini, g_set)) WriteDefaultSettings(g_ini);
    }
    Log("SAGrafik 0.1 dimuat");

    void* egl = dlopen("libEGL.so", RTLD_NOW);
    void* swap = egl ? dlsym(egl, "eglSwapBuffers") : nullptr;
    if (!swap || !aml->Hook(swap, (void*)hk_swap, (void**)&o_swap)) Log("GAGAL memasang hook eglSwapBuffers");
    else Log("hook eglSwapBuffers terpasang");
}
