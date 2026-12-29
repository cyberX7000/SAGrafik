#include "gfx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float clampf(float v, float a, float b) { return !(v >= a) ? a : (v > b ? b : v); }

void WriteDefaultSettings(const char* path) {
    FILE* f = fopen(path, "w");
    if (!f) return;
    fputs("; SAGrafik - simpan file ini, perubahan terbaca otomatis dalam beberapa detik\n"
          "Aktif=1\n\n"
          "; bloom selektif\nBloom=1\nBloomIntensitas=1.35\n"
          "; makin tinggi = makin sedikit yang bersinar (0.50 - 0.95)\nBloomAmbang=0.76\nBloomSebaran=0.72\n\n"
          "; penajaman (RCAS)\nSharpen=1\nSharpenKekuatan=0.88\n\n"
          "; 1 = layar dibelah: kiri asli, kanan pakai efek\nBanding=0\n\n"
          "; area HUD yang tidak boleh terkena bloom maupun sharpening: kiri,atas,kanan,bawah (pecahan layar)\n"
          "LindungiHUD=1\nHudKanan=0.70,0.00,1.00,0.30\nHudRadar=0.00,0.00,0.20,0.32\n\n"
          "; simpan shader asli game ke shaders_dump.txt (bahan untuk tahap air/lighting)\n"
          "DumpShader=1\n", f);
    fclose(f);
}

bool LoadSettings(const char* path, Settings& out) {
    FILE* f = fopen(path, "r");
    if (!f) return false;
    Settings s;
    char line[160];
    while (fgets(line, sizeof line, f)) {
        if (line[0] == ';' || line[0] == '#') continue;
        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char* k = line; const char* v = eq + 1;
        float x = (float)atof(v);
        if      (!strcmp(k, "Aktif")) s.aktif = atoi(v);
        else if (!strcmp(k, "Bloom")) s.bloom = atoi(v);
        else if (!strcmp(k, "BloomIntensitas")) s.bloomIntensitas = clampf(x, 0.0f, 2.0f);
        else if (!strcmp(k, "BloomAmbang")) s.bloomAmbang = clampf(x, 0.2f, 0.99f);
        else if (!strcmp(k, "BloomSebaran")) s.bloomSebaran = clampf(x, 0.0f, 1.0f);
        else if (!strcmp(k, "Sharpen")) s.sharpen = atoi(v);
        else if (!strcmp(k, "SharpenKekuatan")) s.sharpenKekuatan = clampf(x, 0.0f, 1.0f);
        else if (!strcmp(k, "Banding")) s.banding = atoi(v);
        else if (!strcmp(k, "LindungiHUD")) s.lindungiHud = atoi(v);
        else if (!strcmp(k, "DumpShader")) s.dumpShader = atoi(v);
        else if (!strcmp(k, "HudKanan") || !strcmp(k, "HudRadar")) {
            Rect4 r;
            if (sscanf(v, "%f,%f,%f,%f", &r.x0, &r.y0, &r.x1, &r.y1) == 4) (k[3] == 'K' ? s.hudKanan : s.hudRadar) = r;
        }
    }
    fclose(f);
    out = s;
    return true;
}
