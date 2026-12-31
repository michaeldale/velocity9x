/*
 * GLWRAP: does a textured draw get its own wrap setting? 192 quads a frame
 * through OpenGL, each with texture coordinates 0 to 2 on a texture of four
 * coloured quarters. The pixel at (1.25, 1.25) is red where the texture
 * repeats and white where it clamps, black where nothing was drawn. Each case
 * orders the two kinds differently. Writes C:\V9XDIAG\GLWRAP.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <GL/gl.h>
#define CELL 32
#define COLS 16
#define ROWS 12
#define FRAMES 12
#define SIDE 64
#define OBJECTS 64
typedef void (APIENTRY *UNIT_FN)(GLenum);
typedef void (APIENTRY *COORD_FN)(GLenum, GLfloat, GLfloat);
static HANDLE g_out;
static GLubyte g_texels[SIDE * SIDE * 3];
static GLubyte g_white[4 * 4 * 3];
static GLubyte g_screen[COLS * CELL * ROWS * CELL * 3];
static GLuint g_tex[OBJECTS], g_light;
static UNIT_FN g_unit;
static COORD_FN g_coord;
static HDC g_dc;
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); }

static void quarters(int side)
{
    int x, y, i = 0;
    for (y = 0; y < side; ++y) for (x = 0; x < side; ++x) {
        int right = x * 2 >= side, top = y * 2 >= side;
        g_texels[i++] = (GLubyte)(right == top ? 255 : 0);            /* red, white */
        g_texels[i++] = (GLubyte)(right ? 255 : 0);                   /* green, white */
        g_texels[i++] = (GLubyte)(top ? 255 : 0);                     /* blue, white */
    }
}

static void wrap(GLint mode)
{
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, mode);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, mode);
}

/* Objects 0..: even repeat, odd clamp; levels for a mip filter if asked. */
static void make(int mips)
{
    int i, side, level;
    for (i = 0; i < OBJECTS; ++i) {
        glBindTexture(GL_TEXTURE_2D, g_tex[i]);
        for (side = SIDE, level = 0; side >= 1; side /= 2, ++level) {
            quarters(side);
            glTexImage2D(GL_TEXTURE_2D, level, 3, side, side, 0, GL_RGB, GL_UNSIGNED_BYTE, g_texels);
            if (!mips) break;
        }
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mips ? GL_LINEAR : GL_NEAREST);
        wrap((i & 1) ? GL_CLAMP : GL_REPEAT);
    }
}

static void corner(int two, float u, float v, int x, int y)
{
    if (two) {
        g_coord(0x84C0, u, v);
        g_coord(0x84C1, u * 0.5f, v * 0.5f);
    } else glTexCoord2f(u, v);
    glVertex2i(x, y);
}

static void quad(int n, int two)
{
    int x = (n % COLS) * CELL, y = (n / COLS) * CELL;
    glBegin(GL_QUADS);
    corner(two, 0.0f, 0.0f, x, y);
    corner(two, 2.0f, 0.0f, x + CELL, y);
    corner(two, 2.0f, 2.0f, x + CELL, y + CELL);
    corner(two, 0.0f, 2.0f, x, y + CELL);
    glEnd();
}

static void second(int on)
{
    g_unit(0x84C1);
    if (on) glEnable(GL_TEXTURE_2D); else glDisable(GL_TEXTURE_2D);
    g_unit(0x84C0);
}

/* 1 when quad n of this frame is to clamp. */
static int clamps(int kind, int frame, int n)
{
    switch (kind) {
    case 0: return 0;
    case 1: return 1;
    case 2: case 3: case 4: case 6: case 7: return n & 1;
    case 5: return n >= COLS * ROWS / 2;
    case 8: return frame & 1;
    }
    return 0;
}

