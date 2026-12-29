#pragma once
#include <EGL/egl.h>
#include <GLES2/gl2.h>

struct Rect4 { float x0, y0, x1, y1; };   // pecahan layar, asal di kiri-ATAS

struct Settings {
    int   aktif = 1, bloom = 1, sharpen = 1, lindungiHud = 1, banding = 0, dumpShader = 1;
    float bloomIntensitas = 1.35f, bloomAmbang = 0.76f, bloomSebaran = 0.72f;
    float sharpenKekuatan = 0.88f;
    Rect4 hudKanan = {0.70f, 0.00f, 1.00f, 0.30f};
    Rect4 hudRadar = {0.00f, 0.00f, 0.20f, 0.32f};
};

void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

bool LoadSettings(const char* path, Settings& s);
void WriteDefaultSettings(const char* path);

void GfxFrame(EGLDisplay dpy, EGLSurface surf, const Settings& s);  // panggil sebelum eglSwapBuffers
void GfxDumpShaders(const char* path);                              // sumber shader milik game
extern bool g_forceNoVAO;                                           // hanya untuk tes
extern bool g_gfxFailed;
