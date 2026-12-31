/* Camera distance mod for LEGO Star Wars: The Skywalker Saga (Steam build 11152800).
 *
 * Loads as dinput8.dll and passes everything on to the real one. It changes no game code
 * and no game files: it scales numbers in memory that the game reads for its camera.
 *   - a table of camera offsets, one pair per camera mode (true distance)
 *   - the field-of-view value of each camera mode
 * Holding the right stick in also hides the D-pad from the game, so it can adjust the camera.
 * Built on the findings in AScriver's LEGOStarWarsTSS_CameraDistance.ct.
 * If the game is any other version, or a value is not what we expect, it does nothing. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <xinput.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>

#define GAME_STAMP   0x641b2456u
#define RVA_TABLE    0x5d3de00u   /* vec4[mode][2] */
#define RVA_READY    0x5d3d914u   /* byte: 1 once the game has filled the table */
#define TABLE_VECS   76
#define FIRST_VEC    14           /* mode 7: earlier modes are close over-the-shoulder views */
#define VEHICLE_VEC  32           /* mode 16 and up: vehicles and mounts */

static const struct { DWORD rva; float want; } FOVS[] = {
    {0x531c950, .75f}, {0x531c960, .85f}, {0x531c998, .85f}, {0x531cad8, .85f}, {0x531cbb0, .85f},
    {0x531cc30, .85f}, {0x531cc50, .85f}, {0x531cc70, .85f}, {0x531cc94, .85f}, {0x531ccac, .85f},
    {0x531cccc, .85f}, {0x531cce8, .85f},
};
#define NFOV (sizeof FOVS / sizeof *FOVS)

static BYTE *base;
static char ini[MAX_PATH], logfile[MAX_PATH];
static float orig[TABLE_VECS][4];
static float dist = 1.35f, fov = 1.0f;
static int on = 1, vehicles = 1, pad = 1;

static void say(const char *f, ...) {
    FILE *h = fopen(logfile, "a"); va_list a;
    if (!h) return;
    va_start(a, f); vfprintf(h, f, a); va_end(a); fputc('\n', h); fclose(h);
}
static float clampf(float v, float lo, float hi) { return !(v >= lo) ? lo : v > hi ? hi : v; }
static float readf(const char *k, float d) {
    char b[32], t[32]; snprintf(t, sizeof t, "%.2f", d);
    GetPrivateProfileStringA("Camera", k, t, b, sizeof b, ini); return (float)atof(b);
}
static void writef(const char *k, float v) {
    char b[32]; snprintf(b, sizeof b, "%g", roundf(v * 100) / 100); WritePrivateProfileStringA("Camera", k, b, ini);
}
static void save(void) { writef("Distance", dist); writef("Fov", fov); writef("Enabled", (float)on); }

static void apply(void) {
    float d = on ? dist : 1.f, f = on ? fov : 1.f;
    float (*t)[4] = (float (*)[4])(base + RVA_TABLE);
    for (int i = FIRST_VEC; i < TABLE_VECS; i++) {
        float s = (i >= VEHICLE_VEC && !vehicles) ? 1.f : d;
        if (!(orig[i][2] > .3f)) continue;              /* z is how far back the camera sits */
        for (int c = 0; c < 3; c++) t[i][c] = orig[i][c] * s;
    }
    for (unsigned i = 0; i < NFOV; i++) *(float *)(base + FOVS[i].rva) = FOVS[i].want * f;
}

static int focused(void) {
    DWORD p = 0; GetWindowThreadProcessId(GetForegroundWindow(), &p); return p == GetCurrentProcessId();
}
static int down(int k) { return (GetAsyncKeyState(k) & 0x8000) != 0; }

/* The game's own controller reads come through here, so that holding the right stick in can turn
 * the D-pad into camera buttons without also opening the game's D-pad menus. */
typedef DWORD (WINAPI *XGet)(DWORD, XINPUT_STATE *);
static XGet real_get, real_get_ex;
static volatile LONG pad_dir[4];
static DWORD filter(DWORD user, XINPUT_STATE *s, DWORD result) {
    int d = 0;
    if (result == ERROR_SUCCESS && s && (s->Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB)) {
        WORD b = s->Gamepad.wButtons;
        d = !!(b & XINPUT_GAMEPAD_DPAD_DOWN) - !!(b & XINPUT_GAMEPAD_DPAD_UP);
        s->Gamepad.wButtons &= ~(XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN);
    }
    if (user < 4) pad_dir[user] = d;
    return result;
}
static DWORD WINAPI my_get(DWORD u, XINPUT_STATE *s) { return filter(u, s, real_get(u, s)); }
static DWORD WINAPI my_get_ex(DWORD u, XINPUT_STATE *s) { return filter(u, s, real_get_ex(u, s)); }