static void run(int kind, const char *name)
{
    char line[200];
    int frame, n, wrong_r = 0, wrong_c = 0, none = 0, other = 0, bad_frames = 0, repeats = 0, clamped = 0;
    make(kind == 4 || kind == 7);
    for (frame = 0; frame < FRAMES; ++frame) {
        int bad = 0;
        glClear(GL_COLOR_BUFFER_BIT);
        for (n = 0; n < COLS * ROWS; ++n) {
            int c = clamps(kind, frame, n), two = 0, object;
            if (kind == 3) object = 0;
            else if (kind == 4 || kind == 7) object = ((n * 7) & (OBJECTS - 2)) | c;
            else object = c;
            glBindTexture(GL_TEXTURE_2D, g_tex[object]);
            if (kind == 3) wrap(c ? GL_CLAMP : GL_REPEAT);
            if ((kind == 6 || kind == 7) && !c) { two = 1; second(1); }
            quad(n, two);
            if (two) second(0);
        }
        glFinish();
        glReadPixels(0, 0, COLS * CELL, ROWS * CELL, GL_RGB, GL_UNSIGNED_BYTE, g_screen);
        for (n = 0; n < COLS * ROWS; ++n) {
            int c = clamps(kind, frame, n);
            int x = (n % COLS) * CELL + 20, y = (n / COLS) * CELL + 20;
            GLubyte *p = g_screen + (y * COLS * CELL + x) * 3;
            int red = p[0] > 200 && p[1] < 60 && p[2] < 60;
            int white = p[0] > 200 && p[1] > 200 && p[2] > 200;
            if (c) ++clamped; else ++repeats;
            if (c ? white : red) continue;
            ++bad;
            if (red) ++wrong_c; else if (white) ++wrong_r;
            else if (p[0] < 60 && p[1] < 60 && p[2] < 60) ++none; else ++other;
        }
        if (bad) ++bad_frames;
        SwapBuffers(g_dc);
    }
    wsprintfA(line, "%-44s clamped that should repeat %d of %d | repeats that should clamp %d of %d | not drawn %d, other %d | frames with a fault %d of %d",
              name, wrong_r, repeats, wrong_c, clamped, none, other, bad_frames, FRAMES);
    put(line);
}

void __stdcall GlWrapMain(void)
{
    PIXELFORMATDESCRIPTOR pfd = {sizeof(PIXELFORMATDESCRIPTOR), 1};
    WNDCLASSA wc;
    HWND w;
    HGLRC rc;
    MSG m;
    char line[200];
    int i;
    char *z = (char *)&wc;
    g_out = CreateFileA("C:\\V9XDIAG\\GLWRAP.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    for (i = 0; i < (int)sizeof(wc); ++i) z[i] = 0;
    wc.style = CS_OWNDC; wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(0); wc.lpszClassName = "glwrap";
    RegisterClassA(&wc);
    w = CreateWindowExA(WS_EX_TOPMOST, "glwrap", "GLWRAP", WS_POPUP | WS_VISIBLE, 40, 40, COLS * CELL, ROWS * CELL, 0, 0, wc.hInstance, 0);
    g_dc = GetDC(w);
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.cColorBits = 24; pfd.cDepthBits = 24;
    SetPixelFormat(g_dc, ChoosePixelFormat(g_dc, &pfd), &pfd);
    rc = wglCreateContext(g_dc);
    if (!rc || !wglMakeCurrent(g_dc, rc)) { put("no OpenGL context"); put("RESULT NONE"); ExitProcess(2); }
    wsprintfA(line, "%s | %s | %s", glGetString(GL_VENDOR), glGetString(GL_RENDERER), glGetString(GL_VERSION)); put(line);
    g_unit = (UNIT_FN)wglGetProcAddress("glActiveTextureARB");
    g_coord = (COORD_FN)wglGetProcAddress("glMultiTexCoord2fARB");
    while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&m);
    glViewport(0, 0, COLS * CELL, ROWS * CELL);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, COLS * CELL, 0, ROWS * CELL, -1, 1);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glPixelStorei(GL_PACK_ALIGNMENT, 1); glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glClearColor(0, 0, 0, 1); glColor3f(1, 1, 1); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glGenTextures(OBJECTS, g_tex); glGenTextures(1, &g_light);
    if (g_unit && g_coord) {
        for (i = 0; i < (int)sizeof(g_white); ++i) g_white[i] = 255;
        g_unit(0x84C1); glBindTexture(GL_TEXTURE_2D, g_light);
        glTexImage2D(GL_TEXTURE_2D, 0, 3, 4, 4, 0, GL_RGB, GL_UNSIGNED_BYTE, g_white);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        wrap(GL_CLAMP); glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE); g_unit(0x84C0);
    }
    run(0, "all repeat");
    run(1, "all clamp");
    run(2, "one repeats, one clamps, two textures");
    run(3, "one repeats, one clamps, one texture");
    run(4, "one repeats, one clamps, 64 textures, mips");
    run(5, "half the frame repeats, then half clamps");
    if (g_unit && g_coord) {
        run(6, "wall with light map, then a clamped draw");
        run(7, "the same, 64 textures, mips");
    } else put("no second texture unit");
    run(8, "one frame repeats, the next clamps");
    wsprintfA(line, "glGetError %d", (int)glGetError()); put(line);
    put("RESULT DONE");
    wglMakeCurrent(0, 0); wglDeleteContext(rc);
    CloseHandle(g_out); ExitProcess(0);
}