static int hook_pad(void) {
    HMODULE x = GetModuleHandleA("xinput1_3.dll"); int n = 0;
    if (!x) return 0;
    real_get = (XGet)(void *)GetProcAddress(x, "XInputGetState");
    real_get_ex = (XGet)(void *)GetProcAddress(x, (const char *)100);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    DWORD rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (void *)(base + rva); rva && d->Name; d++) {
        if (lstrcmpiA((char *)base + d->Name, "xinput1_3.dll")) continue;
        for (void **t = (void **)(base + d->FirstThunk); *t; t++) {
            void *to = *t == (void *)real_get ? (void *)my_get : real_get_ex && *t == (void *)real_get_ex ? (void *)my_get_ex : NULL;
            DWORD old;
            if (to && VirtualProtect(t, sizeof *t, PAGE_READWRITE, &old)) { *t = to; VirtualProtect(t, sizeof *t, old, &old); n++; }
        }
    }
    return n;
}

static DWORD WINAPI run(void *unused) {
    (void)unused;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != GAME_STAMP) { say("Different game version: mod is off."); return 0; }
    for (unsigned i = 0; i < NFOV; i++)
        if (fabsf(*(float *)(base + FOVS[i].rva) - FOVS[i].want) > .001f) { say("Unexpected value %u: mod is off.", i); return 0; }
    while (!*(volatile BYTE *)(base + RVA_READY)) Sleep(100);
    Sleep(100);
    memcpy(orig, base + RVA_TABLE, sizeof orig);
    int usable = 0;
    for (int i = 0; i < TABLE_VECS; i++) {
        say("mode %2d.%d  %7.3f %7.3f %7.3f", i / 2, i & 1, orig[i][0], orig[i][1], orig[i][2]);
        for (int c = 0; c < 3; c++) if (!(fabsf(orig[i][c]) < 50.f)) { say("Odd camera table: mod is off."); return 0; }
        usable += i >= FIRST_VEC && orig[i][2] > .3f;
    }
    if (!usable) { say("Empty camera table: mod is off."); return 0; }
    apply();
    say("Active. distance %.2f, fov %.2f, enabled %d, %d camera entries", dist, fov, on, usable);

    if (pad) say("Controller shortcut: %s", hook_pad() ? "on" : "not available");
    int held_home = 0, dirty = 0; DWORD next = 0, changed = 0;
    for (;;) {
        Sleep(30);
        DWORD now = GetTickCount();
        if (dirty && now - changed > 1000) { save(); dirty = 0; }
        if (!focused()) continue;
        int wide = down(VK_INSERT) - down(VK_DELETE), home = down(VK_HOME);
        int dir = wide ? wide : down(VK_PRIOR) - down(VK_NEXT);
        for (int i = 0; i < 4 && !dir; i++) dir = (int)pad_dir[i];
        if (home && !held_home) { on = !on; apply(); dirty = 1; changed = now; }
        held_home = home;
        if (dir && (int)(now - next) >= 0) {
            float *v = wide ? &fov : &dist; float s = dir > 0 ? .05f : -.05f;
            *v = wide ? clampf(*v + s, .7f, 1.6f) : clampf(*v + s, .5f, 4.f);
            on = 1; apply(); next = now + 90; dirty = 1; changed = now;
        }
    }
}

/* --- pass-through to the real dinput8 --- */
static FARPROC real(const char *n) {
    static HMODULE h;
    if (!h) { char p[MAX_PATH]; UINT l = GetSystemDirectoryA(p, sizeof p - 16); strcpy(p + l, "\\dinput8.dll"); h = LoadLibraryA(p); }
    return h ? GetProcAddress(h, n) : NULL;
}
HRESULT WINAPI DirectInput8Create(HINSTANCE i, DWORD v, const void *r, void **o, void *u) {
    HRESULT (WINAPI *f)(HINSTANCE, DWORD, const void *, void **, void *) = (void *)real("DirectInput8Create");
    return f ? f(i, v, r, o, u) : E_FAIL;
}
HRESULT WINAPI DllCanUnloadNow(void) { return S_FALSE; }
HRESULT WINAPI DllGetClassObject(REFCLSID a, REFIID b, void **c) {
    HRESULT (WINAPI *f)(REFCLSID, REFIID, void **) = (void *)real("DllGetClassObject"); return f ? f(a, b, c) : E_FAIL;
}
HRESULT WINAPI DllRegisterServer(void) { return S_OK; }
HRESULT WINAPI DllUnregisterServer(void) { return S_OK; }
const void *WINAPI GetdfDIJoystick(void) {
    const void *(WINAPI *f)(void) = (void *)real("GetdfDIJoystick"); return f ? f() : NULL;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, void *r) {
    (void)r;
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(h);
    base = (BYTE *)GetModuleHandleA(NULL);
    GetModuleFileNameA(h, ini, sizeof ini - 16);
    char *s = strrchr(ini, '\\'); s = s ? s + 1 : ini; *s = 0;
    strcpy(logfile, ini); strcat(logfile, "LegoCamera.log"); strcat(ini, "LegoCamera.ini"); remove(logfile);
    dist = clampf(readf("Distance", 1.35f), .5f, 4.f); fov = clampf(readf("Fov", 1.f), .7f, 1.6f);
    on = readf("Enabled", 1) != 0; vehicles = readf("Vehicles", 1) != 0; pad = readf("Controller", 1) != 0;
    HANDLE t = CreateThread(NULL, 0, run, NULL, 0, NULL); if (t) CloseHandle(t);
    return TRUE;
}
