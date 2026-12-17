#include "k_csdk.h"
#ifdef SDL // (the handwriting of the simulators: not on the calculators, HP Prime G1)
#include "k_hw.h"
#endif
#include <string.h>
// implementation of the minimal C SDK for KhiCAS
extern const unsigned char VGA_Ascii_5x8[];
extern const unsigned char VGA_Ascii_6x12[];
extern const unsigned char orp_Ascii_6x12[];
extern const unsigned char VGA_Ascii_8x16[];
extern const unsigned char VGA_Ascii_7x14[];

int sdk_ctrl_c=0;

double loopsleep(int ms){
  double n=ms*(3000),j=0.0;
  for (double i=0;i<n;++i){
    j+=i;
  }
  return j;
}

int (*khicas_shutdown)()=0;

short shutdown_state=0;
short exam_mode=0,nspire_exam_mode=0;
unsigned exam_start=0; // RTC start
int exam_duration=0;
// <0: indicative duration, ==0 time displayed during exam, >0 end exam_mode after
const int exam_bg1=0x4321,exam_bg2=0x1234;
int exam_bg(){
  return exam_mode?(exam_duration>0?exam_bg1:exam_bg2):0x50719;
}

void SetQuitHandler( void (*f)(void)){ (void) f;}
/*
  ******************
  *      SDL       *
  ******************
*/
#ifdef SDL
#include <time.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <signal.h>

void crash_handler(int sig) {
  printf("signal recu: %d\n", sig);
  FILE *f = fopen("/tmp/lastsig.log", "a");
  if (f) { fprintf(f, "signal recu: %d\n", sig); fclose(f); }
  // Quitte la SDL proprement pour rendre le terminal et le framebuffer
  SDL_Quit();
  
  // Optionnel : démasquer le curseur / restaurer kbd_mode via system
  system("kbd_mode -a 2>/dev/null; reset");
  
  // Réémission du signal par défaut pour laisser le core dump/statut de crash se faire
  signal(sig, SIG_DFL);
  raise(sig);
}

void setup_crash_signals(void) {
  signal(SIGSEGV, crash_handler);
  signal(SIGABRT, crash_handler);
  signal(SIGTERM, crash_handler);
  signal(SIGINT,  crash_handler);
#ifdef SIGHUP // (not on Windows: MinGW, ucrt64)
  signal(SIGHUP,  crash_handler);
#endif
}

int prime_statusarea=18;
#ifndef TARGET_ARM
int sdk_lcd_height=VIR_LCD_PIX_H; // LCD_HEIGHT_PX: 240, more when the virtual keyboard is hidden
int sdk_lcd_width=VIR_LCD_PIX_W; // LCD_WIDTH_PX: 320 or more (sdk_set_width, --width)
#endif
int sdl_pushed=false;
SDL_Surface* screen=0;
SDL_Surface* buffer=0;
unsigned * fb_screen=0;
int sdl_scale = 1;
#include <string.h> // sdk_args
#include <stdlib.h>
int sdk_hires_text=1; // the native window: the text drawn at its resolution (0: --pixel)
static int sdl_scale_wanted=0; // sdk_set_scale, the option --scale of sdk_args (native window)
void sdk_set_scale(int s){
  if (s>=1 && s<=8) sdl_scale_wanted=s;
}
static int lcd_h_wanted=0; // the height of the screen (sdk_set_height, --height)
void sdk_set_height(int h){
  if (h>=216 && h<=4096) lcd_h_wanted=h;
}
void sdk_set_width(int w){
#ifndef TARGET_ARM
  if (w>=VIR_LCD_PIX_W && w<=4096) sdk_lcd_width=w;
#else
  (void)w;
#endif
}
// the options of the SDK in the command line: -s N, --scale N or --scale=N, the size of a pixel of
// the calculator in pixels of the native window (default 2, Windows: 1); -w N, --width N, --width=N: the width
// of the screen (320 or more); -h N, --height N, --height=N: the height of the screen with the
// keyboard shown (216 or more); the native app's defaults: -w 680 -h 310
void sdk_args(int argc,char ** argv){
#if !defined __EMSCRIPTEN__ && !defined TARGET_ARM
  sdk_set_width(680); // (the native app: a PC's window, as -w 680 -h 310)
  sdk_set_height(310);
#endif
  for (int i=1;i<argc;++i){
    const char * a=argv[i];
    if (!strncmp(a,"--scale=",8))
      sdk_set_scale(atoi(a+8));
    else if ((!strcmp(a,"-s") || !strcmp(a,"--scale")) && i+1<argc)
      sdk_set_scale(atoi(argv[++i]));
    else if (!strncmp(a,"--width=",8))
      sdk_set_width(atoi(a+8));
    else if ((!strcmp(a,"-w") || !strcmp(a,"--width")) && i+1<argc)
      sdk_set_width(atoi(argv[++i]));
    else if (!strncmp(a,"--height=",9))
      sdk_set_height(atoi(a+9));
    else if ((!strcmp(a,"-h") || !strcmp(a,"--height")) && i+1<argc)
      sdk_set_height(atoi(argv[++i]));
    else if (!strcmp(a,"--pixel")) // the text as the calculator's pixels, enlarged
      sdk_hires_text=0;
  }
}
SDL_Cursor *sdl_cursor=0;
#ifdef SDL2
#ifdef TARGET_ARM
#error "SDL2: host and Emscripten only (the HP Prime G2 uses SDL 1.2)"
#endif
// SDL2: a window, its renderer and a texture of the size of buffer (the 320x240 screen and the
// virtual keyboard), scaled to the window by the renderer
static SDL_Window * sdl2_window=0;
static SDL_Renderer * sdl2_renderer=0;
static SDL_Texture * sdl2_texture=0;
static void sdl2_hires(void); // (HIRES_TEXT: screen, larger than buffer, made from it)
#ifndef __EMSCRIPTEN__
static int sdl2_resize(int W,int H); // the window resized (a window manager): the screen made again
#endif
static void sdl2_present(){
  if (!sdl2_texture || !buffer) return;
  if (screen && screen!=buffer){ // the screen enlarged, its text drawn at that resolution
    sdl2_hires();
    SDL_UpdateTexture(sdl2_texture,NULL,screen->pixels,screen->pitch);
  }
  else
    SDL_UpdateTexture(sdl2_texture,NULL,buffer->pixels,buffer->pitch);
  SDL_RenderClear(sdl2_renderer);
  SDL_RenderCopy(sdl2_renderer,sdl2_texture,NULL,NULL);
  SDL_RenderPresent(sdl2_renderer);
}
#define SDL_GetVideoSurface() (buffer)
#define SDL_EnableKeyRepeat(delay,interval) ((void)0) // SDL2 repeats the keys itself
#endif


#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

// the calculator's screen (LCD_WIDTH_PX x LCD_HEIGHT_PX, the pixels of buffer, those os_get_pixel
// reads) as a PNG; (a blit to a 24 bit surface made a shifted, striped picture in the browser: 4
// bytes read 3 at a time)
int save_screen_png(SDL_Surface *buffer, const char *filename) {
  if (!buffer) return -1;
  if (!buffer->pixels || buffer->format->BytesPerPixel!=4){ // (another depth: a blit to 24 bits)
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
    SDL_Surface *rgb = SDL_CreateRGBSurface(SDL_SWSURFACE, LCD_WIDTH_PX, LCD_HEIGHT_PX, 24, 0xff0000, 0x00ff00, 0x0000ff, 0);
#else
    SDL_Surface *rgb = SDL_CreateRGBSurface(SDL_SWSURFACE, LCD_WIDTH_PX, LCD_HEIGHT_PX, 24, 0x0000ff, 0x00ff00, 0xff0000, 0);
#endif
    if (!rgb) return -1;
    SDL_Rect src_rect = { 0, 0, LCD_WIDTH_PX, LCD_HEIGHT_PX };
    SDL_BlitSurface(buffer, &src_rect, rgb, NULL);
    int ok = stbi_write_png(filename, LCD_WIDTH_PX, LCD_HEIGHT_PX, 3, rgb->pixels, rgb->pitch);
    SDL_FreeSurface(rgb);
    return ok ? 0 : -1;
  }
  int w=LCD_WIDTH_PX,h=LCD_HEIGHT_PX;
  if (w>buffer->w) w=buffer->w;
  if (h>buffer->h) h=buffer->h;
  unsigned char *rgb=(unsigned char *)malloc(3*w*h);
  if (!rgb) return -1;
  const uint32_t *pixels=(const uint32_t *)buffer->pixels;
  const int stride=buffer->pitch/4;
  unsigned char *o=rgb;
  for (int y=0;y<h;++y){
    for (int x=0;x<w;++x){
      Uint8 r8,g8,b8; // (the surface's format: in the browser, red in the low byte)
      SDL_GetRGB(pixels[y*stride+x],buffer->format,&r8,&g8,&b8);
      *o++=r8;
      *o++=g8;
      *o++=b8;
    }
  }
  int ok = stbi_write_png(filename, w, h, 3, rgb, 3*w);
  free(rgb);
  return ok ? 0 : -1;
}


void set_pixel_nock(unsigned x,unsigned y,int c){
  //  printf("MUSTLOCK=%d\n", SDL_MUSTLOCK(buffer));
  fb_screen[x + y * LCD_WIDTH_PX] = c; // the frame buffer: LCD_WIDTH_PX pixels per row
}

#if defined SDL && !defined TARGET_ARM
static void hires_note(int x0,int y0,char ch,int fg,int bg,int fs); // (HIRES_TEXT, below)
#endif
// same without checking boundaries
void putchar_nock(int x0, int y0, char ch, int fg, int bg, int fontSize) {
  int font_w;
  int font_h;
  const unsigned char *pCh;
  int x=0, y=0;
  if ((ch < ' ') || (ch > '~' + 1)) {
    return;
  } 
  switch (fontSize) {
  case 8:
    font_w = 5;
    font_h = 8;
    pCh = VGA_Ascii_5x8 + (ch - ' ') * font_h;
    break;
  case 12:
    font_w = 6;
    font_h = 12;
    pCh = orp_Ascii_6x12 + (ch - ' ') * font_h;
    break;
  case 16:
    font_w = 8;
    font_h = 16;
    pCh = VGA_Ascii_8x16 + (ch - ' ') * font_h;
    break;
  case 14:
    font_w = 7;
    font_h = 14;
    pCh = VGA_Ascii_7x14 + (ch - ' ') * font_h;
    break;
  default:
    return;
  }
  while (y<font_h) {
    while (x<font_w) {
      set_pixel_nock(x0+x,y0+y, ((*pCh << x) & 0x80U)?fg:bg);
      x++;
    }
    x = 0;
    y++;
    pCh++;
  }
#if defined SDL && !defined TARGET_ARM
  hires_note(x0,y0,ch,fg,bg,fontSize); // (the keyboard's legends too)
#endif
}

int c_rgb565to888(int fg);

int offset_draw_string(int offset_x,int offset_y,int x0, int y0, const char *s, int fg, int bg, int fontSize) {
  fg = c_rgb565to888(fg);
  bg = c_rgb565to888(bg);
  x0 += offset_x;
  y0 += offset_y;
  int font_w=8;
  int font_h=16;
  //int len = strlen(s);
  int x = 0, y = 0;
  if (fontSize <= 16) {
    switch (fontSize) {
    case 8:
      font_w = 5;
      break;
    case 12:
      font_w = 6;
      break;
    case 14:
      font_w = 7;
      break;
    case 16:
      font_w = 8;
      break;
    default:
      font_w = 8;
      break;
    }
    font_h = fontSize;
    fb_screen = buffer->pixels; 
    while (*s) {
      putchar_nock((x0) + x, (y0) + y, *s, fg, bg, fontSize);
      s++;
      x += font_w;
    }
    return x0+x;
  }    
}

// Virtual keyboard
#pragma GCC diagnostic ignored "-Wmissing-field-initializers" // vkey.code is only used by VK_DIRECT keys
#if !defined __APPLE__ // def __EMSCRIPTEN__
int compact_keyboard=0;
#else
int compact_keyboard=1;
#endif
int png_y_offset=135;

/* Dimensions de la partie haute */
#define W_STD 44
#define H_STD 28
#define H_SM  20

static const vkey g2_keypad_top[] = {
    /* --- Gauche Col 1 (2 touches) --- */
    /* x,   y,  w,  h, keycode,     main,   shift,   alpha, bg */
    {   6,   1, W_STD, H_SM, VK_DIRECT,     "Apps",  "Info",  "",    SDK_BLACK, {KEY_CTRL_APPS,0,0} }, // was SDLK_LALT (=ALPHA)
    {   6,  33, W_STD, H_SM, SDLK_LMETA,    "Home",  "Mode",  "",    SDK_BLACK },

    /* --- Gauche Col 2 (3 touches) --- */
    {  54,   1, W_STD, H_SM,  SDLK_F1,     "Symb",  "Setup", "",    SDK_BLACK },
    {  54,  22, W_STD, H_SM,  SDLK_F2,     "Plot",  "Setup", "",    SDK_BLACK },
    {  54,  43, W_STD, H_SM,  SDLK_F3,     "Num",   "Setup", "",    SDK_BLACK },

    /* --- Centre : Pavé Directionnel (D-Pad) --- */
    { 138,   1,  W_STD,   H_SM,    SDLK_UP,     "^",     "",      "",    SDK_BLACK }, // y: 1 à 20
    { 112,  22,  W_STD,   H_SM,    SDLK_LEFT,   "<",     "",      "",    SDK_BLACK }, // y: 22 à 41
    { 164,  22,  W_STD,   H_SM,    SDLK_RIGHT,  ">",     "",      "",    SDK_BLACK }, // y: 22 à 41
    { 138,  43,  W_STD,   H_SM,    SDLK_DOWN,   "v",     "",      "",    SDK_BLACK }, // y: 43 à 62
    
    /* --- Droite Col 3 (3 touches) --- */
    { 222,   1, W_STD, H_SM,  9,            "Help",  "User",  "",    SDK_BLACK },
    { 222,  22, W_STD, H_SM,  SDLK_F5,     "View",  "Copy",  "",    SDK_BLACK },
    { 222,  43, W_STD, H_SM,  SDLK_MENU,   "Menu",  "Paste", "",    SDK_BLACK },

    /* --- Droite Col 4 (2 touches) --- */
    { 270,   1, W_STD, H_SM, SDLK_ESCAPE, "Esc",   "Clear", "",    SDK_BLACK },
    { 270,  33, W_STD, H_SM, VK_DIRECT,  "CAS",   "Settings","",  SDK_BLACK, {KEY_CTRL_CAS,KEY_CTRL_F11,0} } // was SDLK_LCTRL (=ALPHA on SDL 1.2)
};

#define W1 46   /* Touche standard 6-colonnes */
#define W2 48   /* Touche pavé numérique élargi */
#define W_ENT 98/* Touche Enter double largeur */
#define H_BOT 20/* Hauteur des touches du bas */

static const vkey g2_keypad_bottom[] = {
    /* ================= RANGÉE 1 (y=64) ================= */
    /* x,   y,  w,  h, keycode,        main,      shift,    alpha, bg */
    {   4, 64, W1, H_BOT, SDLK_a,        "Var",     "char",   "A",   SDK_WHITE },
    {  56, 64, W1, H_BOT, SDLK_b,        "Tool",    "mem",    "B",   SDK_WHITE },
    { 108, 64, W1, H_BOT, SDLK_c,        "Eqw",     "unit",   "C",   SDK_WHITE },
    { 160, 64, W1, H_BOT, SDLK_d,        "x,t",     "def",    "D",   SDK_WHITE },
    { 212, 64, W1, H_BOT, SDLK_e,        "ab/c",    "'\"",    "E",   SDK_WHITE },
    { 264, 64, W1, H_BOT, SDLK_BACKSPACE,"<--",     "Del",    "",    SDK_WHITE },

    /* ================= RANGÉE 2 (y=85) ================= */
    {   4, 85, W1, H_BOT, SDLK_f,        "x^y",     "^(1/",   "F",   SDK_WHITE },
    {  56, 85, W1, H_BOT, SDLK_g,        "sin",     "asin",   "G",   SDK_WHITE },
    { 108, 85, W1, H_BOT, SDLK_h,        "cos",     "acos",   "H",   SDK_WHITE },
    { 160, 85, W1, H_BOT, SDLK_i,        "tan",     "atan",   "I",   SDK_WHITE },
    { 212, 85, W1, H_BOT, SDLK_j,        "ln",      "exp",    "J",   SDK_WHITE },
    { 264, 85, W1, H_BOT, SDLK_k,        "log",     "10^x",   "K",   SDK_WHITE },

    /* ================= RANGÉE 3 (y=106) ================= */
    {   4,106, W1, H_BOT, SDLK_l,        "x^2",     "sqrt",   "L",   SDK_WHITE },
    {  56,106, W1, H_BOT, SDLK_m,        "(",       "|",      "M",   SDK_WHITE },
    { 108,106, W1, H_BOT, SDLK_n,        ")",       "'",      "N",   SDK_WHITE },
    { 160,106, W1, H_BOT, SDLK_o,        ",",       "Eval",   "O",   SDK_WHITE },
    { 212,106, W_ENT, H_BOT,SDLK_RETURN, "Enter",   "approx", "",    SDK_WHITE },

    /* ================= RANGÉE 4 (y=127) ================= */
    {   4,127, W1, H_BOT, SDLK_p,        "EEX",     "Sto",    "P",   SDK_WHITE },
    {  56,127, W2, H_BOT, SDLK_q,        "7",       "List",   "Q",   SDK_WHITE },
    { 108,127, W2, H_BOT, SDLK_r,        "8",       "{}",     "R",   SDK_WHITE },
    { 160,127, W2, H_BOT, SDLK_s,        "9",       "!",      "S",   SDK_WHITE },
    { 212,127, W1, H_BOT, SDLK_t,        "/",       "inv",    "T",   SDK_WHITE },

    /* ================= RANGÉE 5 (y=148) ================= */
    {   4,148, W1, H_BOT, SDLK_LALT,     "ALPHA",   "",       "",    SDK_WHITE },
    {  56,148, W2, H_BOT, SDLK_u,        "4",       "Mtrx",   "U",   SDK_WHITE },
    { 108,148, W2, H_BOT, SDLK_v,        "5",       "[]",     "V",   SDK_WHITE },
    { 160,148, W2, H_BOT, SDLK_w,        "6",       "<",      "W",   SDK_WHITE },
    { 212,148, W1, H_BOT, SDLK_x,        "*",       ">",      "X",   SDK_WHITE },

    /* ================= RANGÉE 6 (y=169) ================= */
    {   4,169, W1, H_BOT, SDLK_LSHIFT,   "Shift",   "",       "",    SDK_WHITE },
    {  56,169, W2, H_BOT, SDLK_y,        "1",       "Prog",   "Y",   SDK_WHITE },
    { 108,169, W2, H_BOT, SDLK_z,        "2",       "i",      "Z",   SDK_WHITE },
    { 160,169, W2, H_BOT, SDLK_3,        "3",       "pi",     "#",   SDK_WHITE },
    { 212,169, W1, H_BOT, SDLK_MINUS,    "-",       "Base",   ":",   SDK_WHITE },

    /* ================= RANGÉE 7 (y=190) ================= */
    {   4,190, W1, H_BOT, SDLK_ESCAPE,   "On",      "Off",    "",    SDK_WHITE },
    {  56,190, W2, H_BOT, SDLK_0,        "0",       "Notes",  "\"\"",SDK_WHITE },
    { 108,190, W2, H_BOT, SDLK_PERIOD,   ".",       "=",      "",    SDK_WHITE },
    { 160,190, W2, H_BOT, SDLK_SPACE,    "Space",   "_",      "",    SDK_WHITE },
    { 212,190, W1, H_BOT, SDLK_PLUS,     "+",       "Ans",    ";",   SDK_WHITE }
};

/* Dimensions de la partie haute (Mode Portrait - hauteur * 1.5) */
#define W_STD_PORTRAIT 44
#define H_STD_PORTRAIT 42   /* 28 * 1.5 */
#define H_SM_PORTRAIT  30   /* 20 * 1.5 */

static const vkey portrait_g2_keypad_top[] = {
    /* --- Gauche Col 1 (2 touches) --- */
    /* x,    y,  w,  h, keycode,     main,   shift,   alpha, bg */
    {   6,   6, W_STD_PORTRAIT, H_SM_PORTRAIT, VK_DIRECT,     "Apps",  "Info",  "",    SDK_BLACK, {KEY_CTRL_APPS,0,0} },
    {   6,  55, W_STD_PORTRAIT, H_SM_PORTRAIT, SDLK_LMETA,    "Home",  "Mode",  "",    SDK_BLACK }, /* y: 6 + 30 + 19 (espacement ajusté) */

    /* --- Gauche Col 2 (3 touches plus petites) --- */
    {  54,   6, W_STD_PORTRAIT, H_SM_PORTRAIT, SDLK_F1,       "Symb",  "Setup", "",    SDK_BLACK },
    {  54,  37, W_STD_PORTRAIT, H_SM_PORTRAIT, SDLK_F2,       "Plot",  "Setup", "",    SDK_BLACK }, /* 6 + 30 + 1 */
    {  54,  68, W_STD_PORTRAIT, H_SM_PORTRAIT, SDLK_F3,       "Num",   "Setup", "",    SDK_BLACK }, /* 37 + 30 + 1 */

    /* --- Centre : Pavé Directionnel (D-Pad) --- */
    { 138,   6, W_STD_PORTRAIT, H_SM_PORTRAIT, SDLK_UP,       "^",     "",      "",    SDK_BLACK },
    { 112,  37, W_STD_PORTRAIT, H_SM_PORTRAIT, SDLK_LEFT,     "<",     "",      "",    SDK_BLACK },
    { 164,  37, W_STD_PORTRAIT, H_SM_PORTRAIT, SDLK_RIGHT,    ">",     "",      "",    SDK_BLACK },
    { 138,  68, W_STD_PORTRAIT, H_SM_PORTRAIT, SDLK_DOWN,     "v",     "",      "",    SDK_BLACK },
    
    /* --- Droite Col 3 (3 touches plus petites) --- */
    { 222,   6, W_STD_PORTRAIT, H_SM_PORTRAIT, 9,             "Help",  "User",  "",    SDK_BLACK },
    { 222,  37, W_STD_PORTRAIT, H_SM_PORTRAIT, SDLK_F5,       "View",  "Copy",  "",    SDK_BLACK },
    { 222,  68, W_STD_PORTRAIT, H_SM_PORTRAIT, SDLK_MENU,     "Menu",  "Paste", "",    SDK_BLACK },

    /* --- Droite Col 4 (2 touches) --- */
    { 270,   6, W_STD_PORTRAIT, H_SM_PORTRAIT, SDLK_ESCAPE,   "Esc",   "Clear", "",    SDK_BLACK },
    { 270,  55, W_STD_PORTRAIT, H_SM_PORTRAIT, VK_DIRECT,    "CAS",   "Settings","",  SDK_BLACK, {KEY_CTRL_CAS,KEY_CTRL_F11,0} }
};

#define W1_PORTRAIT    46    /* Touche standard 6-colonnes */
#define W2_PORTRAIT    48    /* Touche pavé numérique élargi */
#define W_ENT_PORTRAIT 98    /* Touche Enter double largeur */
#define H_BOT_PORTRAIT 30    /* 20 * 1.5 */

static const vkey portrait_g2_keypad_bottom[] = {
    /* ================= RANGÉE 1 (y=101) ================= */
    /* x,    y,  w,  h, keycode,        main,      shift,    alpha, bg */
    {   4, 101, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_a,        "Var",     "char",   "A",   SDK_WHITE }, /* 68 + 30 + 3 */
    {  56, 101, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_b,        "Tool",    "mem",    "B",   SDK_WHITE },
    { 108, 101, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_c,        "Eqw",     "unit",   "C",   SDK_WHITE },
    { 160, 101, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_d,        "x,t",     "def",    "D",   SDK_WHITE },
    { 212, 101, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_e,        "ab/c",    "'\"",    "E",   SDK_WHITE },
    { 264, 101, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_BACKSPACE,"<--",     "Del",    "",    SDK_WHITE },

    /* ================= RANGÉE 2 (y=132) ================= */
    {   4, 132, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_f,        "x^y",     "^(1/",   "F",   SDK_WHITE }, /* 101 + 30 + 1 */
    {  56, 132, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_g,        "sin",     "asin",   "G",   SDK_WHITE },
    { 108, 132, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_h,        "cos",     "acos",   "H",   SDK_WHITE },
    { 160, 132, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_i,        "tan",     "atan",   "I",   SDK_WHITE },
    { 212, 132, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_j,        "ln",      "exp",    "J",   SDK_WHITE },
    { 264, 132, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_k,        "log",     "10^x",   "K",   SDK_WHITE },

    /* ================= RANGÉE 3 (y=163) ================= */
    {   4, 163, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_l,        "x^2",     "sqrt",   "L",   SDK_WHITE }, /* 132 + 30 + 1 */
    {  56, 163, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_m,        "(",       "|",      "M",   SDK_WHITE },
    { 108, 163, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_n,        ")",       "'",      "N",   SDK_WHITE },
    { 160, 163, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_o,        ",",       "Eval",   "O",   SDK_WHITE },
    { 212, 163, W_ENT_PORTRAIT, H_BOT_PORTRAIT, SDLK_RETURN, "Enter",   "approx", "",    SDK_WHITE },

    /* ================= RANGÉE 4 (y=194) ================= */
    {   4, 194, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_p,        "EEX",     "Sto",    "P",   SDK_WHITE }, /* 163 + 30 + 1 */
    {  56, 194, W2_PORTRAIT, H_BOT_PORTRAIT, SDLK_q,        "7",       "List",   "Q",   SDK_WHITE },
    { 108, 194, W2_PORTRAIT, H_BOT_PORTRAIT, SDLK_r,        "8",       "{}",     "R",   SDK_WHITE },
    { 160, 194, W2_PORTRAIT, H_BOT_PORTRAIT, SDLK_s,        "9",       "!",      "S",   SDK_WHITE },
    { 212, 194, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_t,        "/",       "inv",    "T",   SDK_WHITE },

    /* ================= RANGÉE 5 (y=225) ================= */
    {   4, 225, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_LALT,     "ALPHA",   "",   "",    SDK_WHITE }, /* 194 + 30 + 1 */
    {  56, 225, W2_PORTRAIT, H_BOT_PORTRAIT, SDLK_u,        "4",       "Mtrx",   "U",   SDK_WHITE },
    { 108, 225, W2_PORTRAIT, H_BOT_PORTRAIT, SDLK_v,        "5",       "[]",     "V",   SDK_WHITE },
    { 160, 225, W2_PORTRAIT, H_BOT_PORTRAIT, SDLK_w,        "6",       "<",      "W",   SDK_WHITE },
    { 212, 225, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_x,        "*",       ">",      "X",   SDK_WHITE },

    /* ================= RANGÉE 6 (y=256) ================= */
    {   4, 256, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_LSHIFT,   "Shift",   "",       "",    SDK_WHITE }, /* 225 + 30 + 1 */
    {  56, 256, W2_PORTRAIT, H_BOT_PORTRAIT, SDLK_y,        "1",       "Prog",   "Y",   SDK_WHITE },
    { 108, 256, W2_PORTRAIT, H_BOT_PORTRAIT, SDLK_z,        "2",       "i",      "Z",   SDK_WHITE },
    { 160, 256, W2_PORTRAIT, H_BOT_PORTRAIT, SDLK_3,        "3",       "pi",     "#",   SDK_WHITE },
    { 212, 256, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_MINUS,    "-",       "Base",   ":",   SDK_WHITE },

    /* ================= RANGÉE 7 (y=287) ================= */
    {   4, 287, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_ESCAPE,   "On",      "Off",    "",    SDK_WHITE }, /* 256 + 30 + 1 */
    {  56, 287, W2_PORTRAIT, H_BOT_PORTRAIT, SDLK_0,        "0",       "Notes",  "\"",SDK_WHITE },
    { 108, 287, W2_PORTRAIT, H_BOT_PORTRAIT, SDLK_PERIOD,   ".",       "=",      "",    SDK_WHITE },
    { 160, 287, W2_PORTRAIT, H_BOT_PORTRAIT, SDLK_SPACE,    "Space",   "_",      "",    SDK_WHITE },
    { 212, 287, W1_PORTRAIT, H_BOT_PORTRAIT, SDLK_PLUS,     "+",       "Ans",    ";",   SDK_WHITE }
};
#define NUM_VKEYS_TOP (sizeof(g2_keypad_top) / sizeof(vkey))
#define NUM_VKEYS_BOTTOM (sizeof(g2_keypad_bottom) / sizeof(vkey))

/* ==========================================================
   Virtual keyboard layouts: HP Prime (above), Numworks, Casio Graph 90/fx-CG50, TI-83/84 CE
   Tables are in compact coordinates (keyboard area 320x212),
   portrait mode (keyboard area 320x320) multiplies y and h by 3/2.
   The right column x>=264, y>=127 is reserved for the SDK keys QR/Paste/Photo/Kbd.
   keycode==VK_DIRECT: getkey returns code[0] (normal), code[1] (shift), code[2] (alpha),
   0 means same as normal, lowercase letters are uppercase if shift+alpha is active.
   Other keycodes are SDL keycodes translated like the HP Prime keyboard (prime_translate).
   ========================================================== */
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
// the Photo key, labelled Import: a photo, an image, a PDF (of the device or of the site), a LaTeX
// file (the web app), an image or a PDF of a folder (the native app)
#define PHOTO_LABEL "Import"


// dark key/light key with direct codes, SDL key
#define DK(x,y,w,h,m,s,a,c0,c1,c2) { x,y,w,h,VK_DIRECT,m,s,a,SDK_BLACK,{c0,c1,c2} }
#define LK(x,y,w,h,m,s,a,c0,c1,c2) { x,y,w,h,VK_DIRECT,m,s,a,SDK_WHITE,{c0,c1,c2} }
#define SK(x,y,w,h,sdl,m,bg) { x,y,w,h,sdl,m,"","",bg,{0,0,0} }
// key with its own background color (RGB565, white text)
#define CK(x,y,w,h,m,s,a,c0,c1,c2,col) { x,y,w,h,VK_DIRECT,m,s,a,col,{c0,c1,c2} }
#define CASIO_BLUE 0x2AD6
#define TI_CREAM 0xFFBA // TI-83 Premium CE keys
#define TI_GREY 0xCE59 // TI-83 Premium CE numeric keys

// 6 columns (full width, y<127), 5 columns (x<262)
#define KC6(i) (4+52*(i))
#define KC5(i) (4+52*(i))
#define WK 46
#define HK 20

static const vkey numworks_keypad[] = {
  SK(48,2,40,18,SDLK_UP,"^",SDK_BLACK),
  SK(4,21,40,18,SDLK_LEFT,"<",SDK_BLACK),
  SK(92,21,40,18,SDLK_RIGHT,">",SDK_BLACK),
  SK(48,40,40,18,SDLK_DOWN,"v",SDK_BLACK),
  DK(140,4,48,18,"Home","","",KEY_CTRL_MENU,0,0),
  DK(140,40,48,18,"On","","",KEY_CTRL_NOP,0,0),
  DK(206,21,50,20,"OK","","",KEY_CTRL_OK,0,0),
  DK(262,21,50,20,"Back","","",KEY_CTRL_EXIT,0,0),
  /* x,y,w,h, main,shift,alpha, code normal,shift,alpha */
  SK(KC6(0),64,WK,HK,SDLK_LSHIFT,"shift",SDK_WHITE),
  SK(KC6(1),64,WK,HK,SDLK_LALT,"alpha",SDK_WHITE),
  LK(KC6(2),64,WK,HK,"x,n,t","cut",":",KEY_CTRL_XTT,KEY_CTRL_CUT,':'),
  LK(KC6(3),64,WK,HK,"var","copy",";",KEY_CTRL_VARS,KEY_CTRL_CLIP,';'),
  LK(KC6(4),64,WK,HK,"tools","paste","\"",KEY_CTRL_CATALOG,KEY_CTRL_PASTE,'"'),
  LK(KC6(5),64,WK,HK,"<--","clear","%",KEY_CTRL_DEL,KEY_CTRL_AC,'%'),

  LK(KC6(0),85,WK,HK,"e^x","[","A",KEY_CHAR_EXPN,'[','a'),
  LK(KC6(1),85,WK,HK,"ln","]","B",KEY_CHAR_LN,']','b'),
  LK(KC6(2),85,WK,HK,"log","{","C",KEY_CHAR_LOG,'{','c'),
  LK(KC6(3),85,WK,HK,"i","}","D",'i','}','d'),
  LK(KC6(4),85,WK,HK,",","_","E",',','_','e'),
  LK(KC6(5),85,WK,HK,"x^y","=>","F",KEY_CHAR_POW,KEY_CHAR_STORE,'f'), // (sto: => in KhiCAS)

  LK(KC6(0),106,WK,HK,"sin","asin","G",KEY_CHAR_SIN,KEY_CHAR_ASIN,'g'),
  LK(KC6(1),106,WK,HK,"cos","acos","H",KEY_CHAR_COS,KEY_CHAR_ACOS,'h'),
  LK(KC6(2),106,WK,HK,"tan","atan","I",KEY_CHAR_TAN,KEY_CHAR_ATAN,'i'),
  LK(KC6(3),106,WK,HK,"pi","=","J",KEY_CHAR_PI,'=','j'),
  LK(KC6(4),106,WK,HK,"sqrt","<","K",KEY_CHAR_ROOT,'<','k'),
  LK(KC6(5),106,WK,HK,"x^2",">","L",KEY_CHAR_SQUARE,'>','l'),

  LK(KC5(0),127,WK,HK,"7","","M",'7',KEY_CTRL_F7,'m'),
  LK(KC5(1),127,WK,HK,"8","","N",'8',KEY_CTRL_F8,'n'),
  LK(KC5(2),127,WK,HK,"9","","O",'9',KEY_CTRL_F9,'o'),
  LK(KC5(3),127,WK,HK,"(","","P",'(',KEY_CTRL_F13,'p'),
  LK(KC5(4),127,WK,HK,")","","Q",')',KEY_CTRL_F14,'q'),

  LK(KC5(0),148,WK,HK,"4","","R",'4',KEY_CTRL_F4,'r'), // shift: F4
  LK(KC5(1),148,WK,HK,"5","","S",'5',KEY_CTRL_F5,'s'), // shift: F5
  LK(KC5(2),148,WK,HK,"6","","T",'6',KEY_CTRL_F6,'t'), // shift: F6
  LK(KC5(3),148,WK,HK,"*","","U",'*',KEY_CTRL_INS,'u'),
  LK(KC5(4),148,WK,HK,"/","","V",'/','%','v'),

  LK(KC5(0),169,WK,HK,"1","","W",'1',KEY_CTRL_F1,'w'), // shift: F1
  LK(KC5(1),169,WK,HK,"2","","X",'2',KEY_CTRL_F2,'x'), // shift: F2
  LK(KC5(2),169,WK,HK,"3","","Y",'3',KEY_CTRL_F3,'y'), // shift: F3
  LK(KC5(3),169,WK,HK,"+","","Z",'+','\t','z'),
  LK(KC5(4),169,WK,HK,"-","","space",'-',KEY_CTRL_F16,' '),

  LK(KC5(0),190,WK,HK,"0","","?",'0',KEY_CTRL_F10,'?'),
  LK(KC5(1),190,WK,HK,".","","!",'.',KEY_CTRL_F11,'!'),
  LK(KC5(2),190,WK,HK,"x10^x","","",KEY_CHAR_EXP,KEY_CTRL_F20,0), // shift: F20 (KhiCAS: poly menu)
  LK(KC5(3),190,WK,HK,"Ans","","",KEY_CHAR_ANS,0,0),
  LK(KC5(4),190,WK,HK,"EXE","","",KEY_CTRL_EXE,KEY_CTRL_MENU,0), // shift-EXE: menu
};

#define HC 20 // Casio numeric block key height (as the others: 9 rows, a smaller keyboard)
static const vkey casio_keypad[] = {
  DK(KC6(0),1,WK,18,"F1","","",KEY_CTRL_F1,KEY_CTRL_F7,KEY_CTRL_F13),
  DK(KC6(1),1,WK,18,"F2","","",KEY_CTRL_F2,KEY_CTRL_F8,KEY_CTRL_F14),
  DK(KC6(2),1,WK,18,"F3","","",KEY_CTRL_F3,KEY_CTRL_F9,KEY_CTRL_F15),
  DK(KC6(3),1,WK,18,"F4","","",KEY_CTRL_F4,KEY_CTRL_F10,KEY_CTRL_F16),
  DK(KC6(4),1,WK,18,"F5","","",KEY_CTRL_F5,KEY_CTRL_F11,KEY_CTRL_F17),
  DK(KC6(5),1,WK,18,"F6","","",KEY_CTRL_F6,KEY_CTRL_F12,KEY_CTRL_F18),

  SK(KC6(0),22,WK,HK,SDLK_LSHIFT,"SHIFT",SDK_BLACK),
  DK(KC6(1),22,WK,HK,"OPTN","","",KEY_CTRL_F16,KEY_SHIFT_OPTN,0), // F16: color menu
  DK(KC6(2),22,WK,HK,"VARS","PRGM","",KEY_CTRL_VARS,KEY_CTRL_PRGM,0),
  DK(KC6(3),22,WK,HK,"MENU","SETUP","",KEY_CTRL_MENU,KEY_CTRL_SETUP,0),
  // the arrows: a cross, the arms adjacent (drawn and hit as 4 pentagons, see dpad_find)
  SK(238,22,46,11,SDLK_UP,"^",SDK_BLACK),
  SK(210,33,28,19,SDLK_LEFT,"<",SDK_BLACK),
  SK(284,33,28,19,SDLK_RIGHT,">",SDK_BLACK),
  SK(238,52,46,11,SDLK_DOWN,"v",SDK_BLACK),

  SK(KC6(0),43,WK,HK,SDLK_LALT,"ALPHA",SDK_BLACK),
  DK(KC6(1),43,WK,HK,"x^2","sqrt","r",KEY_CHAR_SQUARE,KEY_CHAR_ROOT,'r'),
  DK(KC6(2),43,WK,HK,"^","xrt","th",KEY_CHAR_POW,KEY_CHAR_POWROOT,KEY_CHAR_THETA),
  DK(KC6(3),43,WK,HK,"EXIT","QUIT","",KEY_CTRL_EXIT,KEY_CTRL_QUIT,0),

  DK(KC6(0),64,WK,HK,"XthT","t","A",KEY_CTRL_XTT,'t','a'),
  DK(KC6(1),64,WK,HK,"log","10^x","B",KEY_CHAR_LOG,KEY_CHAR_EXPN10,'b'),
  DK(KC6(2),64,WK,HK,"ln","e^x","C",KEY_CHAR_LN,KEY_CHAR_EXPN,'c'),
  DK(KC6(3),64,WK,HK,"sin","asin","D",KEY_CHAR_SIN,KEY_CHAR_ASIN,'d'),
  DK(KC6(4),64,WK,HK,"cos","acos","E",KEY_CHAR_COS,KEY_CHAR_ACOS,'e'),
  DK(KC6(5),64,WK,HK,"tan","atan","F",KEY_CHAR_TAN,KEY_CHAR_ATAN,'f'),

  DK(KC6(0),85,WK,HK,"./.","tab","G",KEY_EQW_TEMPLATE,'\t','g'), // expression editor, shift: tab
  DK(KC6(1),85,WK,HK,"apps","","H",KEY_CTRL_SD,0,'h'), // the Applications menu (as the hardware port)
  DK(KC6(2),85,WK,HK,"(","cbrt","I",'(',KEY_CHAR_CUBEROOT,'i'),
  DK(KC6(3),85,WK,HK,")","x^-1","J",')',KEY_CHAR_RECIP,'j'),
  DK(KC6(4),85,WK,HK,",",";","K",',',';','k'),
  DK(KC6(5),85,WK,HK,"=>",":=","L",KEY_CHAR_STORE,KEY_AFFECT,'l'), // (sto: => in KhiCAS)

  LK(KC5(0),106,WK,HC,"7","CAPT","M",'7',KEY_CTRL_CAPTURE,'m'),
  LK(KC5(1),106,WK,HC,"8","CLIP","N",'8',KEY_CTRL_CLIP,'n'),
  LK(KC5(2),106,WK,HC,"9","PASTE","O",'9',KEY_CTRL_PASTE,'o'),
  CK(KC5(3),106,WK,HC,"DEL","INS","UNDO",KEY_CTRL_DEL,KEY_CTRL_INS,KEY_CTRL_UNDO,CASIO_BLUE),
  CK(KC5(4),106,WK,HC,"AC/ON","","",KEY_CTRL_AC,0,0,CASIO_BLUE),

  LK(KC5(0),127,WK,HC,"4","CATLG","P",'4',KEY_CTRL_CATALOG,'p'),
  LK(KC5(1),127,WK,HC,"5","FRMT","Q",'5',KEY_CTRL_FORMAT,'q'),
  LK(KC5(2),127,WK,HC,"6","","R",'6',0,'r'),
  LK(KC5(3),127,WK,HC,"*","{","S",'*','{','s'),
  LK(KC5(4),127,WK,HC,"/","}","T",'/','}','t'),

  LK(KC5(0),148,WK,HC,"1","List","U",'1',KEY_CTRL_F13,'u'), // F13: list menu
  LK(KC5(1),148,WK,HC,"2","Mat","V",'2',KEY_CTRL_F7,'v'), // F7: matrix menu
  LK(KC5(2),148,WK,HC,"3","","W",'3',0,'w'),
  LK(KC5(3),148,WK,HC,"+","[","X",'+','[','x'),
  LK(KC5(4),148,WK,HC,"-","]","Y",'-',']','y'),

  LK(KC5(0),169,WK,HC,"0","i","Z",'0','i','z'),
  LK(KC5(1),169,WK,HC,".","=","space",'.','=',' '),
  LK(KC5(2),169,WK,HC,"x10^x","pi","\"",KEY_CHAR_EXP,KEY_CHAR_PI,'"'),
  LK(KC5(3),169,WK,HC,"(-)","Ans","",KEY_CHAR_PMINUS,KEY_CHAR_ANS,0),
  LK(KC5(4),169,WK,HC,"EXE","CR","",KEY_CTRL_EXE,'\n',0),
};

#define KC5T(i) (4+63*(i)) // TI F-keys row
static const vkey ti84_keypad[] = {
  LK(KC5T(0),1,58,HK,"y=","stplot","",KEY_CTRL_F1,KEY_CTRL_F7,0),
  LK(KC5T(1),1,58,HK,"window","tblset","",KEY_CTRL_F2,KEY_CTRL_F8,0),
  LK(KC5T(2),1,58,HK,"zoom","format","",KEY_CTRL_F3,KEY_CTRL_F9,0),
  LK(KC5T(3),1,58,HK,"trace","calc","",KEY_CTRL_F4,KEY_CTRL_F10,0),
  LK(KC5T(4),1,58,HK,"graph","table","",KEY_CTRL_F5,KEY_CTRL_F11,0),

  SK(KC5(0),22,WK,HK,SDLK_LSHIFT,"2nd",SDK_BLACK),
  DK(KC5(1),22,WK,HK,"mode","quit","",KEY_CTRL_SETUP,KEY_CTRL_QUIT,0),
  DK(KC5(2),22,WK,HK,"del","ins","",KEY_CTRL_DEL,KEY_CTRL_INS,0),
  SK(KC5(3),32,WK,HK,SDLK_LEFT,"<",SDK_WHITE), // the arrows: 3 columns, left, up and down, right
  SK(KC5(4),22,WK,HK,SDLK_UP,"^",SDK_WHITE),
  SK(KC5(4),43,WK,HK,SDLK_DOWN,"v",SDK_WHITE),
  SK(KC6(5),32,WK,HK,SDLK_RIGHT,">",SDK_WHITE),

  SK(KC5(0),43,WK,HK,SDLK_LALT,"alpha",SDK_BLACK),
  DK(KC5(1),43,WK,HK,"XTtn","link","",KEY_CTRL_XTT,0,0),
  DK(KC5(2),43,WK,HK,"stat","list","",KEY_CTRL_OPTN,KEY_CHAR_LIST,0),

  DK(KC5(0),64,WK,HK,"math","test","A",KEY_CTRL_CATALOG,'=','a'),
  DK(KC5(1),64,WK,HK,"apps","angle","B",KEY_CTRL_APPS,KEY_CHAR_ANGLE,'b'),
  DK(KC5(2),64,WK,HK,"prgm","draw","C",KEY_CTRL_PRGM,KEY_CTRL_PLOT,'c'),
  DK(KC5(3),64,WK,HK,"vars","distr","",KEY_CTRL_VARS,0,0),
  DK(KC5(4),64,WK,HK,"clear","","",KEY_CTRL_AC,0,0),

  DK(KC5(0),85,WK,HK,"x^-1","matrx","D",KEY_CHAR_RECIP,KEY_CHAR_MAT,'d'),
  DK(KC5(1),85,WK,HK,"sin","asin","E",KEY_CHAR_SIN,KEY_CHAR_ASIN,'e'),
  DK(KC5(2),85,WK,HK,"cos","acos","F",KEY_CHAR_COS,KEY_CHAR_ACOS,'f'),
  DK(KC5(3),85,WK,HK,"tan","atan","G",KEY_CHAR_TAN,KEY_CHAR_ATAN,'g'),
  DK(KC5(4),85,WK,HK,"^","pi","H",KEY_CHAR_POW,KEY_CHAR_PI,'h'),

  DK(KC5(0),106,WK,HK,"x^2","sqrt","I",KEY_CHAR_SQUARE,KEY_CHAR_ROOT,'i'),
  DK(KC5(1),106,WK,HK,",","EE","J",',',KEY_CHAR_EXP,'j'),
  DK(KC5(2),106,WK,HK,"(","{","K",'(','{','k'),
  DK(KC5(3),106,WK,HK,")","}","L",')','}','l'),
  LK(KC5(4),106,WK,HK,"/","e","M",'/','e','m'),

  DK(KC5(0),127,WK,HK,"log","10^x","N",KEY_CHAR_LOG,KEY_CHAR_EXPN10,'n'),
  LK(KC5(1),127,WK,HK,"7","u","O",'7','u','o'),
  LK(KC5(2),127,WK,HK,"8","v","P",'8','v','p'),
  LK(KC5(3),127,WK,HK,"9","w","Q",'9','w','q'),
  LK(KC5(4),127,WK,HK,"*","[","R",'*','[','r'),

  DK(KC5(0),148,WK,HK,"ln","e^x","S",KEY_CHAR_LN,KEY_CHAR_EXPN,'s'),
  LK(KC5(1),148,WK,HK,"4","L4","T",'4',0,'t'),
  LK(KC5(2),148,WK,HK,"5","L5","U",'5',0,'u'),
  LK(KC5(3),148,WK,HK,"6","L6","V",'6',0,'v'),
  LK(KC5(4),148,WK,HK,"-","]","W",'-',']','w'),

  DK(KC5(0),169,WK,HK,"sto->","rcl","X",KEY_CHAR_STORE,0,'x'),
  LK(KC5(1),169,WK,HK,"1","L1","Y",'1',0,'y'),
  LK(KC5(2),169,WK,HK,"2","L2","Z",'2',0,'z'),
  LK(KC5(3),169,WK,HK,"3","L3","th",'3',0,KEY_CHAR_THETA),
  LK(KC5(4),169,WK,HK,"+","mem","\"",'+',0,'"'),

  DK(KC5(0),190,WK,HK,"on","off","",KEY_CTRL_EXIT,0,0),
  LK(KC5(1),190,WK,HK,"0","ctlg","space",'0',KEY_CTRL_CATALOG,' '),
  LK(KC5(2),190,WK,HK,".","i",":",'.','i',':'),
  LK(KC5(3),190,WK,HK,"(-)","ans","?",KEY_CHAR_PMINUS,KEY_CHAR_ANS,'?'),
  LK(KC5(4),190,WK,HK,"enter","entry","",KEY_CTRL_EXE,0,0),
};

// TI-83 Premium CE (codes for the HP Prime build of KhiCAS: math=catalog, matr=matrix menu F7,
// trig/resol=catalog categories, frac=fraction template)
static const vkey ti83_keypad[] = {
  LK(KC5T(0),1,58,HK,"f(x)","gstats","",KEY_CTRL_F1,KEY_CTRL_F7,KEY_CTRL_F13),
  LK(KC5T(1),1,58,HK,"fenetre","deftab","",KEY_CTRL_F2,KEY_CTRL_F8,KEY_CTRL_F14),
  LK(KC5T(2),1,58,HK,"zoom","format","",KEY_CTRL_F3,KEY_CTRL_F9,KEY_CTRL_F15),
  LK(KC5T(3),1,58,HK,"trace","calculs","",KEY_CTRL_F4,KEY_CTRL_F10,KEY_CTRL_F16),
  LK(KC5T(4),1,58,HK,"graphe","table","",KEY_CTRL_F5,KEY_CTRL_F11,KEY_CTRL_F17),

  SK(KC5(0),22,WK,HK,SDLK_LSHIFT,"2nde",SDK_BLACK),
  CK(KC5(1),22,WK,HK,"mode","quitter","",KEY_CTRL_SETUP,0,0,TI_CREAM),
  CK(KC5(2),22,WK,HK,"suppr","inser","",KEY_CTRL_DEL,0,0,TI_CREAM),
  SK(KC5(3),32,WK,HK,SDLK_LEFT,"<",SDK_WHITE), // the arrows: 3 columns, left, up and down, right
  SK(KC5(4),22,WK,HK,SDLK_UP,"^",SDK_WHITE),
  SK(KC5(4),43,WK,HK,SDLK_DOWN,"v",SDK_WHITE),
  SK(KC6(5),32,WK,HK,SDLK_RIGHT,">",SDK_WHITE),

  SK(KC5(0),43,WK,HK,SDLK_LALT,"alpha",SDK_BLACK),
  CK(KC5(1),43,WK,HK,"XTtn","lien","",KEY_CTRL_XTT,0,0,TI_CREAM),
  CK(KC5(2),43,WK,HK,"stats","listes","",KEY_CTRL_OPTN,KEY_CHAR_LIST,0,TI_CREAM),

  CK(KC5(0),64,WK,HK,"math","tests","A",KEY_CTRL_CATALOG,0,'a',TI_CREAM),
  CK(KC5(1),64,WK,HK,"matr","angle","B",KEY_CTRL_F7,0,'b',TI_CREAM),
  CK(KC5(2),64,WK,HK,"prgm","dess","C",KEY_CTRL_PRGM,0,'c',TI_CREAM),
  CK(KC5(3),64,WK,HK,"var","distrib","",KEY_CTRL_VARS,0,0,TI_CREAM),
  CK(KC5(4),64,WK,HK,"annul","","",KEY_CTRL_EXIT,KEY_CTRL_AC,0,TI_CREAM),

  CK(KC5(0),85,WK,HK,"<>","","D",'\t',0,'d',TI_CREAM), // completion
  CK(KC5(1),85,WK,HK,"trig","pi","E",KEY_CTRL_TRIG,KEY_CHAR_PI,'e',TI_CREAM),
  CK(KC5(2),85,WK,HK,"resol","","F",KEY_CTRL_SOLVE,0,'f',TI_CREAM),
  CK(KC5(3),85,WK,HK,"frac","","G",KEY_EQW_TEMPLATE,0,'g',TI_CREAM),
  CK(KC5(4),85,WK,HK,"^","","H",KEY_CHAR_POW,0,'h',TI_CREAM),

  CK(KC5(0),106,WK,HK,"x^2","sqrt","I",KEY_CHAR_SQUARE,KEY_CHAR_ROOT,'i',TI_CREAM),
  CK(KC5(1),106,WK,HK,",","EE","J",',','E','j',TI_CREAM),
  CK(KC5(2),106,WK,HK,"(","{","K",'(','{','k',TI_CREAM),
  CK(KC5(3),106,WK,HK,")","}","L",')','}','l',TI_CREAM),
  LK(KC5(4),106,WK,HK,"/","e","M",'/','e','m'),

  CK(KC5(0),127,WK,HK,"log","10^x","N",KEY_CHAR_LOG,KEY_CHAR_EXPN10,'n',TI_CREAM),
  CK(KC5(1),127,WK,HK,"7","u","O",'7',0,'o',TI_GREY),
  CK(KC5(2),127,WK,HK,"8","v","P",'8',0,'p',TI_GREY),
  CK(KC5(3),127,WK,HK,"9","w","Q",'9',0,'q',TI_GREY),
  LK(KC5(4),127,WK,HK,"*","[","R",'*','[','r'),

  CK(KC5(0),148,WK,HK,"ln","e^x","S",KEY_CHAR_LN,KEY_CHAR_EXP,'s',TI_CREAM),
  CK(KC5(1),148,WK,HK,"4","L4","T",'4',0,'t',TI_GREY),
  CK(KC5(2),148,WK,HK,"5","L5","U",'5',0,'u',TI_GREY),
  CK(KC5(3),148,WK,HK,"6","L6","V",'6',0,'v',TI_GREY),
  LK(KC5(4),148,WK,HK,"-","]","W",'-',']','w'),

  CK(KC5(0),169,WK,HK,"sto->","rapp","X",KEY_CHAR_STORE,0,'x',TI_CREAM),
  CK(KC5(1),169,WK,HK,"1","L1","Y",'1',0,'y',TI_GREY),
  CK(KC5(2),169,WK,HK,"2","L2","Z",'2',0,'z',TI_GREY),
  CK(KC5(3),169,WK,HK,"3","L3","th",'3',0,KEY_CHAR_THETA,TI_GREY),
  LK(KC5(4),169,WK,HK,"+","mem","",'+',0,0),

  CK(KC5(0),190,WK,HK,"on","off","",KEY_CTRL_EXIT,0,0,TI_CREAM),
  CK(KC5(1),190,WK,HK,"0","cat","space",'0',KEY_CTRL_CATALOG,' ',TI_GREY),
  CK(KC5(2),190,WK,HK,".","i",":",'.','i',':',TI_GREY),
  CK(KC5(3),190,WK,HK,"(-)","rep","?",KEY_CHAR_PMINUS,KEY_CHAR_ANS,'?',TI_GREY),
  LK(KC5(4),190,WK,HK,"entrer","prec","",KEY_CTRL_EXE,0,KEY_SHIFT_ANS),
};

// SDK keys (right column), compact and portrait coordinates
// a SDK key with a shift label
#define SKS(x,y,w,h,sdl,m,s,bg) { x,y,w,h,sdl,m,s,"",bg,{0,0,0} }
static const vkey sdk_keys[] = {
  SKS(264,127,WK,HK,VK_PASTE,"Copy","Paste",SDK_BLACK),
  SKS(264,148,WK,HK,VK_PHOTO,PHOTO_LABEL,"PNG",SDK_BLACK),
  SKS(264,169,WK,HK,VK_PNG,"QR","Share",SDK_BLACK),
  SK(264,190,WK,HK,VK_LAYOUT,"Kbd",SDK_BLACK),
};
static const vkey portrait_sdk_keys[] = {
  SKS(264,194,WK,30,VK_PASTE,"Copy","Paste",SDK_BLACK),
  SKS(264,225,WK,30,VK_PHOTO,PHOTO_LABEL,"PNG",SDK_BLACK),
  SKS(264,256,WK,30,VK_PNG,"QR","Share",SDK_BLACK),
  SK(264,287,WK,30,VK_LAYOUT,"Kbd",SDK_BLACK),
};

typedef struct {
  const char * name; // shown on the Kbd key
  const vkey * keys; // 0 for HP (separate top/bottom/portrait tables)
  int nkeys;
  int topband; // height of the top band (compact coordinates)
  int top_rgb,bottom_rgb; // background colors (RGB888)
  int dark_key,light_key; // key colors (RGB565)
  int shift_col,shift_col_light; // shift labels on dark/light keys, also shift key color
  int alpha_col,alpha_col_light; // alpha labels
  int shift_key_fg,alpha_key_fg; // text color on the shift/alpha keys
} kbd_layout_t;

static const kbd_layout_t kbd_layouts[KBD_NLAYOUTS] = {
  { "HP", 0, 0, 64, 0x404040, 0xc0c0c0, 0x7BEF, SDK_WHITE, G2_SHIFT, G2_SHIFT, G2_ALPHA, G2_ALPHA, SDK_WHITE, SDK_WHITE },
  { "NW", numworks_keypad, sizeof(numworks_keypad)/sizeof(vkey), 62, 0x505050, 0xd8d8d8, 0x6B4D, SDK_WHITE, 0xE400, 0xE400, 0x6B6D, 0x6B6D, SDK_WHITE, SDK_WHITE },
  { "CG50", casio_keypad, sizeof(casio_keypad)/sizeof(vkey), 64, 0x202020, 0x303030, 0x4A69, 0xEF7D, 0xFDE0, 0x7A00, 0xE145, 0xB800, SDK_BLACK, SDK_WHITE },
  { "TI84", ti84_keypad, sizeof(ti84_keypad)/sizeof(vkey), 64, 0x202020, 0x282828, 0x39E7, SDK_WHITE, 0x555F, 0x02D9, 0x3E47, 0x0400, SDK_BLACK, SDK_BLACK },
  { "TI83", ti83_keypad, sizeof(ti83_keypad)/sizeof(vkey), 64, 0xc8c8c8, 0xe0e0e0, 0x39E7, SDK_WHITE, 0x555F, 0x02D9, 0x3E47, 0x0400, SDK_BLACK, SDK_BLACK },
  { "G90+E", casio_keypad, sizeof(casio_keypad)/sizeof(vkey), 106, 0xf0f0f0, 0xf0f0f0, 0x4A69, 0xEF7D, 0xFDE0, 0x7A00, 0xE145, 0xB800, SDK_BLACK, SDK_WHITE },
};

static int kbd_layout=KBD_HPPRIME;
// a label color readable on a key: too dark on a dark key (the dark blue of the HP shift on DEL,
// EXE): the light blue of the TI
static int lum565(int c){ return (((c>>11)&31)*2*299+((c>>5)&63)*587+(c&31)*2*114)/1000; } // 0..63
static int readable_col(int col,int bg){
  if (lum565(bg)<24 && lum565(col)-lum565(bg)<20) return 0x555F;
  return col;
}
// a label color with too little contrast on its key (the blue EXE of a Casio on a dark key of
// the alphabetic keyboard): lighter on a dark key, darker on a light one, its hue kept
static int contrast_col(int col,int bg){
  const int dark=lum565(bg)<32;
  for (int t=1;t<=4;++t){
    int d=lum565(col)-lum565(bg);
    if (d<0) d=-d;
    if (d>=20) return col;
    const int r=(col>>11)&31,g=(col>>5)&63,b=col&31; // a quarter of the way to white (black)
    col=dark?(((r+(31-r+3)/4)<<11)|((g+(63-g+3)/4)<<5)|(b+(31-b+3)/4)):(((r*3/4)<<11)|((g*3/4)<<5)|(b*3/4));
  }
  return dark?SDK_WHITE:SDK_BLACK;
}
static int kbd_hidden=0; // virtual keyboard hidden: only the SDK keys row below the screen
static int kbd_azerty=0; // the alphabetic keyboard (AZERTY) in place of the calculator's (shown)
// the keyboard chosen in the menu is "Bottom row only" (as a calculator without keyboard): the
// Kbd key shows in turn that row only, handwriting, the alphabetic keyboard (not the calculator's)
static int kbd_rowonly=0;
// the height of the alphabetic keyboard: lower keys than the calculator's, more screen (a wide
// screen: its keys wide, as low as on a compact keyboard; the calculator's keyboard is split there)
static int kbd_azerty_small(){ return compact_keyboard || LCD_WIDTH_PX>=480; }
static int kbd_azerty_h(){ return kbd_azerty_small()?170:256; }
enum { LONG_PRESS=500 }; // ms: a long press on a key of the handwriting mode, its shifted function
static int kbd_full_h(){ return compact_keyboard?212:320; } // below the 240 rows of the screen: the keyboard, or more screen
// a wide screen (480 or more): the keyboard in 2 blocks side by side, each half the width, the
// rows of the numeric keys at the right (with the SDK keys), the others at the left
static int kbd_split(){
#ifndef TARGET_ARM
  return !kbd_hidden && !kbd_azerty && LCD_WIDTH_PX>=480;
#else
  return 0;
#endif
}
static int kbd_split_area=0; // the height of the split keyboard (build_vkeys)
static void build_vkeys();
// the shown keyboard: a Casio one has 9 rows (the others 10), the screen is taller
static int kbd_area_h(){
#ifndef TARGET_ARM
  if (kbd_split()){
    build_vkeys();
    return kbd_split_area;
  }
  if (!kbd_hidden && kbd_azerty)
    return kbd_azerty_h();
#endif
  return kbd_full_h(); // (a Casio: 9 rows, the row of the handwriting mode as a 10th)
}
static int win_h_px=0; // the height of the window: the screen and the keyboard (sdk_init)
static int win_h(){ return win_h_px?win_h_px:VIR_LCD_PIX_H+kbd_full_h(); }
static int shown_lcd_height(){ return win_h()-kbd_area_h(); }
static int kbd_row_h(){ return compact_keyboard?22:30; } // SDK keys row (keyboard hidden)
#ifndef TARGET_ARM
static int hw_on=0; // the handwriting band is shown when the keyboard is hidden (saved)
static int hw_band_h(){ return compact_keyboard?96:128; }
static int hidden_lcd_height(){ return win_h()-kbd_row_h()-(hw_on?hw_band_h():0); }
static void hw_draw_band(); // below
#endif
static int hw_row_y(){ // the SDK keys row: below the handwriting band
#ifndef TARGET_ARM
  return hw_on?hw_band_h():0;
#else
  return 0;
#endif
}
#define MAX_VKEYS 96
static vkey cur_vkeys[MAX_VKEYS];
static int cur_nvkeys=0;

const char * sdk_keyboard_layout_name(int layout){
  static const char * names[KBD_NLAYOUTS]={"HP Prime","Numworks","Casio fx-CG50 (black)","TI-84 Plus CE","TI-83 Premium CE","Casio Graph 90+E (white)"};
  if (layout<0 || layout>=KBD_NLAYOUTS) return "";
  return names[layout];
}

int sdk_keyboard_layout(void){
  return kbd_layout;
}

static void add_vkeys(const vkey * keys,int n,int scale){
  for (int i=0;i<n && cur_nvkeys<MAX_VKEYS;++i){
    vkey k=keys[i];
    if (scale){
      k.y=k.y*3/2;
      k.h=k.h*3/2;
    }
    cur_vkeys[cur_nvkeys++]=k;
  }
}


// the row of the handwriting mode (the keyboard hidden; a Casio keyboard: its 10th row): Shift
// (capitals in the handwriting band), Tab (shift CAS: the toolbox), Copy (shift Paste), Undo
// (shift PNG), Esc (shift Photo), QR (shift Share), Kbd (the calculator keyboard; shift: the menu
// of the keyboards, the current one shown as its shift label); at (x0,y), over width, h high
// (the native app: Import, shift PNG; no Esc, no Tab, CAS only: the PC keyboard has Esc and Tab)
#if defined __EMSCRIPTEN__ || defined TARGET_ARM
#define ESC_PHOTO_VKEY SKS(0,0,0,0,VK_ESCPHOTO,"Esc",PHOTO_LABEL,SDK_BLACK)
#define TAB_CAS_VKEY DK(0,0,0,0,"Tab","CAS","",'\t',KEY_CTRL_CATALOG,0)
#else
#define ESC_PHOTO_VKEY SKS(0,0,0,0,VK_PHOTO,PHOTO_LABEL,"PNG",SDK_BLACK)
#define TAB_CAS_VKEY DK(0,0,0,0,"CAS","","",KEY_CTRL_CATALOG,0,0)
#endif
static void add_hw_row(int x0,int y,int width,int h){
  static const vkey row[7]={SK(0,0,0,0,SDLK_LSHIFT,"Shift",SDK_BLACK),TAB_CAS_VKEY,SKS(0,0,0,0,VK_PASTE,"Copy","Paste",SDK_BLACK),SKS(0,0,0,0,VK_UNDOPNG,"Undo","PNG",SDK_BLACK),ESC_PHOTO_VKEY,SKS(0,0,0,0,VK_QRSHARE,"QR","Share",SDK_BLACK),SK(0,0,0,0,VK_LAYOUT,"Kbd",SDK_BLACK)};
  const int step=(width-2)/7;
  for (int i=0;i<7 && cur_nvkeys<MAX_VKEYS;++i){
    vkey k=row[i];
    k.x=x0+2+step*i;
    k.y=y;
    k.w=step-3;
    k.h=h;
    cur_vkeys[cur_nvkeys++]=k;
  }
}

// the alphabetic keyboard (AZERTY), compact coordinates: 6 rows of 10 keys, letters and digits
// light, the others dark; shift: capitals, the symbols of the shift labels (Esc: Tab, Del: Clear,
// EXE: Menu, Kbd: the menu of the keyboards)
#define AZX(c) (2+32*(c))
#define VKC_COPY (-1001) // codes of VK_DIRECT keys: the Copy and Paste actions (shift [ and ])
#define VKC_PASTE (-1002)
#define AZY(r) (2+28*(r)) // (6 rows in kbd_azerty_h)
#define AZH 26
#define AZ(c,r,m,s,c0,c1) { AZX(c),AZY(r),30,AZH,VK_DIRECT,m,s,"",SDK_WHITE,{c0,c1,0} }
#define AZD(c,r,m,s,c0,c1) { AZX(c),AZY(r),30,AZH,VK_DIRECT,m,s,"",SDK_BLACK,{c0,c1,0} }
#define AZL(c,r,l,ch) AZ(c,r,l,"",ch,ch-32) // a letter, shift: its capital
static const vkey azerty_keypad[] = {
  AZ(0,0,"1","!",'1','!'),AZ(1,0,"2","@",'2','@'),AZ(2,0,"3","#",'3','#'),AZ(3,0,"4","$",'4','$'),AZ(4,0,"5","%",'5','%'),
  AZ(5,0,"6","&",'6','&'),AZ(6,0,"7","_",'7','_'),AZ(7,0,"8","|",'8','|'),AZ(8,0,"9","?",'9','?'),AZ(9,0,"0","\"",'0','"'),
  AZL(0,1,"a",'a'),AZL(1,1,"z",'z'),AZL(2,1,"e",'e'),AZL(3,1,"r",'r'),AZL(4,1,"t",'t'),AZL(5,1,"y",'y'),AZL(6,1,"u",'u'),AZL(7,1,"i",'i'),AZL(8,1,"o",'o'),AZL(9,1,"p",'p'),
  AZL(0,2,"q",'q'),AZL(1,2,"s",'s'),AZL(2,2,"d",'d'),AZL(3,2,"f",'f'),AZL(4,2,"g",'g'),AZL(5,2,"h",'h'),AZL(6,2,"j",'j'),AZL(7,2,"k",'k'),AZL(8,2,"l",'l'),AZL(9,2,"m",'m'),
  { AZX(0),AZY(3),30,AZH,SDLK_LSHIFT,"Shift","","",SDK_BLACK,{0,0,0} },
  AZL(1,3,"w",'w'),AZL(2,3,"x",'x'),AZL(3,3,"c",'c'),AZL(4,3,"v",'v'),AZL(5,3,"b",'b'),AZL(6,3,"n",'n'),
  AZ(7,3,",","'",',','\''),AZ(8,3,";",":",';',':'),AZD(9,3,"Del","Clear",KEY_CTRL_DEL,KEY_CTRL_AC),
  AZ(0,4,"+","<",'+','<'),AZ(1,4,"-",">",'-','>'),AZ(2,4,"*","",'*',0),AZ(3,4,"/","\\",'/','\\'),AZ(4,4,"^","~",'^','~'),
  AZ(5,4,"=",":",'=',':'),AZ(6,4,"(","{",'(','{'),AZ(7,4,")","}",')','}'),AZ(8,4,"[","Copy",'[',VKC_COPY),AZ(9,4,"]","Paste",']',VKC_PASTE),
  AZD(0,5,"Esc","Tab",KEY_CTRL_EXIT,'\t'),
  { AZX(1),AZY(5),30,AZH,SDLK_UP,"^","","",SDK_BLACK,{0,0,0} },
  { AZX(2),AZY(5),30,AZH,SDLK_DOWN,"v","","",SDK_BLACK,{0,0,0} },
  { AZX(3),AZY(5),30,AZH,SDLK_LEFT,"<","","",SDK_BLACK,{0,0,0} },
  { AZX(4),AZY(5),30,AZH,SDLK_RIGHT,">","","",SDK_BLACK,{0,0,0} },
  AZ(5,5,".","",'.',0),
  // Space, EXE, Kbd: 4/3 of a key each, up to the right end (126 columns)
  { AZX(6),AZY(5),40,AZH,VK_DIRECT,"","Undo","",SDK_WHITE,{' ',KEY_CTRL_UNDO,0} }, // (the space: no label)
  { AZX(6)+42,AZY(5),40,AZH,VK_DIRECT,"EXE","Menu","",SDK_BLACK,{KEY_CTRL_EXE,KEY_CTRL_MENU,0} },
  { AZX(6)+84,AZY(5),40,AZH,VK_LAYOUT,"Kbd","","",SDK_BLACK,{0,0,0} },
};

static void build_vkeys(){
  cur_nvkeys=0;
  if (!kbd_hidden && kbd_azerty){ // the alphabetic keyboard, over the whole width
    add_vkeys(azerty_keypad,sizeof(azerty_keypad)/sizeof(vkey),!kbd_azerty_small());
    if (LCD_WIDTH_PX>VIR_LCD_PIX_W)
      for (int i=0;i<cur_nvkeys;++i){
        vkey * k=&cur_vkeys[i];
        const int x1=(k->x+k->w)*LCD_WIDTH_PX/VIR_LCD_PIX_W;
        k->x=k->x*LCD_WIDTH_PX/VIR_LCD_PIX_W;
        k->w=x1-k->x;
      }
    return;
  }
  if (kbd_hidden){ // the SDK keys in a row, with Esc and Tab, over the whole width
    add_hw_row(0,1+hw_row_y(),LCD_WIDTH_PX,kbd_row_h()-2);
    return;
  }
  const kbd_layout_t * L=&kbd_layouts[kbd_layout];
  if (kbd_split()){ // 2 blocks: the 4 rows of the digits and of the 4 operations at the right (5
    // wider columns, the PNG Paste Copy Kbd row under them), the other rows at the left (Casio: 5
    // rows, the others 6, HP: up to Enter); the rows at the right as high as the left block
    const int half=LCD_WIDTH_PX/2,rx=half; // (the tables: for a width of VIR_LCD_PIX_W, scaled)
    const int casio=kbd_layout==KBD_CASIO || kbd_layout==KBD_GRAPH90;
    const int sc=L->keys && !compact_keyboard; // tables in compact coordinates, scaled
    const int sy=!L->keys?(compact_keyboard?127:194):(casio?106:127); // the first row at the right (table coordinates)
    const vkey * tabs[2]={L->keys?L->keys:(compact_keyboard?g2_keypad_top:portrait_g2_keypad_top),L->keys?0:(compact_keyboard?g2_keypad_bottom:portrait_g2_keypad_bottom)};
    const int ns[2]={L->keys?L->nkeys:(int)NUM_VKEYS_TOP,L->keys?0:(int)NUM_VKEYS_BOTTOM};
    vkey right[40];
    int nr=0,hl=0;
    for (int t=0;t<2;++t){
      for (int i=0;i<ns[t] && cur_nvkeys<MAX_VKEYS;++i){
        vkey k=tabs[t][i];
        if (k.y>=sy){
          if (nr<40) right[nr++]=k;
          continue;
        }
        if (sc){
          k.y=k.y*3/2;
          k.h=k.h*3/2;
        }
        const int x1=(k.x+k.w)*half/VIR_LCD_PIX_W; // the left block: half the width
        k.x=k.x*half/VIR_LCD_PIX_W;
        k.w=x1-k.x;
        if (k.y+k.h>hl) hl=k.y+k.h;
        cur_vkeys[cur_nvkeys++]=k;
      }
    }
    for (int i=1;i<nr;++i){ // by rows, then left to right
      vkey k=right[i];
      int j=i;
      for (;j>0 && (right[j-1].y>k.y || (right[j-1].y==k.y && right[j-1].x>k.x));--j)
        right[j]=right[j-1];
      right[j]=k;
    }
    int nrows=0;
    for (int i=0;i<nr;++i)
      if (!i || right[i].y!=right[i-1].y) ++nrows;
    const int rowh=hl/(nrows+1); // the rows of the right block, with the SDK keys row
    const int colw=(half-4)/5;
    for (int i=0,r=-1,c=0;i<nr && cur_nvkeys<MAX_VKEYS;++i){
      vkey k=right[i];
      if (!i || k.y!=right[i-1].y){ ++r; c=0; }
      k.x=rx+4+colw*c;
      k.w=colw-4;
      k.y=1+r*rowh;
      k.h=rowh-1;
      cur_vkeys[cur_nvkeys++]=k;
      ++c;
    }
    if (casio) // the row of the handwriting mode (Tab: no such key on a Casio)
      add_hw_row(rx+2,1+nrows*rowh,half-4,rowh-1);
    else {
      const int w4=(half-4)/4;
      for (int i=0;i<4 && cur_nvkeys<MAX_VKEYS;++i){ // Copy Photo QR Kbd
        vkey k=(compact_keyboard?sdk_keys:portrait_sdk_keys)[i];
        k.x=rx+4+w4*i;
        k.w=w4-4;
        k.y=1+nrows*rowh;
        k.h=rowh-1;
        cur_vkeys[cur_nvkeys++]=k;
      }
    }
    kbd_split_area=(hl>(nrows+1)*rowh?hl:(nrows+1)*rowh)+2;
    return;
  }
  const int casio=kbd_layout==KBD_CASIO || kbd_layout==KBD_GRAPH90;
  if (!L->keys){
    add_vkeys(compact_keyboard?g2_keypad_top:portrait_g2_keypad_top,NUM_VKEYS_TOP,0);
    add_vkeys(compact_keyboard?g2_keypad_bottom:portrait_g2_keypad_bottom,NUM_VKEYS_BOTTOM,0);
  }
  else if (casio){ // 9 rows: the numeric block over the whole width (no column of the SDK keys),
    // the row of the handwriting mode below
    const int n0=cur_nvkeys;
    add_vkeys(L->keys,L->nkeys,!compact_keyboard);
    for (int i=0;i<L->nkeys && n0+i<cur_nvkeys;++i){
      if (L->keys[i].y<106) // (table coordinates: above the numeric block)
        continue;
      vkey * k=&cur_vkeys[n0+i];
      const int c=(k->x-4)/52; // its column (KC5)
      k->x=4+62*c;
      k->w=56;
    }
    add_hw_row(0,kbd_full_h()-kbd_row_h()+1,VIR_LCD_PIX_W,kbd_row_h()-2);
  }
  else
    add_vkeys(L->keys,L->nkeys,!compact_keyboard);
  if (!casio)
    add_vkeys(compact_keyboard?sdk_keys:portrait_sdk_keys,4,0);
  if (LCD_WIDTH_PX>VIR_LCD_PIX_W) // a wider screen (less than 480): the keys wider
    for (int i=0;i<cur_nvkeys;++i){
      vkey * k=&cur_vkeys[i];
      const int x1=(k->x+k->w)*LCD_WIDTH_PX/VIR_LCD_PIX_W;
      k->x=k->x*LCD_WIDTH_PX/VIR_LCD_PIX_W;
      k->w=x1-k->x;
    }
}

// the legends drawn as symbols: pi, theta, sqrt, the n-th root, the cube root, the expression
// editor (sqrt, a fraction, an integral); 0 if a text
enum { LG_PI=1, LG_THETA, LG_SQRT, LG_XRT, LG_CBRT, LG_EQW };
static int legend_glyph(const char * s){
  if (!s) return 0;
  if (!strcmp(s,"pi")) return LG_PI;
  if (!strcmp(s,"th") || !strcmp(s,"theta")) return LG_THETA;
  if (!strcmp(s,"sqrt")) return LG_SQRT;
  if (!strcmp(s,"xrt") || !strcmp(s,"^(1/")) return LG_XRT;
  if (!strcmp(s,"cbrt")) return LG_CBRT;
  if (!strcmp(s,"./.") || !strcmp(s,"Eqw")) return LG_EQW;
  return 0;
}
// its width in chars
static int legend_len(const char * s){
  static const int len[]={0,1,1,2,2,2,3};
  const int g=legend_glyph(s);
  return g?len[g]:(int)strlen(s);
}
static int legend_cw(int fs){ return fs<=8?5:fs<=12?6:fs<=14?7:8; }
// a line of t*t dots
static void legend_line(int x0,int y0,int x1,int y1,int t,int col){
  int dx=x1>x0?x1-x0:x0-x1,dy=y1>y0?y1-y0:y0-y1,sx=x0<x1?1:-1,sy=y0<y1?1:-1,e=dx-dy;
  for (int n=0;n<1000;++n){
    os_fill_rect_nock(x0,y0,t,t,col);
    if (x0==x1 && y0==y1) break;
    const int e2=2*e;
    if (e2>-dy){ e-=dy; x0+=sx; }
    if (e2<dx){ e+=dx; y0+=sy; }
  }
}
// a radical in the box (x,y,w,h): its tick, its strokes, its bar
static void legend_root(int x,int y,int w,int h,int t,int col){
  legend_line(x,y+h*60/100,x+w*14/100,y+h*52/100,t,col);
  legend_line(x+w*14/100,y+h*52/100,x+w*30/100,y+h*88/100-t+1,t,col);
  legend_line(x+w*30/100,y+h*88/100-t+1,x+w*50/100,y+h*12/100,t,col);
  legend_line(x+w*50/100,y+h*12/100,x+w-t,y+h*12/100,t,col);
}
// the legend s at (x,y) (font size fs): a symbol, or its text
static void draw_legend(int ox,int oy,int x,int y,const char * s,int col,int bg,int fs){
  const int g=legend_glyph(s);
  if (!g){
    offset_draw_string(ox,oy,x,y,s,col,bg,fs);
    return;
  }
  const int W=legend_len(s)*legend_cw(fs),H=fs,X=ox+x,Y=oy+y,t=fs>=14?2:1;
  switch (g){
  case LG_PI: // a bar, two legs
    legend_line(X,Y+H*30/100,X+W-t,Y+H*30/100,t,col);
    legend_line(X+W*30/100,Y+H*30/100,X+W*22/100,Y+H*85/100,t,col);
    legend_line(X+W*68/100,Y+H*30/100,X+W*68/100,Y+H*80/100,t,col);
    legend_line(X+W*68/100,Y+H*80/100,X+W*85/100,Y+H*85/100,t,col);
    break;
  case LG_THETA: { // an oval, its bar
    const int cx=X+W/2,cy=Y+H/2,rx=W*40/100>2?W*40/100:2,ry=H*40/100>3?H*40/100:3;
    static const short sn[32]={0,195,383,556,707,831,924,981,1000,981,924,831,707,556,383,195,0,-195,-383,-556,-707,-831,-924,-981,-1000,-981,-924,-831,-707,-556,-383,-195}; // 1000 sin(2 pi a/32)
    for (int a=0;a<32;++a){ // (an oval of dots, the next one joined: a line)
      const int b=(a+1)%32,c=(a+8)%32,d=(b+8)%32; // (cos: sin shifted by a quarter)
      legend_line(cx+(rx*sn[c])/1000,cy+(ry*sn[a])/1000,cx+(rx*sn[d])/1000,cy+(ry*sn[b])/1000,1,col); // (thin: a small oval)
    }
    legend_line(cx-rx+1,cy,cx+rx-1,cy,1,col);
    break;
  }
  case LG_SQRT:
    legend_root(X,Y,W,H,t,col);
    break;
  case LG_XRT: case LG_CBRT: { // the radical, its index (x, 3) above its tick
    legend_root(X+W*10/100,Y,W*90/100,H,t,col);
    const int s0=H*30/100>2?H*30/100:2,ix=X,iy=Y+H*10/100; // the index: s0 high
    if (g==LG_XRT){
      legend_line(ix,iy,ix+s0,iy+s0,1,col);
      legend_line(ix,iy+s0,ix+s0,iy,1,col);
    }
    else {
      legend_line(ix,iy,ix+s0,iy,1,col);
      legend_line(ix+s0,iy,ix+s0,iy+s0,1,col);
      legend_line(ix+1,iy+s0/2,ix+s0,iy+s0/2,1,col);
      legend_line(ix,iy+s0,ix+s0,iy+s0,1,col);
    }
    break;
  }
  case LG_EQW: { // sqrt, a fraction, an integral
    const int w=W/3;
    legend_root(X,Y+H*10/100,w-1,H*80/100,1,col);
    const int fx=X+w+w/4,fw=w/2>2?w/2:2,b=H*16/100>2?H*16/100:2; // the fraction: 2 boxes, a bar
    os_fill_rect_nock(fx,Y+H*20/100,fw,b,col);
    os_fill_rect_nock(X+w+1,Y+H/2,w-2,1,col);
    os_fill_rect_nock(fx,Y+H*80/100-b+1,fw,b,col);
    const int ix=X+2*w; // the integral
    legend_line(ix+w*80/100,Y+H*12/100,ix+w*60/100,Y+H*12/100,1,col);
    legend_line(ix+w*60/100,Y+H*12/100,ix+w*50/100,Y+H*25/100,1,col);
    legend_line(ix+w*50/100,Y+H*25/100,ix+w*50/100,Y+H*75/100,1,col);
    legend_line(ix+w*50/100,Y+H*75/100,ix+w*40/100,Y+H*88/100,1,col);
    legend_line(ix+w*40/100,Y+H*88/100,ix+w*20/100,Y+H*88/100,1,col);
    break;
  }
  }
}

// an arrow (the arrow keys): its head and its shaft, centered at (cx,cy), r its half length;
// dir 0 up, 1 down, 2 left, 3 right
static void draw_arrow(int cx,int cy,int r,int dir,int col){
  if (r<3) r=3;
  const int hl=r*3/4+1,sw=r/2>2?r/2:2; // the head: hl long, 2*hl wide; the shaft: sw wide
  for (int i=0;i<hl;++i){
    if (dir==0) os_fill_rect_nock(cx-i,cy-r+i,2*i+1,1,col);
    else if (dir==1) os_fill_rect_nock(cx-i,cy+r-i,2*i+1,1,col);
    else if (dir==2) os_fill_rect_nock(cx-r+i,cy-i,1,2*i+1,col);
    else os_fill_rect_nock(cx+r-i,cy-i,1,2*i+1,col);
  }
  const int sl=2*r-hl+1; // the shaft
  if (dir==0) os_fill_rect_nock(cx-sw/2,cy-r+hl,sw,sl,col);
  else if (dir==1) os_fill_rect_nock(cx-sw/2,cy-r,sw,sl,col);
  else if (dir==2) os_fill_rect_nock(cx-r+hl,cy-sw/2,sl,sw,col);
  else os_fill_rect_nock(cx-r,cy-sw/2,sl,sw,col);
}
static int arrow_dir(int keycode){
  return keycode==SDLK_UP?0:keycode==SDLK_DOWN?1:keycode==SDLK_LEFT?2:keycode==SDLK_RIGHT?3:-1;
}

// the arrow keys as a cross (a D-pad, the Casio keyboards): when their rectangles are the arms of
// a cross (adjacent), 4 pentagons, each its arm and a triangle up to the center, the diagonals in
// common (a larger area for each key); d: the indices of up, down, left, right in keys, g: the
// box of the cross x0,y0,x1,y1, the vertical arm xa,xb, the horizontal arm ya,yb, the center
static int dpad_find(const vkey * keys,int n,int * d,int * g){
  d[0]=d[1]=d[2]=d[3]=-1;
  for (int i=0;i<n;++i){
    const int a=arrow_dir(keys[i].keycode);
    if (a>=0 && d[a]<0) d[a]=i;
  }
  if (d[0]<0 || d[1]<0 || d[2]<0 || d[3]<0) return 0;
  const vkey *u=&keys[d[0]],*dn=&keys[d[1]],*l=&keys[d[2]],*r=&keys[d[3]];
  if (abs(u->x-dn->x)>2 || abs(l->y-r->y)>2 || abs(l->x+l->w-u->x)>2 || abs(u->x+u->w-r->x)>2 || abs(u->y+u->h-l->y)>2 || abs(l->y+l->h-dn->y)>2)
    return 0; // (separate rectangles)
  g[0]=l->x; g[1]=u->y; g[2]=r->x+r->w; g[3]=dn->y+dn->h;
  g[4]=u->x; g[5]=u->x+u->w; g[6]=l->y; g[7]=l->y+l->h;
  g[8]=(g[0]+g[2])/2; g[9]=(g[1]+g[3])/2;
  return g[8]>g[4] && g[9]>g[6];
}
// the key of (x,y) in the box of the cross: 0 up, 1 down, 2 left, 3 right (the diagonals
// extended: the corners of the box too); *edge: on a diagonal (the gap between 2 keys)
static int dpad_dir(const int * g,int x,int y,int * edge){
  const int dx=x-g[8],dy=y-g[9],ax=g[8]-g[4],ay=g[9]-g[6];
  const long s=(long)abs(dy)*ax-(long)abs(dx)*ay; // >0: above or below the diagonals
  if (edge) *edge=16*s*s<9L*(ax*ax+ay*ay); // (less than 3/4 pixel from a diagonal)
  return s>0?(dy<0?0:1):(dx<0?2:3);
}
// (x,y) in the pentagon of the key dir
static int dpad_in(const int * g,int dir,int x,int y){
  int edge;
  if (x<g[0] || x>=g[2] || y<g[1] || y>=g[3] || dpad_dir(g,x,y,&edge)!=dir || edge) return 0;
  if (dir<2) return (dir==0?y>=g[6]:y<g[7]) || (x>=g[4] && x<g[5]);
  return (dir==2?x>=g[4]:x<g[5]) || (y>=g[6] && y<g[7]);
}
// the pentagon of the key dir (border>=0: its outline in that color), its arrow
static void dpad_draw(int ox,int oy,const int * g,int dir,int bg,int border,int fg){
  for (int y=g[1];y<g[3];++y){
    int x0=g[0],c0=-1;
    for (int x=g[0];x<=g[2];++x){
      int c=-1;
      if (x<g[2] && dpad_in(g,dir,x,y)){
        c=bg;
        if (border>=0 && (!dpad_in(g,dir,x-1,y) || !dpad_in(g,dir,x+1,y) || !dpad_in(g,dir,x,y-1) || !dpad_in(g,dir,x,y+1)))
          c=border;
      }
      if (c!=c0){
        if (c0>=0) os_fill_rect_nock(ox+x0,oy+y,x-x0,1,c0);
        x0=x; c0=c;
      }
    }
  }
  int cx=g[8],cy=g[9],r;
  if (dir<2){ // in the arm, toward the center
    cy=dir==0?(3*g[1]+2*g[9])/5:(3*g[3]+2*g[9])/5;
    r=g[5]-g[4]<g[9]-g[1]?g[5]-g[4]:g[9]-g[1];
  }
  else {
    cx=dir==2?(3*g[0]+2*g[8])/5:(3*g[2]+2*g[8])/5;
    r=g[7]-g[6]<g[8]-g[0]?g[7]-g[6]:g[8]-g[0];
  }
  draw_arrow(ox+cx,oy+cy,r/4,dir,fg);
}

/* Routine de dessin du clavier virtuel 100% intégrée */
void draw_vkeypad(int offset_x, int offset_y, const vkey *keys, unsigned num_keys) {
  const kbd_layout_t * L=&kbd_layouts[kbd_layout];
  int dpd[4],dpg[10];
  const int dpad=dpad_find(keys,num_keys,dpd,dpg); // the arrows: a cross of pentagons
  for (unsigned i = 0; i < num_keys; ++i) {
    const vkey *k = &keys[i];
    int dark=k->bg==SDK_BLACK;
    if (kbd_layout==KBD_GRAPH90 && k->keycode>VK_PNG) // Graph 90+E: white keys (not the SDK keys)
      dark=0;
    const int colored=k->bg!=SDK_BLACK && k->bg!=SDK_WHITE; // a key with its own color
    if (colored){ // dark or light according to its luminance
      const int r=(k->bg>>11)&0x1f,g=(k->bg>>5)&0x3f,b=k->bg&0x1f;
      dark=(r*8*299+g*4*587+b*8*114)/1000<140;
    }
    /* 2. Couleur du texte principal opposée au fond de la touche */
    unsigned short main_fg = dark ? SDK_WHITE : SDK_BLACK;
    int bg = colored ? k->bg : (dark ? L->dark_key : L->light_key);
    if (kbd_layout==KBD_GRAPH90 && k->keycode==VK_DIRECT && k->code[0]>=KEY_CTRL_F1 && k->code[0]<=KEY_CTRL_F6)
      bg=0xC618; // silver F1..F6
    int shift_col = dark ? readable_col(L->shift_col,colored ? k->bg : L->dark_key) : L->shift_col_light;
    int alpha_col = dark ? L->alpha_col : L->alpha_col_light;
    if (colored && dark)
      alpha_col=0xFA8A; // bright red, readable on a dark colored key
    if (k->keycode==SDLK_LALT){
      bg = L->alpha_col;
      main_fg = L->alpha_key_fg;
    }
    else if (k->keycode==SDLK_LSHIFT){
      bg = L->shift_col;
      main_fg = L->shift_key_fg;
      if (prime_shift){ // active: the colors swapped
        main_fg = bg;
        bg = SDK_WHITE;
      }
    }
    else if ((kbd_layout==KBD_CASIO || kbd_layout==KBD_GRAPH90) && k->keycode==VK_DIRECT && k->code[0]==KEY_CTRL_EXE && !colored)
      main_fg = CASIO_BLUE; // EXE in blue, as on the calculator
    main_fg=contrast_col(main_fg,bg); // (the colors of the labels: readable on the key)
    shift_col=contrast_col(shift_col,bg);
    alpha_col=contrast_col(alpha_col,bg);
    if (dpad && arrow_dir(k->keycode)>=0){ // a pentagon (white keys on a white body: a grey border)
      dpad_draw(offset_x,offset_y,dpg,arrow_dir(k->keycode),bg,kbd_layout==KBD_GRAPH90 && !dark && !colored?0x9CF3:-1,main_fg);
      continue;
    }
    os_fill_rect_nock(offset_x+k->x,offset_y+k->y,k->w,k->h,bg);
    if (kbd_layout==KBD_GRAPH90 && !dark && !colored && k->keycode>VK_PNG){ // white keys on a white body: a grey border
      os_fill_rect_nock(offset_x+k->x,offset_y+k->y,k->w,1,0x9CF3);
      os_fill_rect_nock(offset_x+k->x,offset_y+k->y+k->h-1,k->w,1,0x9CF3);
      os_fill_rect_nock(offset_x+k->x,offset_y+k->y,1,k->h,0x9CF3);
      os_fill_rect_nock(offset_x+k->x+k->w-1,offset_y+k->y,1,k->h,0x9CF3);
    }
    const char * shift=k->shift;
    if (k->keycode==VK_LAYOUT){ // shift: the menu of the keyboards; the current one
      shift=L->name; // (the color of shift: shift Kbd selects the keyboard)
    }
    /* 3. Sérigraphie Shift - DESSINÉE DANS LE BAS DE LA TOUCHE */
    if (shift && shift[0]) {
      /* x = coin gauche + 2px, y = coin bas - 8px */
      if (kbd_azerty && !kbd_hidden) // the alphabetic keyboard: at the top left
	draw_legend(offset_x, offset_y, k->x + 2, k->y + 2, shift, shift_col, bg, kbd_azerty_small()?8:12);
      else if (compact_keyboard)
	draw_legend(offset_x, offset_y, k->x + 2, k->y + k->h-8, shift, shift_col, bg, 8);
      else { // a narrow key (a split keyboard on 480 pixels): smaller if it does not fit
	const int sfs=legend_len(shift)*6>k->w-4-(k->alpha && k->alpha[0]?8:0)?8:12;
	draw_legend(offset_x, offset_y, k->x + 2, k->y + (sfs==8?19:17), shift, shift_col, bg, sfs);
      }
    }
    /* 4. Sérigraphie Alpha - DESSINÉE EN BAS À DROITE DE LA TOUCHE */
    if (k->alpha && k->alpha[0]) {
      int l=legend_len(k->alpha);
      /* x = coin droit - 10px, y = coin bas -8px */
      if (compact_keyboard)
	draw_legend(offset_x, offset_y, l==1?k->x + k->w - 10:k->x+k->w-2-5*l, k->y + k->h-8, k->alpha, alpha_col, bg, 8);
      else
	{
	  const int afs=l>2?12:14,acw=l>2?6:7; // long alpha labels (UNDO): smaller font
	  draw_legend(offset_x, offset_y, l==1?k->x + k->w - 10:k->x+k->w-2-acw*l, k->y + (l>2?17:16), k->alpha, alpha_col, bg, afs);
	}
    }
    /* 5. Sérigraphie Principale - Bas/Centre de la touche */
    const char * main=k->main;
    char shifted[2]={0,0};
    if (kbd_azerty && !kbd_hidden && prime_shift && k->keycode==VK_DIRECT && main && main[0] && !main[1] && k->code[1]>' ' && k->code[1]<127){
      shifted[0]=(char)k->code[1]; // shift: the capital, the symbol typed
      main=shifted;
    }
    const int adir=arrow_dir(k->keycode);
    if (adir>=0){ // an arrow key: the arrow drawn (not ^ v < >)
      const int r=(k->w<k->h?k->w:k->h)/4,sh=shift && shift[0]?4:0;
      draw_arrow(offset_x+k->x+k->w/2,offset_y+k->y+k->h/2+sh,r,adir,main_fg);
    }
    else if (main && main[0]) {
      int fs=compact_keyboard?14:16,cw=compact_keyboard?7:8;
      if (kbd_azerty && !kbd_hidden && kbd_azerty_small()){ fs=14; cw=7; } // (its lower keys)
      if (legend_len(main)*cw>k->w-(kbd_azerty && !kbd_hidden?0:2)){ // a narrow key (a split keyboard on 480 pixels): smaller (the alphabetic keyboard: Space fits)
        fs=compact_keyboard?8:12;
        cw=compact_keyboard?5:6;
      }
      int text_width = legend_len(main) * cw;
      int tx = k->x + ((k->w - text_width) / 2);
      int ty = k->y;
      if (kbd_azerty && !kbd_hidden) ty+=(k->h-fs)/2+(shift && shift[0]?3:0); // (the alphabetic keyboard: higher keys, the label in the middle, lower under a shift label)
      draw_legend(offset_x, offset_y, tx, ty, main, main_fg, bg, fs);
    }
  }
}

void draw_g2_keyboard(SDL_Surface *buffer) {
  /* Offset vertical pour placer le clavier sous l'écran de 240px */
  const int offset_x = 0;
  const int offset_y = LCD_HEIGHT_PX;
  const kbd_layout_t * L=&kbd_layouts[kbd_layout];
  build_vkeys();
  if (kbd_hidden){
#ifndef TARGET_ARM
    if (hw_on) hw_draw_band();
#endif
    os_fill_rect_nock(0,offset_y+hw_row_y(),LCD_WIDTH_PX,kbd_row_h(),0x4208);
    draw_vkeypad(offset_x, offset_y, cur_vkeys, cur_nvkeys);
    return;
  }
  int dy1=compact_keyboard?L->topband:(L->keys?L->topband*3/2:99);
  if (kbd_azerty) dy1=0; // (the alphabetic keyboard: one color)
  int area=kbd_area_h();
  if (dy1>area) dy1=area;
  int dy2=area-dy1;
  // the top band: over the keyboard, or the left block of a split keyboard
  SDL_Rect keypad_bg = { offset_x, offset_y, kbd_split()?LCD_WIDTH_PX/2:LCD_WIDTH_PX, dy1};
  SDL_Rect bottom_bg = { offset_x, offset_y+dy1, LCD_WIDTH_PX, dy2 };
  if (kbd_split()){ // the bottom color under the right block too
    bottom_bg.y=offset_y;
    bottom_bg.h=area;
  }
#ifdef __EMSCRIPTEN__
  if (SDL_MUSTLOCK(buffer)) SDL_UnlockSurface(buffer); // sécurité si oublié ailleurs
  SDL_FillRect(buffer, &keypad_bg, SDL_MapRGB(buffer->format, (L->top_rgb>>16)&0xff,(L->top_rgb>>8)&0xff,L->top_rgb&0xff));
  SDL_FillRect(buffer, &bottom_bg, SDL_MapRGB(buffer->format, (L->bottom_rgb>>16)&0xff,(L->bottom_rgb>>8)&0xff,L->bottom_rgb&0xff));
  if (SDL_MUSTLOCK(buffer)) SDL_LockSurface(buffer); // sécurité si oublié ailleurs
#else
  SDL_FillRect(buffer, &keypad_bg,L->top_rgb);
  SDL_FillRect(buffer, &bottom_bg,L->bottom_rgb);
#endif
  draw_vkeypad(offset_x, offset_y, cur_vkeys, cur_nvkeys);
}

/* Touche du clavier virtuel sous le point (lx,ly) ou 0 */
const vkey * find_vkey(int lx, int ly, int offset_x, int offset_y) {
  int kx = lx - offset_x;
  int ky = ly - offset_y;
  if (!cur_nvkeys) build_vkeys();
  int dpd[4],dpg[10];
  if (dpad_find(cur_vkeys,cur_nvkeys,dpd,dpg) && kx>=dpg[0] && kx<dpg[2] && ky>=dpg[1] && ky<dpg[3])
    return &cur_vkeys[dpd[dpad_dir(dpg,kx,ky,0)]]; // the arrows: the box of the cross (its corners too)
  for (int i = 0; i < cur_nvkeys; ++i) {
    const vkey *k = &cur_vkeys[i];
    if (kx >= k->x && kx < (k->x + k->w) &&
        ky >= k->y && ky < (k->y + k->h))
      return k;
  }
  return 0;
}

/* Code SDL pour iskeydown (touches VK_DIRECT : code[0] converti si possible) */
int vkeypad_scan_keycode(int lx, int ly, int offset_x, int offset_y) {
  const vkey * k=find_vkey(lx,ly,offset_x,offset_y);
  if (!k) return SDLK_UNKNOWN;
  if (k->keycode>=0) return k->keycode;
  if (k->keycode!=VK_DIRECT) return SDLK_UNKNOWN;
  int c=k->code[0];
  if (c>=32 && c<127) return c;
  if (c==KEY_CTRL_EXE || c==KEY_CTRL_OK) return SDLK_RETURN;
  if (c==KEY_CTRL_EXIT) return SDLK_ESCAPE;
  if (c==KEY_CTRL_DEL) return SDLK_BACKSPACE;
  return SDLK_UNKNOWN;
}

/* Interception des clics et renvoi du code SDL (ou VK_...) */
int check_vkeypad_click(int lx, int ly, int offset_x, int offset_y) {
  const vkey * k=find_vkey(lx,ly,offset_x,offset_y);
  return k?k->keycode:SDLK_UNKNOWN;
}

// small message inside the shift label area of an SDK key
static void sdk_key_message(int keycode,const char * msg){
  for (int i=0;i<cur_nvkeys;++i){
    const vkey * k=&cur_vkeys[i];
    if (k->keycode!=keycode) continue;
    int bg=kbd_layouts[kbd_layout].dark_key;
    if (compact_keyboard)
      offset_draw_string(0,LCD_HEIGHT_PX,k->x+2,k->y+k->h-8,msg,SDK_WHITE,bg,8);
    else
      offset_draw_string(0,LCD_HEIGHT_PX,k->x+2,k->y+17,msg,SDK_WHITE,bg,12);
    sync_screen();
    return;
  }
}

/* ===== Handwriting band (keyboard hidden, option of the Kbd menu) ===== */
// Below the screen, above the SDK keys row: a pad where a character is written with the finger
// or the mouse (recognized after a pause, or when a stroke starts right of it), a column with the
// 3 best candidates (the first one was sent; another one replaces it, and the drawing is learnt
// as an example of it), keys: DEL, EXE and the arrows (DEL and the arrows repeat when held).
#ifndef TARGET_ARM
static int hw_active(){ return kbd_hidden && hw_on; }
enum { HW_CW=40, HW_KW=HW_CW, HW_DELAY=650 }; // candidates column, key width
static int hw_pad_w(){ return LCD_WIDTH_PX-HW_CW-2*HW_KW; }
static hw_ink hw_cur,hw_last; // the character being written, the last one recognized
static int hw_pen=0,hw_pend=0,hw_lastx,hw_lasty,hw_x0,hw_x1,hw_y0,hw_y1;
static Uint32 hw_up_time;
static int hw_cand[HW_NCAND],hw_ncand=0,hw_cell=-1,hw_rep=0; // hw_cell: pressed, hw_rep: repeating
static Uint32 hw_rep_time;
static Uint32 hw_cell_time; // when the key of the band was pressed (a long press: shifted)
static int hw_q[64],hw_qn=0,hw_qpos=0; // keys to return (-1-label: KEY_HW_TEXT, its text)
int sdk_hw_text_keys=0;
static const char * hw_text_cur="";
const char * sdk_hw_text(void){ return hw_text_cur; }
static void hw_user_save_all();

// band cells: 0..2 candidates, 3 DEL, 4 EXE, 5 left, 6 right, 7 up, 8 down; -1 the pad. The keys
// in 3 rows of 2: up DEL, left right, down EXE
static const signed char hw_grid[3][2]={{7,3},{5,6},{8,4}};
static int hw_cell_at(int x,int y){
  const int pw=hw_pad_w(),h=hw_band_h();
  if (x<pw) return -1;
  if (x<pw+HW_CW) return y*3/h;
  int j=(x-pw-HW_CW)/HW_KW;
  return hw_grid[y*3/h][j>1?1:j];
}
static void hw_cell_rect(int c,int * x,int * y,int * w,int * h){
  const int pw=hw_pad_w(),bh=hw_band_h(),y0=LCD_HEIGHT_PX;
  if (c<3){ *x=pw; *w=HW_CW; *y=y0+c*bh/3; *h=(c+1)*bh/3-c*bh/3; return; }
  for (int r=0;r<3;++r)
    for (int j=0;j<2;++j)
      if (hw_grid[r][j]==c){
        *x=pw+HW_CW+j*HW_KW; *w=j==1?LCD_WIDTH_PX-*x:HW_KW;
        *y=y0+r*bh/3; *h=(r+1)*bh/3-r*bh/3;
      }
}
static int hw_repeats(int c){ return c==3 || c>=5; } // DEL, arrows
static int hw_upper=0; // shift was active when the character was written: a letter in capital
static const char * hw_disp(int label){
  const char * s=label==-2?",":label==-3?".":hw_label(label);
  if (hw_upper && s[0]>='a' && s[0]<='z' && !s[1]){
    static char up[2];
    up[0]=s[0]-'a'+'A';
    up[1]=0;
    return up;
  }
  return s;
}
static void hw_draw_cell(int c,int pressed){
  int x,y,w,h;
  hw_cell_rect(c,&x,&y,&w,&h);
  static const char * const keys[]={"DEL","EXE","<",">","^","v"};
  const char * s=c<3?(c<hw_ncand?hw_disp(hw_cand[c]):""):keys[c-3];
  int bg=c<3?(c==0 && hw_ncand?0xBEDF:SDK_WHITE):0x4208,fg=c<3?SDK_BLACK:SDK_WHITE;
  if (pressed) bg=0x02D9;
  os_fill_rect_nock(x,y,w,h,0x8410);
  os_fill_rect_nock(x+1,y+1,w-2,h-2,bg);
  const int fs=14,l=strlen(s);
  if (c>=5){ // the arrows drawn
    static const int dirs[4]={2,3,0,1}; // < > ^ v
    draw_arrow(x+w/2,y+h/2,(w<h?w:h)/4,dirs[c-5],pressed?SDK_WHITE:fg);
  }
  else
    offset_draw_string(0,0,x+(w-7*l)/2,y+(h-fs)/2,s,pressed?SDK_WHITE:fg,bg,fs);
  const int scol=readable_col(kbd_layouts[kbd_layout].shift_col,bg); // the color of the shift labels (dark keys)
  if (c==3 && h>=30) // shift DEL: Clear
    offset_draw_string(0,0,x+3,y+2,"Clear",scol,bg,8);
  if (c==4 && h>=30) // shift EXE (a long press): Menu
    offset_draw_string(0,0,x+3,y+2,"Menu",scol,bg,8);
}
static void hw_draw_pad(){
  const int y0=LCD_HEIGHT_PX,h=hw_band_h(),w=hw_pad_w();
  os_fill_rect_nock(0,y0,w,h,0xF79E);
  for (int x=4;x<w-4;x+=6) // the baseline, dotted
    os_fill_rect_nock(x,y0+h*3/4,3,1,0xC618);
  os_fill_rect_nock(0,y0,w,1,0x8410);
}
static void hw_draw_band(){
  hw_draw_pad();
  for (int c=0;c<9;++c)
    hw_draw_cell(c,0);
}
// a thick segment of ink, clipped to the pad
static void hw_ink_line(int xa,int ya,int xb,int yb){
  const int w=hw_pad_w(),h=hw_band_h(),y0=LCD_HEIGHT_PX;
  int dx=abs(xb-xa),dy=abs(yb-ya),n=dx>dy?dx:dy;
  for (int i=0;i<=n;++i){
    int x=n?xa+(xb-xa)*i/n:xa,y=n?ya+(yb-ya)*i/n:ya;
    if (x>=1 && x<w-2 && y>=2 && y<h-2)
      os_fill_rect_nock(x-1,y0+y-1,3,3,0x0010);
  }
}
static void hw_push(int k){
  if (hw_qn<(int)(sizeof(hw_q)/sizeof(hw_q[0]))) hw_q[hw_qn++]=k;
}
// the text or key of a label, pushed; returns the number of DEL that would remove it
static const char * hw_text(int label){
  const char * s=hw_disp(label);
  if (!strcmp(s,"int")) return "integrate(";
  if (!strcmp(s,"sum")) return "sum(";
  return s;
}
static int hw_output(int label,int push){
  const char * s=hw_text(label);
  int key=0;
  if (!strcmp(s,"sqrt")) key=KEY_CHAR_ROOT;
  else if (!strcmp(s,"pi")) key=KEY_CHAR_PI;
  if (key || (sdk_hw_text_keys && s[1])){ // a key, or the text as one key (KEY_HW_TEXT)
    if (push) hw_push(key?key:-1-label);
    return 1;
  }
  if (push)
    for (const char * p=s;*p;++p) hw_push((unsigned char)*p);
  return strlen(s);
}
// 'A'..'Z' -> the small letter, 0 otherwise
static int hw_cap(int label){
  const char * s=hw_label(label);
  return s[0]>='A' && s[0]<='Z' && !s[1]?s[0]-'A'+'a':0;
}
static int hw_small(int label){
  const char * s=hw_label(label);
  return s[0]>='a' && s[0]<='z' && !s[1]?s[0]:0;
}
// the HW_NCAND best candidates of hw_cur. Capital and small letters of the same shape (C c, O o...,
// or near): the small one first, unless shift (hw_upper): then the capitals first
static int hw_sort_case(int * cand){
  enum { N=8 };
  int l[N];
  float d[N];
  int n=hw_recognize(&hw_cur,l,d,N);
  if (hw_upper){ // capitals first, otherwise the order kept
    int k=0;
    for (int pass=0;pass<2;++pass){
      for (int i=0;i<n && k<HW_NCAND;++i){
        if ((hw_cap(l[i])!=0)==(pass==0))
          cand[k++]=l[i];
      }
    }
    return k;
  }
  for (int i=0;i<n;++i){ // a capital just before its small letter of the same shape: swapped
    const int c=hw_cap(l[i]);
    if (!c) continue;
    int j=0;
    while (j<n && hw_small(l[j])!=c)
      ++j;
    if (j==n && strchr("cosvwxz",c)){ // the same shape (but not the same proportions): the small one added
      char sm[2]={(char)c,0};
      if (n==N) --n;
      for (int k=n;k>i;--k){
        l[k]=l[k-1];
        d[k]=d[k-1];
      }
      l[i]=hw_label_index(sm);
      ++n;
      continue;
    }
    for (j=i+1;j<n;++j){
      if (hw_small(l[j])==c && (strchr("cosvwxz",c) || d[j]<=d[i]*1.15f+1e-6f)){
        const int t=l[j];
        const float e=d[j];
        for (int k=j;k>i;--k){
          l[k]=l[k-1];
          d[k]=d[k-1];
        }
        l[i]=t;
        d[i]=e;
        break;
      }
    }
  }
  if (n>HW_NCAND) n=HW_NCAND;
  for (int i=0;i<n;++i)
    cand[i]=l[i];
  return n;
}
// recognition of the character written, its best candidate sent
static void hw_finish(){
  hw_pend=0;
  if (!hw_cur.n) return;
  hw_upper=prime_shift; // shift (its key in the row below): a capital letter, shift used
  if (prime_shift){
    prime_shift=0;
    draw_g2_keyboard(buffer);
  }
  const int w=hw_x1-hw_x0,h=hw_y1-hw_y0,m=w>h?w:h,bh=hw_band_h();
  int sx=hw_cur.x[0],ex=hw_cur.x[hw_cur.n-1];
  hw_ncand=0;
  if (m<=6){ // a dot
    hw_cand[0]=-3;
    hw_ncand=1;
  }
  else if (hw_cur.nstrokes==1 && w>hw_pad_w()*2/5 && h*4<w && ex<sx){ // a long stroke to the left: DEL
    hw_push(KEY_CTRL_DEL);
  }
  else {
    hw_ncand=hw_sort_case(hw_cand);
    if (hw_ncand && m<bh/4){ // small: a comma rather than ) / 1
      const char * s=hw_label(hw_cand[0]);
      if (!strcmp(s,")") || !strcmp(s,"/") || !strcmp(s,"1") || !strcmp(s,"l") || !strcmp(s,"(")){
        hw_cand[2]=hw_cand[1];
        hw_cand[1]=hw_cand[0];
        hw_cand[0]=-2;
        if (hw_ncand<3) ++hw_ncand;
      }
    }
  }
  if (hw_upper){ // no capital proposed: the small letter in capital
    const char * s=hw_ncand?hw_label(hw_cand[0]):"";
    hw_upper=s[0]>='a' && s[0]<='z' && !s[1];
  }
  if (hw_ncand)
    hw_output(hw_cand[0],1);
  hw_last=hw_cur;
  hw_ink_clear(&hw_cur);
  hw_draw_band();
  sync_screen();
}
// another candidate: the sent one removed, this one sent, the drawing learnt
static void hw_choose(int c){
  if (c<=0 || c>=hw_ncand) return;
  const int n=hw_output(hw_cand[0],0);
  for (int i=0;i<n;++i)
    hw_push(KEY_CTRL_DEL);
  const int l=hw_cand[c];
  hw_cand[c]=hw_cand[0];
  hw_cand[0]=l;
  hw_output(l,1);
  if (l>=0){
    hw_learn(&hw_last,l);
    hw_user_save_all();
  }
}
// a key of the band; 0 if DEL only erased the drawing not yet recognized
static int hw_key(int c){
  static const int keys[]={KEY_CTRL_DEL,KEY_CTRL_EXE,KEY_CTRL_LEFT,KEY_CTRL_RIGHT,KEY_CTRL_UP,KEY_CTRL_DOWN};
  if (c==4 && prime_shift && !hw_cur.n){ // shift EXE: Menu (the File menu)
    prime_shift=0;
    draw_g2_keyboard(buffer);
    hw_push(KEY_CTRL_MENU);
    hw_draw_band();
    sync_screen();
    return 1;
  }
  if (c==3 && prime_shift && !hw_cur.n){ // shift DEL: Clear
    prime_shift=0;
    draw_g2_keyboard(buffer);
    hw_push(KEY_CTRL_AC);
    hw_draw_band();
    sync_screen();
    return 1;
  }
  const int erase=c==3 && hw_cur.n;
  if (erase){
    hw_ink_clear(&hw_cur);
    hw_pen=hw_pend=0;
  }
  if (hw_pend) hw_finish(); // the character written first
  hw_ncand=0;
  if (!erase) hw_push(keys[c-3]);
  hw_draw_band();
  sync_screen();
  return !erase;
}
// a mouse event (0 down, 1 move, 2 up) at window (x,y): 1 if it is the band's
static int hw_mouse(int type,int x,int y){
  if (!hw_active()) return 0;
  const int by=y-LCD_HEIGHT_PX,bh=hw_band_h();
  if (type==1){
    if (hw_cell>=0){ // a key held: out of it, it does not repeat
      if (hw_rep && (by<0 || by>=bh || hw_cell_at(x,by)!=hw_cell)) hw_rep=0;
      return 1;
    }
    if (!hw_pen) return 0;
    hw_ink_add(&hw_cur,x,by,0);
    hw_ink_line(hw_lastx,hw_lasty,x,by);
    hw_lastx=x; hw_lasty=by;
    if (x<hw_x0) hw_x0=x;
    if (x>hw_x1) hw_x1=x;
    if (by<hw_y0) hw_y0=by;
    if (by>hw_y1) hw_y1=by;
    sync_screen();
    return 1;
  }
  if (type==2){
    if (hw_pen){
      hw_pen=0;
      hw_up_time=SDL_GetTicks();
      hw_pend=1;
      return 1;
    }
    if (hw_cell<0) return by>=0 && by<bh;
    const int c=hw_cell;
    hw_cell=-1;
    hw_rep=0;
    hw_draw_cell(c,0);
    if (!hw_repeats(c) && by>=0 && by<bh && hw_cell_at(x,by)==c){
      if (c<3) hw_choose(c);
      else {
        if (c==4 && !hw_cur.n && SDL_GetTicks()-hw_cell_time>=LONG_PRESS) prime_shift=1; // EXE held: Menu
        hw_key(c);
      }
      hw_draw_band();
    }
    sync_screen();
    return 1;
  }
  if (by<0 || by>=bh) return 0;
  const int c=hw_cell_at(x,by);
  if (c>=0){
    hw_cell=c;
    hw_cell_time=SDL_GetTicks();
    if (hw_repeats(c)){ // at once, then repeated while held
      hw_rep=hw_key(c);
      hw_rep_time=SDL_GetTicks()+400;
    }
    hw_draw_cell(c,1);
    sync_screen();
    return 1;
  }
  if (hw_cur.n && x>hw_x1+bh/4) // right of the character: a new one
    hw_finish();
  if (!hw_cur.n){
    hw_x0=hw_x1=x;
    hw_y0=hw_y1=by;
    hw_draw_pad();
    hw_ncand=0;
    for (int i=0;i<3;++i)
      hw_draw_cell(i,0);
  }
  else { // another stroke: its start in the box (a tap: the 2nd point of :)
    if (x<hw_x0) hw_x0=x;
    if (x>hw_x1) hw_x1=x;
    if (by<hw_y0) hw_y0=by;
    if (by>hw_y1) hw_y1=by;
  }
  hw_ink_add(&hw_cur,x,by,1);
  hw_pen=1;
  hw_lastx=x; hw_lasty=by;
  hw_ink_line(x,by,x,by);
  sync_screen();
  return 1;
}
// a key of the band held: repeated (its key queued for hw_next); 1 if it was. Called after the
// events are read: the release first (a slow screen, Firefox: a key repeated at each call
// otherwise, the release never read, the key held for ever)
static int hw_repeat(){
  if (hw_rep && hw_cell>=0 && hw_qpos==hw_qn && (int)(SDL_GetTicks()-hw_rep_time)>=0){
    hw_rep_time=SDL_GetTicks()+80;
    hw_key(hw_cell);
    hw_draw_cell(hw_cell,1);
    sync_screen();
    hw_rep_time=SDL_GetTicks()+80; // (after the screen drawn: room for the events)
    return 1;
  }
  return 0;
}
// a key from the band, or -1 (the character recognized after a pause)
static int hw_next(){
  if (!hw_active() && (hw_pen || hw_pend || hw_cur.n)){ // the keyboard shown again
    hw_pen=hw_pend=0;
    hw_ink_clear(&hw_cur);
  }
  if (hw_pend && !hw_pen && SDL_GetTicks()-hw_up_time>=HW_DELAY)
    hw_finish();
  if (hw_qpos<hw_qn){
    int k=hw_q[hw_qpos++];
    if (hw_qpos==hw_qn) hw_qpos=hw_qn=0;
    if (k<0){
      hw_text_cur=hw_text(-1-k);
      k=KEY_HW_TEXT;
    }
    return k;
  }
  return -1;
}
#endif

/* ===== Layout persistence ===== */
#ifdef __EMSCRIPTEN__
EM_JS(int, sdk_js_layout_load, (), {
  try {
    var v=localStorage.getItem("k_csdk_layout");
    return v===null?-1:parseInt(v);
  } catch(e) {
    return -1;
  }
});
EM_JS(void, sdk_js_layout_save, (int l), {
  try {
    localStorage.setItem("k_csdk_layout",""+l);
  } catch(e) {}
});
EM_JS(int, sdk_js_hidden_load, (), {
  try {
    return localStorage.getItem("k_csdk_kbd_hidden")==="1"?1:0;
  } catch(e) {
    return 0;
  }
});
EM_JS(void, sdk_js_hidden_save, (int h), {
  try {
    localStorage.setItem("k_csdk_kbd_hidden",h?"1":"0");
  } catch(e) {}
});
// the alphabetic keyboard (AZERTY) shown in place of the calculator's
EM_JS(int, sdk_js_azerty_load, (), {
  try {
    return localStorage.getItem("k_csdk_azerty")==="1"?1:0;
  } catch(e) {
    return 0;
  }
});
EM_JS(void, sdk_js_azerty_save, (int h), {
  try {
    localStorage.setItem("k_csdk_azerty",h?"1":"0");
  } catch(e) {}
});
// "Bottom row only" chosen in the menu of the keyboards (in place of a calculator)
EM_JS(int, sdk_js_rowonly_load, (), {
  try {
    return localStorage.getItem("k_csdk_rowonly")==="1"?1:0;
  } catch(e) {
    return 0;
  }
});
EM_JS(void, sdk_js_rowonly_save, (int h), {
  try {
    localStorage.setItem("k_csdk_rowonly",h?"1":"0");
  } catch(e) {}
});
// the handwriting band: saved choice, else on for a touch screen
EM_JS(int, sdk_js_hw_load, (), {
  try {
    var v=localStorage.getItem("k_csdk_hw");
    if (v!==null) return v==="1"?1:0;
  } catch(e) {}
  return navigator.maxTouchPoints>0?1:0;
});
EM_JS(void, sdk_js_hw_save, (int h), {
  try {
    localStorage.setItem("k_csdk_hw",h?"1":"0");
  } catch(e) {}
});
// the user's handwriting samples (ASCII text)
EM_JS(int, sdk_js_hw_samples_load, (char * buf,int cap), {
  var s="";
  try { s=localStorage.getItem("k_csdk_hw_samples")||""; } catch(e) {}
  if (s.length+1>cap) return -1;
  for (var i=0;i<s.length;++i) HEAPU8[buf+i]=s.charCodeAt(i)&0x7f;
  HEAPU8[buf+s.length]=0;
  return s.length;
});
EM_JS(void, sdk_js_hw_samples_save, (const char * s_), {
  var s=new TextDecoder().decode(HEAPU8.subarray(s_,HEAPU8.indexOf(0,s_)));
  try { localStorage.setItem("k_csdk_hw_samples",s); } catch(e) {}
});
#else
static const char * layout_filename(){
  static char buf[1024];
  const char * home=getenv("HOME");
  snprintf(buf,sizeof(buf),"%s/.k_csdk_layout",home?home:".");
  return buf;
}
#endif

#ifndef TARGET_ARM
// the user's handwriting samples: ~/.k_csdk_hw, or the browser's storage
static void hw_user_save_all(){
  const int n=hw_user_save(0,0)+1;
  char * buf=(char *)malloc(n);
  if (!buf) return;
  hw_user_save(buf,n);
#ifdef __EMSCRIPTEN__
  sdk_js_hw_samples_save(buf);
#else
  char name[1024];
  const char * home=getenv("HOME");
  snprintf(name,sizeof(name),"%s/.k_csdk_hw",home?home:".");
  FILE * f=fopen(name,"w");
  if (f){
    fputs(buf,f);
    fclose(f);
  }
#endif
  free(buf);
}
static void hw_user_load_all(){
  const int cap=1<<17;
  char * buf=(char *)malloc(cap);
  if (!buf) return;
  buf[0]=0;
#ifdef __EMSCRIPTEN__
  if (sdk_js_hw_samples_load(buf,cap)<0) buf[0]=0;
#else
  char name[1024];
  const char * home=getenv("HOME");
  snprintf(name,sizeof(name),"%s/.k_csdk_hw",home?home:".");
  FILE * f=fopen(name,"r");
  if (f){
    size_t n=fread(buf,1,cap-1,f);
    buf[n]=0;
    fclose(f);
  }
#endif
  hw_user_load(buf);
  free(buf);
}
#endif

static int kbd_first_run=0; // no saved layout: the layout menu is shown at startup

static void kbd_layout_load(){
  int l=-1,h=0,hw=0,az=0;
#ifdef __EMSCRIPTEN__
  l=sdk_js_layout_load();
  h=sdk_js_hidden_load();
  hw=sdk_js_hw_load();
  az=sdk_js_azerty_load();
  kbd_rowonly=sdk_js_rowonly_load();
#else
  FILE * f=fopen(layout_filename(),"r");
  if (f){
    if (fscanf(f,"%d",&l)!=1) l=-1;
    else if (fscanf(f,"%d",&h)!=1) h=0;
    else if (fscanf(f,"%d",&hw)!=1) hw=0;
    else if (fscanf(f,"%d",&az)!=1) az=0;
    else if (fscanf(f,"%d",&kbd_rowonly)!=1) kbd_rowonly=0;
    fclose(f);
  }
#endif
#ifndef TARGET_ARM
  hw_on=hw?1:0;
  hw_user_load_all();
#else
  (void)hw;
#endif
  if (l>=0 && l<KBD_NLAYOUTS)
    kbd_layout=l;
  else
    kbd_first_run=1;
#ifndef TARGET_ARM
  kbd_hidden=h?1:0;
  kbd_azerty=az?1:0;
  sdk_lcd_height=kbd_hidden?hidden_lcd_height():shown_lcd_height();
#endif
}

static void kbd_layout_save(){
#ifdef __EMSCRIPTEN__
  sdk_js_layout_save(kbd_layout);
  sdk_js_hidden_save(kbd_hidden);
  sdk_js_hw_save(hw_on);
  sdk_js_azerty_save(kbd_azerty);
  sdk_js_rowonly_save(kbd_rowonly);
#elif !defined TARGET_ARM
  FILE * f=fopen(layout_filename(),"w");
  if (f){
    fprintf(f,"%d %d %d %d %d\n",kbd_layout,kbd_hidden,hw_on,kbd_azerty,kbd_rowonly);
    fclose(f);
  }
#endif
}

int sdk_keyboard_hidden(void){
  return kbd_hidden;
}

// LCD_HEIGHT_PX after a change of the keyboard (hidden, layout): the new screen rows white
static void kbd_lcd_update(){
#ifndef TARGET_ARM
  const int old=sdk_lcd_height;
  sdk_lcd_height=kbd_hidden?hidden_lcd_height():shown_lcd_height();
  if (buffer && sdk_lcd_height>old) // the app should redraw them
    os_fill_rect_nock(0,old,LCD_WIDTH_PX,sdk_lcd_height-old,SDK_WHITE);
#endif
}

void sdk_set_keyboard_hidden(int hidden){
  hidden=hidden?1:0;
  if (hidden==kbd_hidden) return;
  kbd_hidden=hidden;
  kbd_layout_save();
#ifndef TARGET_ARM
  kbd_lcd_update();
  printf("virtual keyboard %s, LCD_HEIGHT_PX=%d\n",hidden?"hidden":"shown",sdk_lcd_height);
  if (buffer){
    draw_g2_keyboard(buffer);
    sync_screen();
  }
#endif
}

// the alphabetic keyboard (AZERTY) in place of the calculator's (the keyboard shown)
void sdk_set_keyboard_azerty(int on){
  on=on?1:0;
  if (on==kbd_azerty) return;
  kbd_azerty=on;
  kbd_layout_save();
#ifndef TARGET_ARM
  kbd_lcd_update(); // (a split keyboard: another height)
  if (buffer && !kbd_hidden){
    draw_g2_keyboard(buffer);
    sync_screen();
  }
#endif
}
int sdk_keyboard_azerty(void){
  return kbd_azerty;
}

int sdk_handwriting(void){
#ifndef TARGET_ARM
  return hw_on;
#else
  return 0;
#endif
}

// the handwriting band (it is shown with the keyboard hidden: on hides the keyboard)
void sdk_set_handwriting(int on){
#ifndef TARGET_ARM
  on=on?1:0;
  if (on==hw_on && (!on || kbd_hidden)) return;
  hw_on=on;
  hw_ink_clear(&hw_cur);
  hw_pen=hw_pend=hw_ncand=0;
  if (!kbd_hidden){
    if (on) sdk_set_keyboard_hidden(1);
    else kbd_layout_save();
    return;
  }
  kbd_layout_save();
  const int old=sdk_lcd_height;
  sdk_lcd_height=hidden_lcd_height();
  printf("handwriting %s, LCD_HEIGHT_PX=%d\n",on?"on":"off",sdk_lcd_height);
  if (buffer){
    if (sdk_lcd_height>old) // the new screen rows, the app should redraw
      os_fill_rect_nock(0,old,LCD_WIDTH_PX,sdk_lcd_height-old,SDK_WHITE);
    draw_g2_keyboard(buffer);
    sync_screen();
  }
#else
  (void)on;
#endif
}

void sdk_set_keyboard_layout(int layout){
  if (layout<0 || layout>=KBD_NLAYOUTS) return;
  kbd_layout=layout;
  kbd_layout_save();
  printf("keyboard layout: %s\n",sdk_keyboard_layout_name(layout));
#ifndef TARGET_ARM
  kbd_lcd_update(); // a Casio keyboard: a taller screen
  if (buffer){
    draw_g2_keyboard(buffer);
    sync_screen();
  }
#endif
}

/* ===== System clipboard ===== */
const char * (*sdk_copy_handler)(void)=0;
int (*sdk_paste_handler)(const char * s)=0;
int (*sdk_program_handler)(const char * s)=0;
static char * clip_internal=0; // last text copied (fallback if no system clipboard)
static char * clip_buf=0; // returned by sdk_clipboard_get
static int copy_key_pending=0; // Copy key pressed: on the web, show a dialog if the browser refuses

static void set_internal(const char * s){
  free(clip_internal);
  clip_internal=strdup(s);
}

#ifdef __EMSCRIPTEN__
// dialog fallback when the browser refuses clipboard access (permissions, no user gesture...)
// key events must not reach SDL (it calls preventDefault on keydown)
EM_JS(void, sdk_js_clip_init, (), {
  if (Module.sdk_dialog) return;
  Module.sdk_dialog=function(msg,text,paste){
    return new Promise(function(resolve){
      var ov=document.createElement("div");
      ov.style.cssText="position:fixed;left:0;top:0;width:100%;height:100%;background:rgba(0,0,0,0.6);z-index:1000;display:flex;align-items:center;justify-content:center";
      var box=document.createElement("div");
      box.style.cssText="background:#fff;padding:10px;border-radius:6px;width:90%;max-width:480px;font-family:sans-serif";
      var p=document.createElement("div");
      p.textContent=msg;
      var ta=document.createElement("textarea");
      ta.rows=8;
      ta.style.cssText="width:100%;box-sizing:border-box;margin:6px 0";
      ta.value=text;
      var ok=document.createElement("button");
      ok.textContent=paste?"OK":"Close";
      var cancel=document.createElement("button");
      cancel.textContent="Cancel";
      box.appendChild(p);
      box.appendChild(ta);
      box.appendChild(ok);
      if (paste) box.appendChild(cancel);
      ov.appendChild(box);
      ["keydown","keyup","keypress","mousedown","mouseup","mousemove","touchstart","touchend","touchmove"].forEach(function(t){
        ov.addEventListener(t,function(e){ e.stopPropagation(); },false);
      });
      function close(v){
        document.body.removeChild(ov);
        resolve(v);
      }
      ok.onclick=function(){ close(paste?ta.value:null); };
      cancel.onclick=function(){ close(null); };
      document.body.appendChild(ov);
      ta.focus();
      if (!paste) ta.select();
    });
  };
});

EM_ASYNC_JS(int, sdk_js_clip_read, (), {
  var text=null;
  try {
    if (navigator.clipboard && navigator.clipboard.readText)
      text=await navigator.clipboard.readText();
  } catch(e) {
    console.log("clipboard readText: "+e);
    text=null;
  }
  if (text===null)
    text=await Module.sdk_dialog("Paste text here (Ctrl+V), then OK","",true);
  if (!text) return 0;
  Module.sdk_clip_bytes=new TextEncoder().encode(text);
  return Module.sdk_clip_bytes.length;
});

EM_JS(void, sdk_js_clip_fetch, (char * buf, int len), {
  HEAPU8.set(Module.sdk_clip_bytes.subarray(0,len),buf);
  HEAPU8[buf+len]=0;
  Module.sdk_clip_bytes=null;
});

EM_ASYNC_JS(int, sdk_js_clip_write, (const char * s, int len, int dialog), {
  var text=new TextDecoder().decode(HEAPU8.slice(s,s+len));
  try {
    await navigator.clipboard.writeText(text);
    return 1;
  } catch(e) {
    console.log("clipboard writeText: "+e);
  }
  if (!dialog) return 0;
  await Module.sdk_dialog("Copy this text (Ctrl+C)",text,false);
  return 1;
});

int sdk_clipboard_set(const char * s){
  if (!s) return 0;
  set_internal(s);
  sdk_js_clip_init();
  int dialog=copy_key_pending;
  copy_key_pending=0;
  return sdk_js_clip_write(s,strlen(s),dialog);
}

const char * sdk_clipboard_get(void){
  sdk_js_clip_init();
  int len=sdk_js_clip_read();
  if (len<=0) return 0;
  free(clip_buf);
  clip_buf=malloc(len+1);
  if (!clip_buf) return 0;
  sdk_js_clip_fetch(clip_buf,len);
  return clip_buf;
}

#elif defined SDL2

int sdk_clipboard_set(const char * s){
  if (!s) return 0;
  set_internal(s);
  return SDL_SetClipboardText(s)==0;
}

const char * sdk_clipboard_get(void){
  if (!SDL_HasClipboardText()) return clip_internal;
  char * s=SDL_GetClipboardText();
  if (!s) return clip_internal;
  free(clip_buf);
  clip_buf=strdup(s);
  SDL_free(s);
  return clip_buf;
}

#elif defined TARGET_ARM

int sdk_clipboard_set(const char * s){
  if (!s) return 0;
  set_internal(s);
  return 1;
}

const char * sdk_clipboard_get(void){
  return clip_internal;
}

#else // host with SDL 1.2: external tools

static int run_cmd_write(const char * cmd,const char * s){
  FILE * f=popen(cmd,"w");
  if (!f) return 0;
  fwrite(s,1,strlen(s),f);
  return pclose(f)==0;
}

static char * run_cmd_read(const char * cmd){
  FILE * f=popen(cmd,"r");
  if (!f) return 0;
  size_t n=0,cap=1024;
  char * res=malloc(cap);
  for (;res;){
    if (n+512>cap){
      cap*=2;
      char * r=realloc(res,cap);
      if (!r){ free(res); res=0; break; }
      res=r;
    }
    size_t m=fread(res+n,1,cap-n-1,f);
    if (m==0) break;
    n+=m;
  }
  int status=pclose(f);
  if (res) res[n]=0;
  if (status!=0 || !res || n==0){
    free(res);
    return 0;
  }
  return res;
}

int sdk_clipboard_set(const char * s){
  if (!s) return 0;
  set_internal(s);
#ifdef __APPLE__
  return run_cmd_write("pbcopy",s);
#else
  if (getenv("WAYLAND_DISPLAY") && run_cmd_write("wl-copy 2>/dev/null",s)) return 1;
  if (run_cmd_write("xclip -selection clipboard -i 2>/dev/null",s)) return 1;
  if (run_cmd_write("xsel -b -i 2>/dev/null",s)) return 1;
  if (getenv("WSL_DISTRO_NAME") && run_cmd_write("clip.exe 2>/dev/null",s)) return 1;
  fprintf(stderr,"sdk_clipboard_set: install xclip, xsel or wl-clipboard\n");
  return 0;
#endif
}

const char * sdk_clipboard_get(void){
  char * r=0;
#ifdef __APPLE__
  r=run_cmd_read("pbpaste");
#else
  if (!r && getenv("WAYLAND_DISPLAY")) r=run_cmd_read("wl-paste -n 2>/dev/null");
  if (!r) r=run_cmd_read("xclip -selection clipboard -o 2>/dev/null");
  if (!r) r=run_cmd_read("xsel -b -o 2>/dev/null");
  if (!r && getenv("WSL_DISTRO_NAME")) r=run_cmd_read("powershell.exe -NoProfile -Command Get-Clipboard 2>/dev/null");
#endif
  if (!r) return clip_internal;
  free(clip_buf);
  clip_buf=r;
  return clip_buf;
}
#endif

/* ===== Paste queue: chars returned one by one by getkey ===== */
static char * paste_q=0;
static int paste_pos=0;

int sdk_paste_pending(void){
  return paste_q?strlen(paste_q+paste_pos):0;
}

void sdk_paste_clear(void){
  free(paste_q);
  paste_q=0;
  paste_pos=0;
}

// returns a key for getkey or 0
static int sdk_paste_text(const char * s);
static int paste_next();
#ifdef __EMSCRIPTEN__
// the texts sent to the calculator by the page: window.khicasInject(text) (e.g. the PDF reader
// beside it); typed like a paste (the app's paste handler, or the chars one by one)
EM_JS(int, sdk_js_inject_get, (char * buf,int cap), {
  var q=window.khicasInjectQueue;
  if (!q || !q.length) return 0;
  var b=new TextEncoder().encode(q[0]);
  if (b.length+1>cap) { q.shift(); return 0; }
  q.shift();
  HEAPU8.set(b,buf);
  HEAPU8[buf+b.length]=0;
  return b.length;
});
// a finger held on the canvas: no menu, no selection, no gesture of the browser (Firefox for
// Android: a long press opens its context menu and cancels the touch: touchcancel, that SDL 1.2
// does not read; the release lost, a key held for ever and the next touches ignored); a
// touchcancel given to SDL as a touchend
EM_JS(void, sdk_js_touch_fix, (), {
  var c=Module.canvas || document.getElementById('canvas');
  if (!c || c.khicasTouchFix) return;
  c.khicasTouchFix=1;
  c.style.touchAction='none';
  c.style.webkitTouchCallout='none';
  c.style.userSelect='none';
  c.style.webkitUserSelect='none';
  c.addEventListener('contextmenu',function(e){ e.preventDefault(); },true);
  c.addEventListener('touchcancel',function(e){
    var ev=new Event('touchend',{ cancelable:true });
    ev.changedTouches=e.changedTouches;
    ev.touches=e.touches;
    c.dispatchEvent(ev);
  },true);
});
EM_JS(void, sdk_js_inject_init, (), {
  if (!window.khicasInject)
    window.khicasInject=function(t){ (window.khicasInjectQueue=window.khicasInjectQueue||[]).push(String(t)); };
});
// a key for getkey, or 0
static int sdk_inject_next(){
  static int init=0;
  if (!init){ init=1; sdk_js_inject_init(); }
  static char buf[32768];
  if (sdk_js_inject_get(buf,sizeof(buf))<=0) return 0;
  int k;
  if (sdk_program_handler && strchr(buf,'\n')){ // several lines: a program
    k=sdk_program_handler(buf);
    if (k>1) return k;
  }
  k=sdk_paste_text(buf);
  if (k) return k;
  k=paste_next();
  return k>0?k:0;
}
#endif

static int sdk_paste_text(const char * s){
  if (!s || !*s) return 0;
  if (sdk_paste_handler){
    int r=sdk_paste_handler(s);
    if (r) return r>1?r:0;
  }
  sdk_paste_clear();
  paste_q=malloc(strlen(s)+1);
  if (!paste_q) return 0;
  int n=0;
  for (;*s;++s){
    unsigned char c=*s;
    if (c=='\t') c=' ';
    if (c=='\n' || (c>=32 && c<127)) // ASCII only, \r skipped
      paste_q[n++]=c;
  }
  paste_q[n]=0;
  if (!n) sdk_paste_clear();
  return 0;
}

static int paste_next(){
  if (!paste_q) return -1;
  int c=(unsigned char)paste_q[paste_pos++];
  if (!paste_q[paste_pos]) sdk_paste_clear();
  return c?c:-1;
}

// returns a key for getkey or 0
static int sdk_paste_action(){
  const char * s=sdk_clipboard_get();
  printf("paste: %d bytes\n",s?(int)strlen(s):0);
  return sdk_paste_text(s);
}

/* ===== Keyboard layout menu (Kbd key) ===== */
static void sdk_sleep(int ms){
#ifdef __EMSCRIPTEN__
  emscripten_sleep(ms);
#else
  SDL_Delay(ms);
#endif
}

// order of the layouts in the menu, then hide/show the keyboard
static const int layout_menu_order[KBD_NLAYOUTS]={KBD_HPPRIME,KBD_NUMWORKS,KBD_CASIO,KBD_GRAPH90,KBD_TI84,KBD_TI83};
#ifdef TARGET_ARM
#define LAYOUT_MENU_N (KBD_NLAYOUTS+2)
#else
#define LAYOUT_MENU_N (KBD_NLAYOUTS+4)
#endif
#define LAYOUT_MENU_HIDE (-2) // (not on the calculator: the row of the SDK keys only)
#define LAYOUT_MENU_INSTALL (-3)
#define LAYOUT_MENU_HW (-4)
#define LAYOUT_MENU_AZERTY (-5)
// the value of item i of the menu: a layout, hide/show, [handwriting,] install
static int layout_menu_item(int i){
  if (i<KBD_NLAYOUTS) return layout_menu_order[i];
  if (i==KBD_NLAYOUTS) return LAYOUT_MENU_HIDE;
  if (i==LAYOUT_MENU_N-1) return LAYOUT_MENU_INSTALL;
  return i==KBD_NLAYOUTS+1?LAYOUT_MENU_HW:LAYOUT_MENU_AZERTY;
}
static int sdk_french(); // below

// "Install on calculator": the KhiCAS installation page for the current layout
static const char * install_url(int fr){
  switch (kbd_layout){
  case KBD_NUMWORKS:
    return "https://www-fourier.univ-grenoble-alpes.fr/~parisse/numworks/nws.html";
  case KBD_CASIO: case KBD_GRAPH90:
    return fr?"https://www-fourier.univ-grenoble-alpes.fr/~parisse/casio/khicasio.html":"https://www-fourier.univ-grenoble-alpes.fr/~parisse/casio/khicasioen.html";
  case KBD_TI84:
    return "https://www-fourier.univ-grenoble-alpes.fr/~parisse/ti/webinst/index.en.html";
  case KBD_TI83:
    return "https://www-fourier.univ-grenoble-alpes.fr/~parisse/ti/webinst/index.html";
  }
  return fr?"https://www-fourier.univ-grenoble-alpes.fr/~parisse/hpg1/index_fr.html":"https://www-fourier.univ-grenoble-alpes.fr/~parisse/hpg1/index_en.html";
}

#ifdef __EMSCRIPTEN__
// a new tab; if the browser blocks it, a link to click
EM_JS(void, sdk_js_open_url, (const char * url_, const char * label_), {
  var url=new TextDecoder().decode(HEAPU8.subarray(url_,HEAPU8.indexOf(0,url_)));
  var label=new TextDecoder().decode(HEAPU8.subarray(label_,HEAPU8.indexOf(0,label_)));
  var w=null;
  try { w=window.open(url,"_blank"); } catch(e) { w=null; }
  if (w) return;
  var ov=document.createElement("div");
  ov.style.cssText="position:fixed;left:0;top:0;width:100%;height:100%;background:rgba(0,0,0,0.6);z-index:1000;display:flex;align-items:center;justify-content:center";
  var box=document.createElement("div");
  box.style.cssText="background:#fff;padding:12px;border-radius:6px;max-width:90%;font-family:sans-serif;text-align:center";
  var a=document.createElement("a");
  a.href=url; a.target="_blank"; a.textContent=label||url;
  var b=document.createElement("button");
  b.textContent=(navigator.language||"fr").toLowerCase().indexOf("fr")===0?"Fermer":"Close";
  b.style.cssText="display:block;margin:10px auto 0";
  box.appendChild(a); box.appendChild(b); ov.appendChild(box);
  ["keydown","keyup","keypress","mousedown","mouseup","mousemove","touchstart","touchend","touchmove"].forEach(function(t){
    ov.addEventListener(t,function(e){ e.stopPropagation(); },false);
  });
  function close(){ if (ov.parentNode) document.body.removeChild(ov); }
  a.onclick=function(){ setTimeout(close,100); };
  b.onclick=close;
  document.body.appendChild(ov);
});
#endif

// url opened in the browser (a new tab on the web, the browser of the PC for the native app); label:
// the text of the link shown if the browser blocks the tab (web); 0 if it cannot be (the calculator)
int sdk_open_url(const char * url,const char * label){
  printf("open %s\n",url);
#ifdef __EMSCRIPTEN__
  sdk_js_open_url(url,label?label:"");
  return 1;
#elif !defined TARGET_ARM
  (void)label;
  char cmd[1024];
#ifdef _WIN32
  snprintf(cmd,sizeof(cmd),"start \"\" \"%s\"",url);
#elif defined __APPLE__
  snprintf(cmd,sizeof(cmd),"open '%s' >/dev/null 2>&1 &",url);
#else
  if (getenv("WSL_DISTRO_NAME"))
    snprintf(cmd,sizeof(cmd),"(wslview '%s' || cmd.exe /c start '' '%s') >/dev/null 2>&1 &",url,url);
  else
    snprintf(cmd,sizeof(cmd),"xdg-open '%s' >/dev/null 2>&1 &",url);
#endif
  if (system(cmd)!=0){
    printf("could not open the browser\n");
    return 0;
  }
  return 1;
#else
  (void)url; (void)label;
  return 0;
#endif
}

static void sdk_open_install_url(){
  const int fr=sdk_french();
  sdk_open_url(install_url(fr),fr?"Installer KhiCAS sur la calculatrice":"Install KhiCAS on the calculator");
}

int (*sdk_lang_handler)(void)=0;

static int sdk_french(){
  if (sdk_lang_handler)
    return sdk_lang_handler()==1;
  const char * l=getenv("LANG");
  return l && l[0]=='f' && l[1]=='r';
}

static void draw_layout_menu(int x0,int y0,int w,int ih,int fs,int sel){
  const int fr=sdk_french();
  const int n=LAYOUT_MENU_N;
  const int h=(n+1)*ih+4;
  os_fill_rect_nock(x0-2,y0-2,w+4,h+4,SDK_BLACK);
  os_fill_rect_nock(x0,y0,w,h,SDK_WHITE);
  os_fill_rect_nock(x0,y0,w,ih,0x39E7);
  offset_draw_string(0,0,x0+6,y0+(ih-fs)/2,fr?"Clavier (Esc: annuler)":"Keyboard (Esc: cancel)",SDK_WHITE,0x39E7,fs);
  for (int i=0;i<n;++i){
    int y=y0+(i+1)*ih+2;
    int bg=i==sel?0x02D9:SDK_WHITE,fg=i==sel?SDK_WHITE:SDK_BLACK;
    os_fill_rect_nock(x0+2,y,w-4,ih,bg);
    char buf[48];
    if (i<KBD_NLAYOUTS){
      int l=layout_menu_order[i];
      const char * name=sdk_keyboard_layout_name(l);
      if (fr && l==KBD_CASIO) name="Casio fx-CG50 (noir)";
      if (fr && l==KBD_GRAPH90) name="Casio Graph 90+E (blanc)";
      snprintf(buf,sizeof(buf),"%c %s",l==kbd_layout && !kbd_hidden && !kbd_azerty?'*':' ',name); // (*: the keyboard shown)
    }
    else if (i==KBD_NLAYOUTS){
#ifdef TARGET_ARM
      snprintf(buf,sizeof(buf),"  %s",fr?(kbd_hidden?"Afficher le clavier":"Masquer le clavier"):(kbd_hidden?"Show virtual keyboard":"Hide virtual keyboard"));
#else // the keyboard hidden, no handwriting band: the row of the SDK keys only
      snprintf(buf,sizeof(buf),"%c %s",kbd_hidden && !sdk_handwriting()?'*':' ',fr?"Ligne du bas seulement":"Bottom row only");
#endif
    }
    else if (layout_menu_item(i)==LAYOUT_MENU_HW)
      snprintf(buf,sizeof(buf),"%c %s",sdk_handwriting() && kbd_hidden?'*':' ',fr?"Ecriture manuscrite":"Handwriting");
    else if (layout_menu_item(i)==LAYOUT_MENU_AZERTY)
      snprintf(buf,sizeof(buf),"%c %s",kbd_azerty && !kbd_hidden?'*':' ',fr?"Clavier AZERTY":"AZERTY keyboard");
    else
      snprintf(buf,sizeof(buf),"  %s",fr?"Installer sur calculatrice":"Install on calculator");
    offset_draw_string(0,0,x0+4,y+(ih-fs)/2,buf,fg,bg,fs);
  }
  sync_screen();
}

// copy of the screen rows [y,y+h) (the menu may be drawn over the app screen)
static unsigned * save_rows(int y,int h){
  unsigned * res=(unsigned *)malloc(h*LCD_WIDTH_PX*sizeof(unsigned));
  if (!res) return 0;
  unsigned * pixels=(unsigned *)buffer->pixels;
  const int stride=buffer->pitch/4;
  for (int j=0;j<h;++j)
    memcpy(res+j*LCD_WIDTH_PX,pixels+(y+j)*stride,LCD_WIDTH_PX*sizeof(unsigned));
  return res;
}

static void restore_rows(unsigned * saved,int y,int h){
  if (!saved) return;
  unsigned * pixels=(unsigned *)buffer->pixels;
  const int stride=buffer->pitch/4;
  for (int j=0;j<h;++j)
    memcpy(pixels+(y+j)*stride,saved+j*LCD_WIDTH_PX,LCD_WIDTH_PX*sizeof(unsigned));
  free(saved);
}

// modal menu, returns the chosen layout, LAYOUT_MENU_HIDE or -1 (cancel)
static int sdk_layout_menu_(int x0,int y0,int w,int h,int ih,int fs){
  const int n=LAYOUT_MENU_N;
  int sel=0;
  for (int i=0;i<KBD_NLAYOUTS;++i){
    if (layout_menu_order[i]==kbd_layout)
      sel=i;
  }
  draw_layout_menu(x0,y0,w,ih,fs,sel);
  for (;;){
    SDL_Event ev;
    int redraw=0;
    while (SDL_PollEvent(&ev)){
      if (ev.type==SDL_QUIT){
        SDL_PushEvent(&ev); // for getkey
        return -1;
      }
      if (ev.type==SDL_MOUSEMOTION || ev.type==SDL_MOUSEBUTTONUP){
        int x=(ev.type==SDL_MOUSEMOTION?ev.motion.x:ev.button.x)/sdl_scale;
        int y=(ev.type==SDL_MOUSEMOTION?ev.motion.y:ev.button.y)/sdl_scale;
        int i=(y-y0-2)/ih-1;
        int inside=x>=x0 && x<x0+w && y>=y0+ih+2 && i>=0 && i<n;
        if (ev.type==SDL_MOUSEBUTTONUP){
          if (inside)
            return layout_menu_item(i);
          if (x<x0 || x>=x0+w || y<y0 || y>=y0+h)
            return -1; // click outside the menu
        }
        else if (inside && i!=sel){
          sel=i;
          redraw=1;
        }
      }
      if (ev.type==SDL_KEYDOWN){
        int k=ev.key.keysym.sym;
        if (k==SDLK_UP){
          sel=(sel+n-1)%n;
          redraw=1;
        }
        else if (k==SDLK_DOWN){
          sel=(sel+1)%n;
          redraw=1;
        }
        else if (k==SDLK_RETURN || k==SDLK_KP_ENTER)
          return layout_menu_item(sel);
        else if (k==SDLK_ESCAPE || k==SDLK_BACKSPACE)
          return -1;
      }
    }
    if (redraw)
      draw_layout_menu(x0,y0,w,ih,fs,sel);
    sdk_sleep(20);
  }
}

static int sdk_layout_menu(){
  const int n=LAYOUT_MENU_N;
  const int ih=compact_keyboard?20:28,fs=compact_keyboard?14:16;
  const int w=compact_keyboard?220:250,h=(n+1)*ih+4;
  const int total=win_h();
  // centered over the keyboard, or at the bottom of the screen if the keyboard is hidden
  int y0=kbd_hidden?LCD_HEIGHT_PX-h-4:LCD_HEIGHT_PX+(kbd_area_h()-h)/2;
  if (y0+h+2>total) y0=total-h-2; // a smaller keyboard (Casio, split): in the window
  if (y0<2) y0=2;
  const int x0=(LCD_WIDTH_PX-w)/2;
  const int sy=y0-2,sh=h+4<total-sy?h+4:total-sy;
  unsigned * saved=save_rows(sy,sh);
  int res=sdk_layout_menu_(x0,y0,w,h,ih,fs);
  restore_rows(saved,sy,sh);
  sync_screen();
  return res;
}

// first start of the simulator: choice of the keyboard (default TI-84, Numworks in French),
// then how to change it later
static void sdk_first_run(){
  kbd_first_run=0;
  kbd_layout=sdk_french()?KBD_NUMWORKS:KBD_TI84;
  kbd_lcd_update();
  os_fill_rect_nock(0,0,LCD_WIDTH_PX,LCD_HEIGHT_PX,SDK_WHITE);
  draw_g2_keyboard(buffer);
  sync_screen();
  int l=sdk_layout_menu();
  if (l>=0 && l<KBD_NLAYOUTS){
    kbd_layout=l;
    kbd_lcd_update();
  }
  kbd_layout_save();
  if (l==LAYOUT_MENU_INSTALL)
    sdk_open_install_url();
  if (l==LAYOUT_MENU_HIDE || l==LAYOUT_MENU_HW){
    kbd_layout=sdk_french()?KBD_NUMWORKS:KBD_TI84;
    kbd_lcd_update();
    if (l==LAYOUT_MENU_HW) sdk_set_handwriting(1);
    else {
#ifndef TARGET_ARM
      hw_on=0; // the row of the SDK keys only
#endif
      sdk_set_keyboard_hidden(1);
    }
  }
  else if (l==LAYOUT_MENU_AZERTY){
    kbd_layout=sdk_french()?KBD_NUMWORKS:KBD_TI84;
    sdk_set_keyboard_azerty(1);
  }
  else {
    draw_g2_keyboard(buffer);
    sync_screen();
  }
  // the message, over the screen
  const int fr=sdk_french();
  const char * msg[4]={fr?"Pour changer de clavier plus tard,":"To change the keyboard later,",
                       fr?"cliquez sur Shift puis sur Kbd":"click Shift, then Kbd",
                       fr?"(en bas a droite).":"(at the bottom right).",
                       fr?"(touche ou clic pour continuer)":"(press a key or click)"};
  const int w=300,h=4*20+12,x0=(LCD_WIDTH_PX-w)/2,y0=(VIR_LCD_PIX_H-h)/2;
  os_fill_rect_nock(x0-2,y0-2,w+4,h+4,SDK_BLACK);
  os_fill_rect_nock(x0,y0,w,h,SDK_WHITE);
  for (int i=0;i<4;++i)
    offset_draw_string(0,0,x0+(w-7*(int)strlen(msg[i]))/2,y0+6+20*i,msg[i],i==3?0x7BEF:SDK_BLACK,SDK_WHITE,14);
  sync_screen();
  for (;;){
    SDL_Event ev;
    int done=0;
    while (SDL_PollEvent(&ev)){
      if (ev.type==SDL_QUIT){
        SDL_PushEvent(&ev);
        done=1;
      }
      if (ev.type==SDL_KEYDOWN || ev.type==SDL_MOUSEBUTTONUP)
        done=1;
    }
    if (done)
      break;
    sdk_sleep(20);
  }
  os_fill_rect_nock(x0-2,y0-2,w+4,h+4,SDK_WHITE);
  sync_screen();
}

// returns a key for getkey or 0
static int sdk_layout_action(){
  int l=sdk_layout_menu();
  if (l==LAYOUT_MENU_INSTALL){
    sdk_open_install_url();
    return 0;
  }
  if (l==LAYOUT_MENU_HIDE){
#ifndef TARGET_ARM
    // the row of the SDK keys only: the keyboard hidden, no handwriting band (as a calculator
    // without keyboard: the Kbd key shows it, handwriting, the alphabetic keyboard)
    kbd_rowonly=1;
    if (kbd_azerty) kbd_azerty=0;
    if (kbd_hidden){
      kbd_layout_save();
      if (hw_on) sdk_set_handwriting(0);
      return KEY_CTRL_NOP;
    }
    if (hw_on){
      hw_on=0;
      hw_ink_clear(&hw_cur);
      hw_pen=hw_pend=hw_ncand=0;
    }
    sdk_set_keyboard_hidden(1);
#else
    sdk_set_keyboard_hidden(!kbd_hidden);
#endif
    return KEY_CTRL_NOP; // the app should redraw its screen (LCD_HEIGHT_PX changed)
  }
  if (l==LAYOUT_MENU_AZERTY){ // the alphabetic keyboard, shown
    if (kbd_hidden){
      kbd_azerty=1; // (saved by sdk_set_keyboard_hidden)
      sdk_set_keyboard_hidden(0);
    }
    else
      sdk_set_keyboard_azerty(1);
    return KEY_CTRL_NOP;
  }
  if (l==LAYOUT_MENU_HW){ // on (the keyboard hidden), or off if it is shown
    sdk_set_handwriting(!(sdk_handwriting() && kbd_hidden));
    return KEY_CTRL_NOP;
  }
  int changed=l>=0 && (l!=kbd_layout || kbd_azerty);
  if (l>=0 && (kbd_azerty || kbd_rowonly)){ // a calculator's keyboard chosen: in place of the alphabetic one, of the bottom row only
    changed=1;
    kbd_azerty=0;
    kbd_rowonly=0;
  }
  if (changed)
    sdk_set_keyboard_layout(l);
  if (l>=0 && kbd_hidden){ // a layout chosen: the keyboard is shown
    sdk_set_keyboard_hidden(0);
    return KEY_CTRL_NOP;
  }
  return changed?KEY_CTRL_NOP:0; // the app redraws its screen (menu line of the layout)
}

// returns a key for getkey, or 0
static int sdk_copy_action(){
  copy_key_pending=1;
  if (!sdk_copy_handler)
    return KEY_CTRL_CLIP; // the app should call sdk_clipboard_set
  const char * s=sdk_copy_handler();
  if (s && *s){
    int ok=sdk_clipboard_set(s);
    printf("copy: %d bytes %s\n",(int)strlen(s),ok?"":"(failed)");
  }
  copy_key_pending=0;
  return 0;
}

// the link of the session shared: the share menu (web), or the clipboard
#ifdef __EMSCRIPTEN__
EM_JS(int, sdk_js_share, (const char * title,const char * url), {
  var t=UTF8ToString(title),u=UTF8ToString(url);
  if (navigator.share){ navigator.share({title:t,url:u}).catch(function(e){}); return 1; }
  if (navigator.clipboard){ navigator.clipboard.writeText(u); return 2; }
  return 0;
});
#endif
int sdk_share_url(const char * title,const char * url){
#ifdef __EMSCRIPTEN__
  const int r=sdk_js_share(title,url);
  if (r==2) sdk_key_message(VK_PNG,"copied");
  return r!=0;
#else
  const int r=sdk_clipboard_set(url);
  sdk_key_message(VK_PNG,r?"copied":"failed");
  return r;
#endif
}

static void sdk_png_action(){
  static int capture=0;
  ++capture;
  char filename[128];
  sprintf(filename,"pic%03d.png",capture);
  save_screen_png(buffer,filename);
  printf("%s saved\n",filename);
  sprintf(filename,"pic%03d",capture);
  sdk_key_message(VK_PHOTO,filename);
}

// the Photo key: in a browser, the camera (or an image), then the reader of ocr/ocr.html over the
// calculator, closed by window.khicasOcrClose (or the page's own window.khicasPhoto, khicas_pdf.html:
// in its left pane); a formula
// chosen there is typed (window.khicasInjectQueue, read by getkey). Closed, the reader is only hidden:
// the Photo key shows it again with its photo (its own buttons take a new photo or an image)
void (*sdk_photo_handler)(void)=0;
int sdk_file_pending=0; // (web) a file opened by the page: sdk_file_dialog gives its name
#ifdef __EMSCRIPTEN__
// (no backslash in EM_JS: lost in its text)
// the files opened in a browser (the Photo key, file in the views of KhiCAS): window.khicasOpenFile(f)
// an image: its formulas read by ocr/ocr.html over the calculator; a PDF: by pdfmath/web/index.html
// over it (?over); a LaTeX file (.tex): written in the file system of the calculator, its name in
// window.khicasOpenQueue (sdk_open_next: KEY_PHOTO_OCR, sdk_file_dialog gives it). The reader over
// the calculator closed by window.khicasOcrClose is only hidden: the Photo key shows it again
// (the LaTeX file read last: its view again); the page's own window.khicasPhoto (khicas_pdf.html:
// in its left pane) instead. A formula chosen there is typed (window.khicasInjectQueue, getkey)
EM_JS(void, sdk_js_photo_init, (), {
  if (!window.khicasInject) window.khicasInject=function(t){ (window.khicasInjectQueue=window.khicasInjectQueue||[]).push(String(t)); };
  if (window.khicasOpenFile) return;
  var ids=['khicas_ocr','khicas_pdfov'];
  var shown=function(){ for (var k=0;k<ids.length;++k){ var e=document.getElementById(ids[k]); if (e && e.style.display!=='none') return e; } return null; };
  var focus=function(){ var c=document.getElementById('canvas'); if (c) c.focus(); };
  // the reader shown: a history entry, the back key of a phone closes it (after a confirmation if
  // it has a photo) instead of leaving the calculator
  window.khicasOcrShow=function(ov){
    for (var k=0;k<ids.length;++k){ var e=document.getElementById(ids[k]); if (e && e!==ov) e.style.display='none'; }
    ov.style.display='flex';
    if (!(history.state && history.state.khicas==='ocr')) history.pushState({ khicas:'ocr' },'');
  };
  window.addEventListener('popstate',function(e){
    var ov=shown();
    if (!ov || (e.state && e.state.khicas==='ocr')) return;
    var fr=ov.querySelector('iframe'),w=fr && fr.contentWindow;
    var fren=(navigator.language||'fr').toLowerCase().indexOf('fr')===0;
    if (w && w.ocrHasPhoto && w.ocrHasPhoto() && !confirm(fren?"Quitter l'analyse de la photo ? (la touche Import la rouvre)":'Leave the photo analysis? (the Import key opens it again)')){
      history.pushState({ khicas:'ocr' },'');
      return;
    }
    ov.style.display='none';
    focus();
  });
  window.khicasOcrClose=function(){
    var ov=shown();
    if (ov) ov.style.display='none';
    if (history.state && history.state.khicas==='ocr') history.back(); // its history entry
    focus();
  };
  var overlay=function(id,src,load){
    var ov=document.getElementById(id);
    if (ov) ov.remove();
    ov=document.createElement('div');
    ov.id=id;
    ov.style.cssText='position:fixed;left:0;top:0;width:100%;height:100%;z-index:1000;background:#fff;display:flex;flex-direction:column';
    var fr=document.createElement('iframe');
    fr.setAttribute('allow','web-share; clipboard-write'); // the share menu (send the photo) in the frame
    fr.style.cssText='flex:1;border:0;width:100%';
    fr.src=src;
    fr.onload=function(){ load(fr.contentWindow); };
    ov.appendChild(fr);
    document.body.appendChild(ov);
    window.khicasOcrShow(ov);
  };
  var queue=function(s){ (window.khicasOpenQueue=window.khicasOpenQueue||[]).push(s); };
  // the PDF of the site (the directories of window.khicasPdfRoots, by default the one above the
  // page, as in khicas_pdf.html): the reader over the calculator, its Site button
  if (!window.khicasPdfRoots) window.khicasPdfRoots=['../'];
  var pdfsrc=function(){
    var s=window.khicasPdfPage||'pdfmath/web/index.html?over';
    window.khicasPdfRoots.forEach(function(d){ s+='&dir='+encodeURIComponent(new URL(d,location.href).href); });
    return s;
  };
  if (!window.khicasOpenSite) window.khicasOpenSite=function(){
    if (window.khicasLastKind==='tex') queue(String.fromCharCode(27)); // (the view of the LaTeX file left first)
    window.khicasLastKind='pdf';
    var ov=document.getElementById('khicas_pdfov'),fr=ov && ov.querySelector('iframe'),w=fr && fr.contentWindow;
    if (w && w.pdfBrowse){ window.khicasOcrShow(ov); w.pdfBrowse(); return; }
    overlay('khicas_pdfov',pdfsrc(),function(){});
  };
  // the Photo key, no reader opened yet: a photo or a file (the chooser of the browser: the camera,
  // the files), or a PDF of the site
  window.khicasPhotoMenu=function(){
    var fren=(navigator.language||'fr').toLowerCase().indexOf('fr')===0;
    var old=document.getElementById('khicas_photomenu');
    if (old) old.remove();
    var m=document.createElement('div');
    m.id='khicas_photomenu';
    m.style.cssText='position:fixed;left:0;top:0;width:100%;height:100%;z-index:1001;background:rgba(0,0,0,0.3);display:flex;align-items:center;justify-content:center';
    var box=document.createElement('div');
    box.style.cssText='background:#fff;padding:12px;border-radius:8px;display:flex;flex-direction:column;gap:8px;font:16px sans-serif;min-width:220px';
    var item=function(html,f){
      var b=document.createElement('button');
      b.innerHTML=html;
      b.style.cssText='padding:10px;font-size:16px;text-align:left';
      b.onclick=function(e){ e.stopPropagation(); m.remove(); f(); };
      box.appendChild(b);
    };
    item('&#128247; '+(fren?'Photo ou fichier...':'Photo or file...'),function(){ window.khicasChooseFile(); });
    item('&#128196; '+(fren?'PDF du site...':'PDF of the site...'),function(){ window.khicasOpenSite(); });
    item(fren?'Annuler':'Cancel',focus);
    m.onclick=function(){ m.remove(); focus(); };
    m.appendChild(box);
    document.body.appendChild(m);
  };
  window.khicasOpenFile=function(f){
    if (!f) return;
    var n=(f.name||'').toLowerCase();
    var fren=(navigator.language||'fr').toLowerCase().indexOf('fr')===0;
    if ((n.endsWith('.tex') || n.endsWith('.latex') || n.endsWith('.ltx'))){
      f.arrayBuffer().then(function(b){
        var name='/'+(f.name||'file.tex').replace(/[^A-Za-z0-9._-]/g,'_');
        try { FS.writeFile(name,new Uint8Array(b)); }
        catch (e){ alert((fren?'Fichier illisible : ':'Unreadable file: ')+e); return; }
        var ov=shown();
        if (ov) window.khicasOcrClose();
        window.khicasLastKind='tex';
        queue(name);
        focus();
      });
      return;
    }
    if (window.khicasLastKind==='tex') queue('\x1b'); // (the view of the LaTeX file left first)
    if (n.endsWith('.pdf') || f.type==='application/pdf'){
      window.khicasLastKind='pdf';
      window.khicasPendingFile=f; // (taken by the page when it is ready, or at its load)
      overlay('khicas_pdfov',pdfsrc()+'&file',function(w){ var g=window.khicasPendingFile; if (g && w.pdfLoadFile){ window.khicasPendingFile=null; w.pdfLoadFile(g); } });
      return;
    }
    window.khicasLastKind='img';
    overlay('khicas_ocr',window.khicasOcrPage||'ocr/ocr.html',function(w){ if (w.ocrLoadFile) w.ocrLoadFile(f); });
  };
  window.khicasChooseFile=function(){
    var inp=document.createElement('input');
    inp.type='file';
    inp.accept='image/*,.pdf,application/pdf,.tex,.latex,.ltx,text/x-tex';
    inp.onchange=function(){ window.khicasOpenFile(inp.files[0]); };
    inp.click();
  };
});
EM_JS(void, sdk_js_photo, (), {
  if (window.khicasPhoto){ window.khicasPhoto(); return; }
  var k=window.khicasLastKind;
  if (k==='tex'){ (window.khicasOpenQueue=window.khicasOpenQueue||[]).push(''); return; } // its view again
  var ov=document.getElementById(k==='pdf'?'khicas_pdfov':'khicas_ocr');
  if (ov){ window.khicasOcrShow(ov); return; }
  window.khicasPhotoMenu();
});
EM_JS(void, sdk_js_choose_file, (), {
  window.khicasChooseFile();
});
// the next file opened by the page: its name (empty: the one read last), -1 if none
EM_JS(int, sdk_js_open_get, (char * buf,int cap), {
  var q=window.khicasOpenQueue;
  if (!q || !q.length) return -1;
  var b=new TextEncoder().encode(q.shift());
  if (b.length+1>cap) return -1;
  HEAPU8.set(b,buf);
  HEAPU8[buf+b.length]=0;
  return b.length;
});
static char sdk_open_name[256];
// a key for getkey: KEY_PHOTO_OCR (a file opened, sdk_file_pending; or the one read last), Esc, or 0
static int sdk_open_next(){
  char buf[256];
  const int n=sdk_js_open_get(buf,sizeof(buf));
  if (n<0) return 0;
  if (n==1 && buf[0]==27) return KEY_CTRL_EXIT;
  if (n>0){ strcpy(sdk_open_name,buf); sdk_file_pending=1; }
  return KEY_PHOTO_OCR;
}
// sdk_file_dialog: the file opened by the page; none: the browser's chooser opened, "" (the file
// comes later, sdk_open_next)
static const char * sdk_wasm_file_dialog(const char * title){
  (void)title;
  if (sdk_file_pending){ sdk_file_pending=0; return sdk_open_name; }
  sdk_js_photo_init();
  sdk_js_choose_file();
  return "";
}
#endif
// the native app (main.c): getkey returns sdk_photo_key (KhiCAS: KEY_PHOTO_OCR, an image of the
// current folder read by sdk_ocr_file); 0: sdk_photo_handler, or a message
int sdk_photo_key=0;
int (*sdk_ocr_images)(const char ** names,int max)=0;
int (*sdk_ocr_dir)(const char * dir,const char ** canon,const char ** names,int max)=0;
const char * (*sdk_ocr_file)(const char * filename)=0;
const unsigned char * (*sdk_ocr_image)(int * w,int * h)=0;
const char * (*sdk_ocr_rect)(int x0,int y0,int x1,int y1)=0;
void (*sdk_ocr_turn)(void)=0;
int (*sdk_pdf_open)(const char * filename)=0;
const char * (*sdk_pdf_error)(void)=0;
const char * (*sdk_pdf_page)(int p)=0;
const char * (*sdk_pdf_rect)(int p,double x0,double y0,double x1,double y1)=0;
#ifdef __EMSCRIPTEN__
const char * (*sdk_file_dialog)(const char * title)=sdk_wasm_file_dialog;
#else
const char * (*sdk_file_dialog)(const char * title)=0;
#endif
#ifdef __EMSCRIPTEN__
// the QR code of the session shown (KhiCAS: QRdisp, sdk_qr_shown): QR or Photo there scan a QR code
// with the camera (BarcodeDetector, else jsQR.min.js loaded beside the page); a session of KhiCAS
// (khicas.html#...) opened in this page (the current one replaced, after a confirmation), another
// link opened in a tab, a text typed in the calculator
int sdk_qr_shown=0;
EM_JS(void, sdk_js_qrscan, (), {
  var fr=(navigator.language||'fr').toLowerCase().indexOf('fr')===0;
  var T=function(a,b){ return fr?a:b; };
  if (!window.khicasInject) window.khicasInject=function(t){ (window.khicasInjectQueue=window.khicasInjectQueue||[]).push(String(t)); };
  var ov=document.createElement('div');
  ov.style.cssText='position:fixed;left:0;top:0;right:0;bottom:0;z-index:10000;background:#000;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:10px;color:#fff;font:16px sans-serif';
  var msg=document.createElement('div');
  msg.textContent=T('Visez un QR code','Aim at a QR code');
  var video=document.createElement('video');
  video.setAttribute('playsinline','');
  video.muted=true;
  video.style.cssText='max-width:96vw;max-height:70vh;background:#222';
  var bar=document.createElement('div');
  bar.style.cssText='display:flex;gap:10px';
  var mk=function(t){ var b=document.createElement('button'); b.textContent=t; b.style.cssText='font-size:16px;padding:8px 14px'; bar.appendChild(b); return b; };
  var photo=mk(T('Photo...','Photo...')),cancel=mk(T('Annuler','Cancel'));
  ov.appendChild(msg); ov.appendChild(video); ov.appendChild(bar);
  document.body.appendChild(ov);
  var stream=null,over=false,canvas=document.createElement('canvas'),det=null;
  if ('BarcodeDetector' in window){ try { det=new BarcodeDetector({ formats:['qr_code'] }); } catch(e){ det=null; } }
  var close=function(){ over=true; if (stream) stream.getTracks().forEach(function(t){ t.stop(); }); if (ov.parentNode) ov.parentNode.removeChild(ov); };
  var use=function(t){
    close();
    t=String(t).trim();
    var h=t.indexOf('#');
    if (/^https?:/i.test(t) && /khicas[^/]*[.]html#/i.test(t)){ // a session of KhiCAS: opened in this page
      if (!confirm(T('Ouvrir la session du QR code ? La session courante sera remplacee.','Open the session of the QR code? The current session will be replaced.'))) return;
      location.replace(location.href.split('#')[0]+t.slice(h));
      location.reload();
      return;
    }
    if (/^https?:/i.test(t)){ if (confirm(T('Ouvrir ','Open ')+t+' ?')) window.open(t,'_blank'); return; }
    window.khicasInject(t); // (a text: typed in the calculator)
  };
  var decode=function(src,w,h){ // an image, a frame: its QR code, null if none (jsQR)
    if (!window.jsQR || !w || !h) return null;
    var s=Math.min(1,1024/Math.max(w,h));
    canvas.width=Math.round(w*s); canvas.height=Math.round(h*s);
    var c=canvas.getContext('2d',{ willReadFrequently:true });
    c.drawImage(src,0,0,canvas.width,canvas.height);
    var r=window.jsQR(c.getImageData(0,0,canvas.width,canvas.height).data,canvas.width,canvas.height);
    return r?r.data:null;
  };
  var find=function(src,w,h,then){ // then(text or null)
    if (det) det.detect(src).then(function(l){ then(l.length?l[0].rawValue:null); },function(){ then(decode(src,w,h)); });
    else then(decode(src,w,h));
  };
  var ready=det?Promise.resolve():new Promise(function(ok){ // jsQR: loaded when needed
    if (window.jsQR) return ok();
    var sc=document.createElement('script');
    sc.src='jsQR.min.js';
    sc.onload=ok;
    sc.onerror=function(){ msg.textContent=T('Lecteur de QR code non disponible (jsQR.min.js)','QR code reader not available (jsQR.min.js)'); ok(); };
    document.head.appendChild(sc);
  });
  cancel.onclick=close;
  photo.onclick=function(){ // a photo of the QR code (no camera in the page)
    var inp=document.createElement('input');
    inp.type='file'; inp.accept='image/*'; inp.setAttribute('capture','environment');
    inp.onchange=function(){
      var f=inp.files[0];
      if (!f) return;
      var im=new Image();
      im.onload=function(){ ready.then(function(){ find(im,im.naturalWidth,im.naturalHeight,function(t){ if (t) use(t); else msg.textContent=T('Pas de QR code dans la photo','No QR code in the photo'); }); }); };
      im.src=URL.createObjectURL(f);
    };
    inp.click();
  };
  var tick=function(){
    if (over) return;
    if (video.readyState>=2) find(video,video.videoWidth,video.videoHeight,function(t){ if (t && !over) use(t); else setTimeout(tick,200); });
    else setTimeout(tick,200);
  };
  if (!navigator.mediaDevices || !navigator.mediaDevices.getUserMedia){ msg.textContent=T('Pas de camera : Photo...','No camera: Photo...'); video.style.display='none'; return; }
  navigator.mediaDevices.getUserMedia({ video:{ facingMode:'environment' }, audio:false }).then(function(s){
    if (over){ s.getTracks().forEach(function(t){ t.stop(); }); return; }
    stream=s; video.srcObject=s; video.play();
    ready.then(tick);
  },function(){ msg.textContent=T('Camera non disponible : Photo...','Camera not available: Photo...'); video.style.display='none'; });
});
#endif
static int sdk_photo_action(){ // a key for getkey, or 0
#ifdef __EMSCRIPTEN__
  if (sdk_qr_shown){ // the QR code of the session shown: a QR code scanned (the screen left)
    sdk_js_qrscan();
    return KEY_CTRL_EXIT;
  }
  sdk_js_photo_init();
  sdk_js_photo();
#else
  if (sdk_photo_key)
    return sdk_photo_key;
  if (sdk_photo_handler)
    sdk_photo_handler();
  else
    sdk_key_message(VK_PHOTO,"web"); // not here (yet)
#endif
  return 0;
}

// SDK virtual keys, returns a key for getkey or 0
int sdk_qr_key=0;
static int sdk_vkey_action(int keycode){
  const int sh=prime_shift;
  if (sh && keycode<=VK_PNG && keycode!=VK_COPY){
    prime_shift=0; // used
    if (buffer) draw_g2_keyboard(buffer);
  }
  switch (keycode){
  case VK_PNG: // QR, shift: Share (the link of the session; the app: KEY_SESSION_SHARE)
    if (sdk_qr_key)
      return sh?KEY_SESSION_SHARE:sdk_qr_key;
    sdk_png_action();
    return 0;
  case VK_PASTE: // Copy, shift: Paste (a key touched by mistake: nothing changed)
    return sh?sdk_paste_action():sdk_copy_action();
  case VK_COPY:
    return sdk_copy_action();
  case VK_PHOTO: // shift: PNG (a screen capture)
    if (sh)
      sdk_png_action();
    else
      return sdk_photo_action();
    return 0;
  case VK_UNDOPNG: // Undo, shift: PNG
    if (!sh) return KEY_CTRL_UNDO;
    sdk_png_action();
    return 0;
  case VK_ESCPHOTO: // Esc, shift: Photo
    if (!sh) return KEY_CTRL_EXIT;
    return sdk_photo_action();
  case VK_QRSHARE: // QR (or a screen capture), shift: Share (the link of the session)
    if (sh) return sdk_qr_key?KEY_SESSION_SHARE:0;
#ifdef __EMSCRIPTEN__
    if (sdk_qr_shown){ // the QR code of the session shown: QR again, a QR code scanned
      sdk_js_qrscan();
      return KEY_CTRL_EXIT;
    }
#endif
    if (sdk_qr_key) return sdk_qr_key;
    sdk_png_action();
    return 0;
  case VK_LAYOUT: // the calculator keyboard or handwriting; shift: the menu of the keyboards
    if (sh)
      return sdk_layout_action();
#ifndef TARGET_ARM
    // (the web app and the native one: a PC with a touch screen) 3 keyboards in turn: the calculator's, none (the row of the SDK keys, handwriting), the
    // alphabetic one (AZERTY)
    // ("Bottom row only" chosen: that row in place of the calculator's keyboard)
    if (kbd_hidden && !sdk_handwriting()){ // the bottom row only: handwriting
      sdk_set_handwriting(1);
      return KEY_CTRL_NOP; // the app redraws its screen (LCD_HEIGHT_PX changed)
    }
    if (kbd_hidden){ // handwriting: the alphabetic keyboard
      kbd_azerty=1; // (saved by sdk_set_keyboard_hidden)
      sdk_set_keyboard_hidden(0);
      return KEY_CTRL_NOP;
    }
    if (kbd_azerty){ // the alphabetic keyboard: the calculator's, or the bottom row only
      if (kbd_rowonly){
        kbd_azerty=0;
        hw_on=0;
        hw_ink_clear(&hw_cur);
        hw_pen=hw_pend=hw_ncand=0;
        sdk_set_keyboard_hidden(1);
      }
      else
        sdk_set_keyboard_azerty(0);
      return KEY_CTRL_NOP;
    }
#else
    if (kbd_hidden && sdk_handwriting()){
      sdk_set_keyboard_hidden(0);
      return KEY_CTRL_NOP; // the app redraws its screen (LCD_HEIGHT_PX changed)
    }
#endif
    sdk_set_handwriting(1);
    if (!kbd_hidden) sdk_set_keyboard_hidden(1);
    return KEY_CTRL_NOP;
  }
  return 0;
}

void inject_key_event(SDLKey keycode, Uint32 type) { // Uint32: SDL2's event types do not fit a byte
  if (keycode == SDLK_UNKNOWN || keycode == 0) return;
  
  SDL_Event ev;
  ev.type = type; // SDL_KEYDOWN ou SDL_KEYUP
  ev.key.state = (type == SDL_KEYDOWN) ? SDL_PRESSED : SDL_RELEASED;
  ev.key.keysym.sym = keycode;
  ev.key.keysym.mod = KMOD_NONE;
  ev.key.keysym.scancode = 0;
  
  SDL_PushEvent(&ev);
}

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#ifdef __EMSCRIPTEN__
// recent Emscripten (6.x) no longer declares SDL 1.2's SDL_Delay as an Asyncify import
// (the stack would be lost when sleeping in menu_getkey): call emscripten_sleep directly
#undef SDL_Delay
#define SDL_Delay(ms) emscripten_sleep(ms)
#endif

#if defined(__APPLE__)
#include <Carbon/Carbon.h>

int is_azerty(void) {
    TISInputSourceRef current_input_source = TISCopyCurrentKeyboardInputSource();
    CFStringRef source_id = (CFStringRef)TISGetInputSourceProperty(current_input_source, kTISPropertyInputSourceID);
    
    int is_azerty = 0;
    if (source_id) {
        char buf[128];
        if (CFStringGetCString(source_id, buf, sizeof(buf), kCFStringEncodingUTF8)) {
            // Les layouts français Mac contiennent généralement "French" ou "AZERTY"
            if (strstr(buf, "French") || strstr(buf, "AZERTY") || strstr(buf, ".fr.")) {
                is_azerty = 1;
            }
        }
    }
    CFRelease(current_input_source);
    return is_azerty;
}
#else
int is_azerty(void) {
  char *lang = getenv("LANG");
  if (lang && strstr(lang, "fr")) return 1;
  return 0;
}
#endif
#ifdef __EMSCRIPTEN__
// the web app: the session saved when the page is hidden or closed (another app shown, the app
// left with the back key of a phone...): autosave_handler (KhiCAS: the console and the script of
// the editor, no dialog), the file system then synchronized
EMSCRIPTEN_KEEPALIVE void sdk_autosave(void){
  if (autosave_handler)
    autosave_handler(autosave_param);
  EM_ASM({ if (typeof FS!=='undefined' && FS.syncfs) FS.syncfs(false,function(err){ if (err) console.log('autosave syncfs',err); }); });
}
// (no backslash in EM_JS) installed (standalone, a PWA): the back key of a phone does not leave
// at once: the session saved, a message, a second press within 2 s leaves (a history entry,
// pushed again after 2 s; the entries of the readers over the calculator: sdk_js_photo_init)
EM_JS(void, sdk_js_app_init, (), {
  if (window.khicasAppInit) return;
  window.khicasAppInit=1;
  var save=function(){ try { if (Module['_sdk_autosave']) Module['_sdk_autosave'](); } catch(e){ console.log('autosave',e); } };
  document.addEventListener('visibilitychange',function(){ if (document.visibilityState==='hidden') save(); });
  window.addEventListener('pagehide',save);
  var mm=function(m){ return window.matchMedia && window.matchMedia('(display-mode: '+m+')').matches; };
  if (!(mm('standalone') || mm('fullscreen') || mm('minimal-ui') || navigator.standalone)) return;
  if (!history.state) history.pushState({ khicas:'app' },'');
  var timer=0,msg=null;
  window.addEventListener('popstate',function(e){
    if (e.state) return; // (a reader over the calculator closed)
    save();
    var fr=(navigator.language||'fr').toLowerCase().indexOf('fr')===0;
    if (!msg){
      msg=document.createElement('div');
      msg.style.cssText='position:fixed;left:50%;bottom:12%;transform:translateX(-50%);z-index:10001;background:#333;color:#fff;padding:8px 14px;border-radius:16px;font:15px sans-serif;opacity:0.92;pointer-events:none';
    }
    msg.textContent=fr?'Session sauvegard'+String.fromCharCode(233)+'e. Retour '+String.fromCharCode(224)+' nouveau pour quitter':'Session saved. Back again to leave';
    document.body.appendChild(msg);
    clearTimeout(timer);
    timer=setTimeout(function(){
      if (msg.parentNode) msg.parentNode.removeChild(msg);
      if (!history.state) history.pushState({ khicas:'app' },'');
    },2000);
  });
});
#endif
int azerty=0;

int sdk_init(){
  printf("sdk_init\n");
  setup_crash_signals();
  azerty=is_azerty();
#ifdef __EMSCRIPTEN__
  sdk_js_app_init();
#endif
  static int layout_loaded=0;
  if (!layout_loaded){
    layout_loaded=1;
    kbd_layout_load();
#ifndef TARGET_ARM
    if (lcd_h_wanted){ // --height: the window, this screen and the keyboard of the layout shown
      const int hid=kbd_hidden,az=kbd_azerty;
      kbd_hidden=kbd_azerty=0; // (the keyboard of the calculator: the alphabetic one is lower, the screen higher)
      win_h_px=lcd_h_wanted+kbd_area_h();
      kbd_hidden=hid;
      kbd_azerty=az;
      sdk_lcd_height=kbd_hidden?hidden_lcd_height():shown_lcd_height();
    }
#endif
  }
#if 0 // def __EMSCRIPTEN__
  /* Détection JS de la résolution/type d'appareil :
     - Smartphone / Mobile : compact_keyboard = 0 (clavier standard)
     - PC / Grand écran   : compact_keyboard = 1 (clavier compact)
  */
  compact_keyboard = EM_ASM_INT({
      // Détection mobile via 'matchMedia' ou 'useragent'
      var is_mobile = /Android|webOS|iPhone|iPad|iPod|BlackBerry|IEMobile|Opera Mini/i.test(navigator.userAgent);
      
      // On vérifie aussi si la largeur de fenêtre est typique d'un écran mobile
      var is_small_screen = (window.innerWidth < 600);
      console.log('is_mobile, is_small_screen',is_mobile,is_small_screen);
      if (is_mobile || is_small_screen) {
        return 0; // Clavier non compact pour smartphone
      } else {
        return 1; // Clavier compact pour PC
      }
    });  
#endif
#if defined SDL2 && defined __linux__ && !defined __EMSCRIPTEN__ && defined SDL_HINT_VIDEODRIVER
  // Wayland without libdecor (WSLg...): a window without borders, not resizable; X11 first (its
  // borders by the window manager, XWayland), Wayland if there is no X11 (SDL_VIDEODRIVER: as set)
  if (!getenv("SDL_VIDEODRIVER"))
    SDL_SetHint(SDL_HINT_VIDEODRIVER,"x11,wayland");
#endif
  if (SDL_Init(SDL_INIT_VIDEO) < 0) {
    fprintf(stderr, "Erreur SDL_Init : %s\n", SDL_GetError());
    return EXIT_FAILURE;
  }
  
#ifdef TARGET_ARM
  
  const SDL_VideoInfo* info = SDL_GetVideoInfo();
  int bpp = info ? info->vfmt->BitsPerPixel : 16;
  screen = SDL_SetVideoMode(LCD_WIDTH_PX, LCD_HEIGHT_PX, bpp, SDL_SWSURFACE | SDL_ANYFORMAT | SDL_FULLSCREEN);
  buffer = screen;
  SDL_ShowCursor(SDL_DISABLE);
  if (!screen || !buffer) {
    fprintf(stderr, "Erreur initialisation surfaces : %s\n", SDL_GetError());
    SDL_Quit();
    return EXIT_FAILURE;
  }
  fb_screen=buffer->pixels;

#else // Host
#if !defined __EMSCRIPTEN__
#ifdef _WIN32 // (Windows enlarges the window itself: its scale of the display, 150% 200%...)
  sdl_scale=sdl_scale_wanted?sdl_scale_wanted:1; // the option --scale (sdk_args)
#else
  sdl_scale=sdl_scale_wanted?sdl_scale_wanted:2; // the option --scale (sdk_args)
#endif
#else
  // the browser: a canvas 2 or 3 times the calculator's screen when the calculator is shown that
  // large on the device's pixels (the text drawn at that resolution, HIRES_TEXT), otherwise its
  // size (?pixel in the address: always); window.khicasCanvasScale tells the page (its sizes)
  sdl_scale=EM_ASM_INT({
    var c=document.getElementById('canvas-container');
    var w=c && c.clientWidth?c.clientWidth:window.innerWidth; // (no comma outside brackets: a macro)
    var h=c && c.clientHeight?c.clientHeight:window.innerHeight;
    var k=Math.min(w/$0,h/$1)*(window.devicePixelRatio||1);
    var s=k>=2.5?3:k>=1.25?2:1;
    if (/[?&]pixel([=&]|$)/.test(location.search)) s=1;
    window.khicasCanvasScale=s;
    Module.screenIsReadOnly=s>1; // the canvas is all written at each update: not read back
    if (s>1 && Module.canvas) Module.canvas.style.imageRendering='auto'; // (smooth, not pixelated)
    return s;
  },LCD_WIDTH_PX,win_h());
#endif
  // Curseur 16x16 pixels (double de la taille 8x8 d'origine)
  static Uint8 data[32] = {
    // Ligne 0 & 1 (ancien 0x10 -> 0x0C, 0x00)
    0x0C, 0x00,  0x0C, 0x00,
    // Ligne 2 & 3 (ancien 0x10 -> 0x0C, 0x00)
    0x0C, 0x00,  0x0C, 0x00,
    // Ligne 4 & 5 (ancien 0x10 -> 0x0C, 0x00)
    0x0C, 0x00,  0x0C, 0x00,
    // Ligne 6, 7, 8 & 9 : la barre horizontale (ancien 0xFE -> 0xFF, 0xFC)
    0xFF, 0xFC,  0xFF, 0xFC,
    0xFF, 0xFC,  0xFF, 0xFC,
    // Ligne 10 & 11 (ancien 0x10 -> 0x0C, 0x00)
    0x0C, 0x00,  0x0C, 0x00,
    // Ligne 12 & 13 (ancien 0x10 -> 0x0C, 0x00)
    0x0C, 0x00,  0x0C, 0x00,
    // Ligne 14 & 15 (ancien 0x10 -> 0x0C, 0x00)
    0x0C, 0x00,  0x0C, 0x00
  };
  static Uint8 mask[32] = {
    0x0C, 0x00,  0x0C, 0x00,
    0x0C, 0x00,  0x0C, 0x00,
    0x0C, 0x00,  0x0C, 0x00,
    0xFF, 0xFC,  0xFF, 0xFC,
    0xFF, 0xFC,  0xFF, 0xFC,
    0x0C, 0x00,  0x0C, 0x00,
    0x0C, 0x00,  0x0C, 0x00,
    0x0C, 0x00,  0x0C, 0x00
  };
  // Création du curseur 16x16 : le point chaud (hotspot) passe de (3,3) à (7,7)
  sdl_cursor = SDL_CreateCursor(data, mask, 16, 16, 7, 7);
  SDL_SetCursor(sdl_cursor);
  SDL_ShowCursor(SDL_ENABLE);
  int h=win_h(); // the window does not depend on LCD_HEIGHT_PX
#ifdef SDL2
#ifdef __EMSCRIPTEN__
  sdl2_window=SDL_CreateWindow("KhiCAS",SDL_WINDOWPOS_UNDEFINED,SDL_WINDOWPOS_UNDEFINED,LCD_WIDTH_PX*sdl_scale,h*sdl_scale,0);
#else
  sdl2_window=SDL_CreateWindow("KhiCAS",SDL_WINDOWPOS_UNDEFINED,SDL_WINDOWPOS_UNDEFINED,LCD_WIDTH_PX*sdl_scale,h*sdl_scale,SDL_WINDOW_RESIZABLE);
  if (sdl2_window) // (at least the 320 columns; the height: at least the keyboard and 216 rows, sdl2_resize)
    SDL_SetWindowMinimumSize(sdl2_window,VIR_LCD_PIX_W*sdl_scale,240*sdl_scale);
#endif
  if (sdl2_window)
    sdl2_renderer=SDL_CreateRenderer(sdl2_window,-1,0);
  // the text at the window's resolution (HIRES_TEXT, scale 2 or 3): a texture of that size, made
  // from screen (buffer enlarged, its text drawn again); otherwise the texture of buffer, scaled
  // by the renderer
  const int hs=sdk_hires_text && (sdl_scale==2 || sdl_scale==3)?sdl_scale:1;
  if (sdl2_renderer)
    sdl2_texture=SDL_CreateTexture(sdl2_renderer,SDL_PIXELFORMAT_RGB888,SDL_TEXTUREACCESS_STREAMING,LCD_WIDTH_PX*hs,h*hs);
  buffer=sdl2_texture?SDL_CreateRGBSurfaceWithFormat(0,LCD_WIDTH_PX,h,32,SDL_PIXELFORMAT_RGB888):0;
  screen=hs>1 && buffer?SDL_CreateRGBSurfaceWithFormat(0,LCD_WIDTH_PX*hs,h*hs,32,SDL_PIXELFORMAT_RGB888):buffer;
#else
  screen = SDL_SetVideoMode(LCD_WIDTH_PX*sdl_scale, h*sdl_scale, 32, SDL_SWSURFACE);
  SDL_EnableUNICODE(1); // the chars typed with AltGr (getkey)
#ifdef __EMSCRIPTEN__
  sdk_js_touch_fix();
#endif
#if defined __EMSCRIPTEN__
  if (sdl_scale>1 && screen){ // the screen of the calculator apart, enlarged into the canvas
    buffer = SDL_CreateRGBSurface(SDL_SWSURFACE, LCD_WIDTH_PX, h, 32,screen->format->Rmask,screen->format->Gmask,screen->format->Bmask,screen->format->Amask);
    if (buffer)
      SDL_LockSurface(buffer);
    SDL_LockSurface(screen);
  }
  else {
    buffer=screen;
    if (SDL_MUSTLOCK(buffer)) SDL_LockSurface(buffer);
  }
#else
  buffer = SDL_CreateRGBSurface(SDL_SWSURFACE, LCD_WIDTH_PX, h, 32,screen->format->Rmask,screen->format->Gmask,screen->format->Bmask,screen->format->Amask);
#endif
#endif
  if (!screen || !buffer) {
    fprintf(stderr, "Erreur initialisation surfaces : %s\n", SDL_GetError());
    SDL_Quit();
    return EXIT_FAILURE;
  }
  fb_screen=buffer->pixels;
  draw_g2_keyboard(buffer);
  if (kbd_first_run)
    sdk_first_run();
#endif
  
  // Activer la répétition : SDL_EnableKeyRepeat(délai_initial_ms, intervalle_répétition_ms);
  // Exemple : 300 ms avant de répéter, puis un événement toutes les 100 ms.
  SDL_EnableKeyRepeat(300, 100);
  // Initialisation des couleurs
  //Uint32 bg_red   = SDL_MapRGB(buffer->format, 255, 0, 0);
  //Uint32 bg_blue  = SDL_MapRGB(buffer->format, 0, 128, 255);
  //Uint32 bg_green = SDL_MapRGB(buffer->format, 0, 200, 80);
  //Uint32 current_color = bg_red;
  printf("sdk_init end\n");
  
  return 0;
}

int sdk_end(void) {
  if (sdl_cursor)
    SDL_FreeCursor(sdl_cursor);
  sdl_cursor=0;
#ifdef SDL2
  if (screen && screen!=buffer) SDL_FreeSurface(screen);
  if (buffer) SDL_FreeSurface(buffer);
  if (sdl2_texture) SDL_DestroyTexture(sdl2_texture);
  if (sdl2_renderer) SDL_DestroyRenderer(sdl2_renderer);
  if (sdl2_window) SDL_DestroyWindow(sdl2_window);
  sdl2_texture=0; sdl2_renderer=0; sdl2_window=0;
#elif !defined TARGET_ARM
  if (buffer && buffer != screen) {
    if (SDL_MUSTLOCK(buffer)) SDL_UnlockSurface(buffer);
    SDL_FreeSurface(buffer);
    buffer = NULL;
  }
#endif
  SDL_Quit();
  screen = NULL;
  buffer = NULL;
  fb_screen = NULL;   /* ajout : évite les pointeurs pendants */
  return 0;
}
 
#if defined SDL && !defined TARGET_ARM
#define HIRES_TEXT // the native window and the browser's canvas: the text drawn at their
static void hires_draw(void); // resolution (vGL_putChar)
#endif
#if defined HIRES_TEXT && (defined __EMSCRIPTEN__ || defined SDL2)
// the canvas (the texture with SDL2) sdl_scale (2, 3) times the calculator's screen: buffer (the
// screen) enlarged into screen
static void hires_stretch(void){
  const int s=sdl_scale,W=buffer->w,H=buffer->h,sp=screen->pitch/4,bp=buffer->pitch/4;
  if (screen->w<W*s || screen->h<H*s)
    return;
  for (int y=0;y<H;++y){
    const unsigned * src=(const unsigned *)buffer->pixels+y*bp;
    unsigned * dst=(unsigned *)screen->pixels+y*s*sp;
    for (int x=0;x<W;++x)
      for (int k=0;k<s;++k)
        dst[x*s+k]=src[x];
    for (int k=1;k<s;++k)
      memcpy(dst+k*sp,dst,W*s*4);
  }
}
#endif
#if !defined __EMSCRIPTEN__
static int sdk_in_worker(void); // a computation in its thread (sdk_run_worker, below): this is it
static volatile int sdk_worker_dirty=0,sdk_worker_break=0;
#endif
void sync_screen(){
#if !defined __EMSCRIPTEN__
  if (sdk_in_worker()){ sdk_worker_dirty=1; return; } // (the main thread shows it: SDL there only)
#endif
#if defined SDL2
  sdl2_present();
#ifdef __EMSCRIPTEN__
  emscripten_sleep(1);
#endif
#elif defined TARGET_ARM 
  SDL_UpdateRect(screen, 0, 0, 0, 0);
#elif defined __EMSCRIPTEN__
#ifdef HIRES_TEXT
  if (buffer!=screen){ // the canvas larger than the screen: the screen enlarged, the text redrawn
    hires_stretch();
    hires_draw();
    SDL_UnlockSurface(screen); // (the canvas updated)
    SDL_UpdateRect(screen, 0, 0, 0, 0);
    emscripten_sleep(1);
    SDL_LockSurface(screen); // (Module.screenIsReadOnly: not read back)
    return;
  }
#endif
  if (SDL_MUSTLOCK(buffer)){
    SDL_UnlockSurface(buffer); 
    SDL_UpdateRect(screen, 0, 0, 0, 0);
    //printf("buffer=%p screen=%p\n", (void*)buffer, (void*)screen);
    emscripten_sleep(1);
    SDL_LockSurface(buffer);
  }
  else {
    SDL_UpdateRect(screen, 0, 0, 0, 0);
    //printf("buffer=%p screen=%p\n", (void*)buffer, (void*)screen);
    emscripten_sleep(1);
  }
#else
  // Redimensionne le buffer 320x240 vers la surface screen 640x480
  SDL_SoftStretch(buffer, NULL, screen, NULL);
#ifdef HIRES_TEXT
  hires_draw();
#endif
  SDL_UpdateRect(screen, 0, 0, 0, 0);
#endif
}

int get_fb(){
  fb_screen = buffer->pixels;
  if (!fb_screen)
    return 2;
  return 0;
}

#if defined __EMSCRIPTEN__ && !defined SDL2
int c_rgb565to888( int c){
  c &= 0xffff;
  int r = (c>>11)&0x1f, g = (c>>5)&0x3f, b = c&0x1f;
  Uint8 r8 = (r<<3)|(r>>2);
  Uint8 g8 = (g<<2)|(g>>4);
  Uint8 b8 = (b<<3)|(b>>2);
  return SDL_MapRGB(buffer->format, r8, g8, b8);
}
#else
int c_rgb565to888(int c){
  c &= 0xffff;
  int r=(c>>11)&0x1f,g=(c>>5)&0x3f,b=c&0x1f;
  return (r<<19)|(g<<10)|(b<<3);
}
#endif

#if defined __EMSCRIPTEN__ && !defined SDL2
// the canvas's pixel format (as c_rgb565to888): red in the low byte (os_get_pixel read red and blue
// swapped: the 3D graphs' thumbnails, their blue side read as red, the red edges as blue)
int c_rgb888to565(int c){
  Uint8 r8,g8,b8;
  SDL_GetRGB((Uint32)c,buffer->format,&r8,&g8,&b8);
  return ((r8>>3)<<11)|((g8>>2)<<5)|(b8>>3);
}
#else
int c_rgb888to565(int c){
  c &= 0xffffff;
  int r=(c>>19),g=((c>>8)&0xff)>>2,b=(c&0xff)>>3;
  return (r<<11)|(g<<5)|(b);
}
#endif

void os_set_pixel(int x,int y,int c){
  y += prime_statusarea;
  if (x < 0 || x >= LCD_WIDTH_PX || y < 0 || y >= LCD_HEIGHT_PX) return;
  uint32_t *pixels = (uint32_t *)buffer->pixels;
  pixels[y * (buffer->pitch / 4) + x] = (uint32_t)c_rgb565to888(c);
}

int os_get_pixel(int x,int y){
  y += prime_statusarea;
  if (x < 0 || x >= LCD_WIDTH_PX || y < 0 || y >= LCD_HEIGHT_PX) return 0;
  uint32_t *pixels = (uint32_t *)buffer->pixels;
  uint32_t color888 = pixels[y * (buffer->pitch / 4) + x];
  return c_rgb888to565((int)color888);
}

void os_fill_rect_nock(int x,int y,int w,int h,int c){
  SDL_Rect rect = { x, y, w, h };
  uint32_t color888 = (uint32_t)c_rgb565to888(c);

#ifdef __EMSCRIPTEN__
  if (SDL_MUSTLOCK(buffer)){
#if 1
    unsigned *pixels = (unsigned *)buffer->pixels;
    int stride = buffer->pitch / 4;
    for (int j=0;j<h;++j){
      unsigned *row = pixels + (y+j)*stride + x;
      for (int i=0;i<w;++i)
        row[i] = color888;
    }
#else
    SDL_UnlockSurface(buffer);
    SDL_FillRect(buffer, &rect, color888);
    SDL_LockSurface(buffer);
#endif
  }
  else
    SDL_FillRect(buffer, &rect, color888);
#else
  SDL_FillRect(buffer, &rect, color888);
#endif
}

void os_fill_rect(int x,int y,int w,int h,int c){
  y += prime_statusarea;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > LCD_WIDTH_PX) w = LCD_WIDTH_PX - x;
  if (y + h > LCD_HEIGHT_PX) h = LCD_HEIGHT_PX - y;
  if (w <= 0 || h <= 0) return;
  os_fill_rect_nock(x,y,w,h,c);
}


int waitforvblank(){
  return 0;
}

// a computation interrupted (giac's control_c, often): Esc or Backspace of the PC keyboard, the
// virtual keyboard's Esc, On, AC/ON (Casio), annul (TI); the events read at most every 30 ms
// (polling at each call slowed the computations)
int back_key_pressed(){
#if !defined __EMSCRIPTEN__
  if (sdk_in_worker()){ // the main thread reads the keys: its break request
    if (!sdk_worker_break) return 0;
    sdk_worker_break=0;
    return 1;
  }
#endif
  SDL_Event event;
  static Uint32 last=0;
  const Uint32 now=SDL_GetTicks();
  if (now-last<30)
    return 0;
  last=now;
  /* Traite les �v�nements en attente dans la file */
  while (SDL_PollEvent(&event)){
    if (event.type == SDL_QUIT) return 1;
    if (event.type == SDL_KEYDOWN && (event.key.keysym.sym == SDLK_ESCAPE || event.key.keysym.sym == SDLK_BACKSPACE || (event.key.keysym.sym == SDLK_RSHIFT && (kbd_layout==KBD_CASIO || kbd_layout==KBD_GRAPH90)))) return 1; // (a Casio keyboard: the right Shift, AC/ON)
#ifndef TARGET_ARM
    if (event.type == SDL_MOUSEBUTTONDOWN){ // a key of the virtual keyboard
      const vkey * k=find_vkey(event.button.x/sdl_scale,event.button.y/sdl_scale,0,LCD_HEIGHT_PX);
      if (k && (k->keycode==SDLK_ESCAPE || k->keycode==VK_ESCPHOTO || (k->keycode==VK_DIRECT && (k->code[0]==KEY_CTRL_EXIT || k->code[0]==KEY_CTRL_AC))))
        return 1;
    }
#endif
  }
  /* Récupère l'état instantané du clavier */
  Uint8 *keystate = SDL_GetKeyState(NULL);
#ifdef SDL2 // indexed by scancodes
  if (keystate[SDL_SCANCODE_ESCAPE] || keystate[SDL_SCANCODE_BACKSPACE]) return 1;
#else
  if (keystate[SDLK_ESCAPE] || keystate[SDLK_BACKSPACE]) return 1;
#endif
  return 0;
}  

// next 3 functions may be void if not inside a window class hierarchy
void os_show_graph(){} // show graph inside Python shell (Numworks), not used
void os_hide_graph(){} // hide graph, not used anymore
void os_redraw(){} // force redraw of window class hierarchy

int os_set_angle_unit(int mode){
  (void) mode;
  return false;
}
int os_get_angle_unit(){
  return 0;
}

double millis(){
  return (double)SDL_GetTicks();
}

void get_hms(int *h,int *m,int *s){
  time_t t = time(NULL);
  struct tm *now = localtime(&t);
  if (now){
    if (h) *h = now->tm_hour;
    if (m) *m = now->tm_min;
    if (s) *s = now->tm_sec;
  } else {
    if (h) *h = 0;
    if (m) *m = 0;
    if (s) *s = 0;
  }
}

void get_time(int *h,int *m){
  time_t t = time(NULL);
  struct tm *now = localtime(&t);
  if (now){
    if (h) *h = now->tm_hour;
    if (m) *m = now->tm_min;
  } else {
    if (h) *h = 0;
    if (m) *m = 0;
  }
}

void set_time(int h,int m){
  time_t t = time(NULL);
  struct tm *now = localtime(&t);
  if (!now) return;
  now->tm_hour = h;
  now->tm_min = m;
  now->tm_sec = 0;
  time_t new_t = mktime(now);
#if defined TARGET_ARM || defined _GNU_SOURCE // (the calculator: compiled without _GNU_SOURCE, cf. Makefile)
  if (new_t != (time_t)-1){
    struct timespec ts;
    ts.tv_sec = new_t;
    ts.tv_nsec = 0;
    clock_settime(CLOCK_REALTIME, &ts);
  }
#endif
}

void ck_msleep(int ms){
  if (ms>0)
    SDL_Delay(ms);
}

void OSSleep(int ms){
  if (ms>0)
    SDL_Delay(ms);
}

void os_wait_1ms(int ms){
  ck_msleep(ms);
}

#if 0
int file_exists(const char *path) {
  struct stat st;
  return (stat(path, &st) == 0);
}
#else
int file_exists(const char * filename){
  if (!filename) return 0;
  return access(filename, F_OK) == 0;
}
#endif

int erase_file(const char * filename){
  if (!filename) return 0;
  return remove(filename) == 0;
}

#define HPG2_FILEBUFFER (1024*1204)
char hpg2_filebuf[HPG2_FILEBUFFER];

const char * read_file_size(const char * filename,unsigned * sizeptr){
  if (!filename) return NULL;
  FILE *f = fopen(filename, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  if (sz < 0 || sz >= HPG2_FILEBUFFER){
    fclose(f);
    return NULL;
  }
  fseek(f, 0, SEEK_SET);
  size_t read_bytes = fread(hpg2_filebuf, 1, sz, f);
  fclose(f);
  hpg2_filebuf[read_bytes] = 0;
  if (sizeptr) *sizeptr = (unsigned)read_bytes;
  return hpg2_filebuf;
}

const char * read_file(const char * filename){
  unsigned s;
  return read_file_size(filename,&s);
}

int write_file(const char * filename,const char * s,int len){
  char path[1024]={0};
  getcwd(path,sizeof(path));
  fprintf(stderr,"write_file path=%s file=%s s=%s\n",path,filename,s);
  if (!filename || !s) return 0;
  FILE *f = fopen(filename, "wb");
  if (!f) return 0;
  size_t written = fwrite(s, 1, len, f);
  fclose(f);
  fprintf(stderr,"written=%i len=%i\n",written,len);
  return written == (size_t)len;
}

#include <dirent.h>
#include <sys/types.h>

#define FILENAME_MAXRECORDS 64
#define FILENAME_MAXSIZE 16
char os_filenames[FILENAME_MAXRECORDS][FILENAME_MAXSIZE];

int c_trialpha(const void *p1,const void *p2){
  const char *s1 = *(const char **)p1;
  const char *s2 = *(const char **)p2;
  return strcmp(s1, s2);
}

char minuscule(char c){
  if (c >= 'A' && c <= 'Z') return c + 0x20;
  return c;
}

int my_strcmp(const char *s1,const char *s2){
  while (*s1 && minuscule(*s1) == minuscule(*s2)){
    s1++;
    s2++;
  }
  return minuscule(*s1) - minuscule(*s2);
}

int os_file_browser(const char **filenames,int maxrecords,const char *extension,int storage){
  DIR *dir = opendir(".");
  if (!dir){
    filenames[0] = NULL;
    return 0;
  }

  int cur = 0;
  struct dirent *entry;

  while ((entry = readdir(dir)) != NULL){
    if (cur >= maxrecords || cur >= FILENAME_MAXRECORDS) break;

    const char *s_ = entry->d_name;
    const char *ext = NULL;
    int l = strlen(s_), j;
    char s[l + 1];
    strcpy(s, s_);

    for (j = l - 1; j > 0; --j){
      if (s[j] == '.'){
        ext = s + j + 1;
        break;
      }
    }

    if (ext && my_strcmp(ext, "tns") == 0){
      s[j] = 0;
      for (; j > 0; --j){
        if (s[j] == '.'){
          ext = s + j + 1;
          break;
        }
      }
    }

    if (ext && my_strcmp(ext, extension) == 0){
      if (exam_mode &&
          (my_strcmp(s_, "session.xw") != 0 &&
           my_strcmp(s_, "session.xw.tns") != 0 &&
           my_strcmp(s_, "session.py") != 0 &&
           my_strcmp(s_, "session.py.tns") != 0))
        continue;

      strncpy(os_filenames[cur], s_, FILENAME_MAXSIZE - 1);
      os_filenames[cur][FILENAME_MAXSIZE - 1] = 0;
      filenames[cur] = os_filenames[cur];
      ++cur;
    }
  }

  closedir(dir);
  filenames[cur] = NULL;

  if (cur > 0){
    qsort(filenames, cur, sizeof(const char *), c_trialpha);
  }

  return cur;
}

int os_draw_string(int x,int y,int c,int bg,const char * s,int fake){
  if (fake)
    return x+strlen(s)*8;
  return vGL_putString(x,y+prime_statusarea+2,s,c_rgb565to888(c),c_rgb565to888(bg),16);
}

int os_draw_string_medium(int x,int y,int c,int bg,const char * s,int fake){
  if (fake)
    return x+strlen(s)*7;
  return vGL_putString(x,y+prime_statusarea+2,s,c_rgb565to888(c),c_rgb565to888(bg),14);
}

int os_draw_string_small(int x,int y,int c,int bg,const char * s,int fake){
  if (fake)
    return x+strlen(s)*6;
  return vGL_putString(x,y+prime_statusarea,s,c_rgb565to888(c),c_rgb565to888(bg),12);
}

const int statuscolor=COLOR_CYAN;
void statuslinemsg(const char * msg){
  os_fill_rect(0,-prime_statusarea,LCD_WIDTH_PX-90,prime_statusarea,statuscolor);
  os_draw_string(0,-prime_statusarea,SDK_BLACK,statuscolor,msg,false);
}

void display_time(){
  int h,m,s;
  get_hms(&h,&m,&s);
  char msg[10];
  msg[0]=' ';
  msg[1]='0'+(h/10);
  msg[2]='0'+(h%10);
  msg[3]= 'h';
  msg[4]= ('0'+(m/10));
  msg[5]= ('0'+(m%10));
  msg[6]=0;
  //msg[6]= 'm';
  //msg[7] = ('0'+(s/10));
  //msg[8] = ('0'+(s%10));
  //msg[9]=0;
  int bg=exam_bg();
  os_fill_rect(LCD_WIDTH_PX-50,-prime_statusarea,50,prime_statusarea,bg); // the time at the right
  os_draw_string_medium(LCD_WIDTH_PX-50,-prime_statusarea,SDK_BLACK,bg,msg,false);
}

#define ADC_RAW_PATH   "/sys/bus/iio/devices/iio:device0/in_voltage1_raw"
#define ADC_SCALE_PATH "/sys/bus/iio/devices/iio:device0/in_voltage_scale"
#define AC_ONLINE_PATH "/sys/class/power_supply/pf1550-charger/online"

/* Facteur du pont diviseur HP : (120k + 300k) / 300k = 1.4 */
#define DIVIDER_FACTOR   1.4
/* Seuil et offsets empiriques HP */
#define STAGE_THRESHOLD_MV 3760.0
#define OFFSET_STAGE1_MV   46.0   /* si VBAT > seuil */
#define OFFSET_STAGE2_MV   22.0   /* si VBAT <= seuil */

static int read_double_file(const char *path, double *out){
  int fd = open(path, O_RDONLY);
  char buf[64];
  ssize_t n;
  if (fd<0) return 0;
  n = read(fd, buf, sizeof(buf)-1);
  close(fd);
  if (n <= 0) return 0;
  buf[n] = '\0';
  *out = atof(buf);
  return 1;
}

static int read_int_file(const char *path, int *out){
  int fd = open(path, O_RDONLY);
  char buf[32];
  ssize_t n;
  if (fd<0) return 0;
  n = read(fd, buf, sizeof(buf)-1);
  close(fd);
  if (n <= 0) return 0;
  buf[n] = '\0';
  *out = atoi(buf);
  return 1;
}

static int mv_to_percent(double vbat_mv){
  if (vbat_mv <= 3500.0) return 0;
  if (vbat_mv <= 3663.0) return 25;
  if (vbat_mv <= 3699.0) return 50;
  if (vbat_mv <= 3862.0) return 75;
  return 100;
}

int battery_level(){
#ifdef TARGET_ARM
  double raw = 0, scale = 0;
  double vpin_mv, vbat_mv;
  int pct;
  int ac_online = 0;  
  if (!read_double_file(ADC_RAW_PATH, &raw))
    return -1;
  if (!read_double_file(ADC_SCALE_PATH, &scale))
    return -1;
  if (0){
    int v;
    if (read_int_file(AC_ONLINE_PATH, &v)) {
      ac_online = (v != 0);
    }
    if (ac_online)
      pct = 100; /* comme HP force 100% quand le chargeur est branche */
  }
  vpin_mv = raw*scale;
  vbat_mv = vpin_mv*DIVIDER_FACTOR;
  vbat_mv += (vbat_mv>STAGE_THRESHOLD_MV)? OFFSET_STAGE1_MV : OFFSET_STAGE2_MV;
  pct = mv_to_percent(vbat_mv);
  return pct;
#else
  return 100;
#endif
}

void (*offon_handler)(const void * param)=0;
const void * offon_param=0;
void (*autosave_handler)(const void * param)=0; // the session saved without a dialog (the web app hidden)
const void * autosave_param=0;
volatile unsigned prime_keydown;
volatile unsigned prime_mousex,prime_mousey,prime_event;
volatile unsigned prime_keydown=0;
volatile unsigned prime_pushx=0,prime_pushy=0,prime_mousex=0,prime_mousey=0,prime_event=0,prime_pushcount=0,prime_movecount=0,prime_releasecount=0;
int prime_shift=0;
int prime_alpha=0,prevalpha=0;
int prime_select=false;
#define prime_statusline_x (LCD_WIDTH_PX-90) // the battery at the right of the status line
void statusline(int mode){
  char msg[16]={0};
  int bg=exam_bg(); // will be replaced for shift/alpha
  int fg=SDK_BLACK;
  if (prime_alpha==1){
    strcpy(msg,"1alph");
    bg=G2_ALPHA;
    fg=SDK_WHITE;
  }
  else if (prime_alpha==3){
    strcpy(msg,"1ALPH");
    bg=G2_ALPHA;
    fg=SDK_WHITE;
  }
  else if (prime_alpha==4){
    strcpy(msg,"alock");
    bg=G2_ALPHA;
    fg=SDK_BLACK;
  }
  else if (prime_alpha==6){
    strcpy(msg,"ALOCK");
    bg=G2_ALPHA;
    fg=SDK_BLACK;
  }    
  else if (prime_shift){
    strcpy(msg,"shift");
    bg=G2_SHIFT;
    fg=SDK_WHITE;
  }
  else {
    int i=battery_level(); // g1_bat.level;
#if 0
    if (i<=5)
      strcpy(msg," BAT!");
    else if (i<=25)
      strcpy(msg," --- ");
    else if (i<=50)
      strcpy(msg," +-- ");
    else if (i<=75)
      strcpy(msg," ++- ");
    else
      strcpy(msg," +++ ");
#else
    if (i==100) i=99;
    sprintf(msg," %d%s ",i,"%");
#endif
  }
  os_fill_rect(prime_statusline_x,-prime_statusarea,LCD_WIDTH_PX,prime_statusarea,bg);
  os_draw_string_medium(prime_statusline_x,-prime_statusarea,fg,bg,msg,false);
  //rgbSetColor(0xff0000);
  //write_string(190,0," CAS ",false);    
  display_time();
  if (mode==0)
    return;
  sync_screen();
}

#if !defined __EMSCRIPTEN__ && defined __linux__ // linux/vt.h: not on macOS
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/vt.h>

static void switch_to_shell(void){
  int fd = open("/dev/tty0", O_RDWR);   /* alias vers le VT courant */
  if (fd < 0) { perror("open tty0"); return; }
  sdk_end();                   /* SDL_Quit() etc. */
  system("chvt 2");            /* bascule vers le shell */
  ioctl(fd, VT_WAITACTIVE, 1); /* bloque jusqu'à ce que tty1 redevienne actif */
  close(fd);
  sdk_init();                  /* ré-init SDL propre, on est bien revenu sur tty1 */
}
#endif

#define NKEYS 512
static Uint8 custom_keystate[NKEYS];

#include <stdio.h>
/* Valeurs de la vraie SDL 1.2 (celles attendues par scan) */
static int sdl2_to_sdl12(int sym) {
  fprintf(stdout,"sdl2to12 %i\n",sym);
#ifndef SDL2 // SDL2: standard keycodes (the codes of Emscripten's SDL 1 below)
  if (sym==1251)
    return 55; // home
  if (sym==1250)
    return 50; // alpha
#endif
  if (sym < 256){
#ifndef SDL2
    switch (sym) {
    case 43: return 0x3b; // -
    case 45: return 0x2c; // +
    case 46: return SDLK_PERIOD; // .
    case 48: return 0x27; // 0 
    case 52: return 50; // alpha
    }
#endif
    return sym;            /* ASCII : backspace, tab, return, esc, espace, chiffres, lettres, delete (127) */
  }
  switch (sym) {
    /* flèches et navigation */
    case SDLK_UP:       return 273;
    case SDLK_DOWN:     return 274;
    case SDLK_RIGHT:    return 275;
    case SDLK_LEFT:     return 276;
    case SDLK_INSERT:   return 277;
    case SDLK_HOME:     return 278;
    case SDLK_END:      return 279;
    case SDLK_PAGEUP:   return 280;
    case SDLK_PAGEDOWN: return 281;
    /* touches de fonction : F1..F12 = 282..293 */
    case SDLK_F1:  return 282;  case SDLK_F2:  return 283;
    case SDLK_F3:  return 284;  case SDLK_F4:  return 285;
    case SDLK_F5:  return 286;  case SDLK_F6:  return 287;
    case SDLK_F7:  return 288;  case SDLK_F8:  return 289;
    case SDLK_F9:  return 290;  case SDLK_F10: return 291;
    case SDLK_F11: return 292;  case SDLK_F12: return 293;
    /* modificateurs */
    case SDLK_RSHIFT: return 303;
    case SDLK_LSHIFT: return 304;
    case SDLK_RCTRL:  return 305;
    case SDLK_LCTRL:  return 306;
    case SDLK_RALT:   return 307;
    case SDLK_LALT:   return 308;
    /* pavé numérique : KP0..KP9 = 256..265 */
    case SDLK_KP0: return 256; case SDLK_KP1: return 257;
    case SDLK_KP2: return 258; case SDLK_KP3: return 259;
    case SDLK_KP4: return 260; case SDLK_KP5: return 261;
    case SDLK_KP6: return 262; case SDLK_KP7: return 263;
    case SDLK_KP8: return 264; case SDLK_KP9: return 265;
    case SDLK_KP_PERIOD:   return 266;
    case SDLK_KP_DIVIDE:   return 267;
    case SDLK_KP_MULTIPLY: return 268;
    case SDLK_KP_MINUS:    return 269;
    case SDLK_KP_PLUS:     return 270;
    case SDLK_KP_ENTER:    return 271;
    case SDLK_KP_EQUALS:   return 272;
    default: return -1;
  }
}

// the state of the keys (iskeydown, keydown in giac) after event e: the PC's keys, the virtual
// keyboard's (update_keyboard_state; sdk_run_worker: while a computation runs)
static void sdk_keystate_event(const SDL_Event * e){
    if (e->type ==SDL_MOUSEBUTTONDOWN){
      //printf("push x=%d y=%d count=%d\n",prime_pushx,prime_pushy,prime_pushcount);
      prime_mousex = prime_pushx = e->button.x/sdl_scale;
      prime_mousey = prime_pushy = e->button.y/sdl_scale;
      if (prime_pushy<prime_statusarea && prime_pushx>prime_statusline_x)
	custom_keystate[prime_shift?KEY_CTRL_RESERVE2:KEY_CTRL_RESERVE1]=1;
      else if (prime_pushy>=LCD_HEIGHT_PX){
	// virtual keyboard
	int keycode=sdl2_to_sdl12(vkeypad_scan_keycode(prime_mousex,prime_mousey,0,LCD_HEIGHT_PX));
	if (keycode != SDLK_UNKNOWN) {
	  if (keycode >= 0 && keycode < NKEYS)
	    custom_keystate[keycode] = 1;
	}
      }
      else ++prime_pushcount;
      return;
    }
    if (e->type ==SDL_MOUSEMOTION){
      prime_mousex = e->motion.x/sdl_scale;
      prime_mousey = e->motion.y/sdl_scale;
      ++prime_movecount;
      return;
    }
    if (e->type==SDL_MOUSEBUTTONUP){
      prime_mousex = e->motion.x/sdl_scale;
      prime_mousey = e->motion.y/sdl_scale;
      if (prime_pushy<prime_statusarea && prime_pushx>prime_statusline_x)
	custom_keystate[prime_shift?KEY_CTRL_RESERVE2:KEY_CTRL_RESERVE1]=0;
      else if (prime_pushy>=LCD_HEIGHT_PX){
	// virtual keyboard
	int keycode=sdl2_to_sdl12(vkeypad_scan_keycode(prime_mousex,prime_mousey,0,LCD_HEIGHT_PX));
	if (keycode != SDLK_UNKNOWN) {
	  if (keycode >= 0 && keycode < NKEYS) custom_keystate[keycode] = 0;
	}
      }
      else ++prime_releasecount;
      return;
    }
    if (e->type == SDL_KEYDOWN) {
#if defined __EMSCRIPTEN__ || defined SDL2
      int scancode = sdl2_to_sdl12(e->key.keysym.sym); // int: the SDL 1.2 codes go up to 308
#else
      int scancode = e->key.keysym.sym; // int: SDLK_UP etc. are > 255
#endif
      if (scancode >= 0 && scancode < NKEYS) custom_keystate[scancode] = 1;
    } else if (e->type == SDL_KEYUP) {
#if defined __EMSCRIPTEN__ || defined SDL2
      int scancode = sdl2_to_sdl12(e->key.keysym.sym); // int: the SDL 1.2 codes go up to 308
#else
      int scancode = e->key.keysym.sym; // int: SDLK_UP etc. are > 255
#endif
      if (scancode >= 0 && scancode < NKEYS) custom_keystate[scancode] = 0;
    }
  }
void update_keyboard_state() {
#if !defined __EMSCRIPTEN__
  if (sdk_in_worker()) return; // (SDL in the main thread only)
#endif
  memset(custom_keystate,0,NKEYS);
  SDL_Event event;
  SDL_PumpEvents();
  while (SDL_PollEvent(&event))
    sdk_keystate_event(&event);
#if !defined __EMSCRIPTEN__ && defined __linux__
  if (0 && custom_keystate[0] && custom_keystate[SDLK_s]){
    switch_to_shell();
  }
#endif
}

int iskeydown(int key) {
  if (key >= 0 && key < NKEYS) {
    return custom_keystate[key];
  }
  return 0;
}

int isKeyPressed(int key){
#if !defined __EMSCRIPTEN__
  if (sdk_in_worker()) return 0; // (SDL in the main thread only)
#endif
  SDL_PumpEvents();
  Uint8 *keystate = SDL_GetKeyState(NULL);
#if 0
  for (int j=0;j<SDLK_LAST;++j){
    if (keystate[j]!=0)
      printf("iskeydown j=%d %d key=%d\n",j,SDLK_LAST,key);
  }
#endif
#ifdef SDL2 // indexed by scancodes
  if (key >= 0){
    const SDL_Scancode sc=SDL_GetScancodeFromKey(key);
    return sc!=SDL_SCANCODE_UNKNOWN && keystate[sc]!=0;
  }
#else
  if (key >= 0 && key < SDLK_LAST){
    return keystate[key]!=0;
  }
#endif
#if 0
  SDL_Event event; int raw=-1;
  while (SDL_PollEvent(&event)) {
    switch (event.type) {
      case SDL_KEYDOWN:
	raw=event.key.keysym.sym;
	printf("iskeydown poll %d\n",raw);
	if (key==raw)
	  return 1;
    }
  }
#endif
  return 0;
}

void wait_no_key_pressed(){
#if !defined __EMSCRIPTEN__
  if (sdk_in_worker()) return; // (SDL in the main thread only)
#endif
  SDL_PumpEvents();
  SDL_Event event;
  while (1){
    while (SDL_PollEvent(&event)){
      if (event.type == SDL_QUIT) return;
    }
    int numkeys = 0;
    Uint8 *keystate = SDL_GetKeyState(&numkeys);
    int pressed = 0;
    for (int i = 0; i < numkeys; ++i){
      if (keystate[i]){
        pressed = 1;
        break;
      }
    }
    if (!pressed) break;
    SDL_Delay(10);
  }
}

int clear_events(){
#if !defined __EMSCRIPTEN__
  if (sdk_in_worker()) return 0; // (SDL in the main thread only)
#endif
  SDL_Event event;
  while (sdl_pushed){
    if (SDL_PollEvent(&event)){
      printf("clear event %i %i\n", event.type, SDL_MOUSEBUTTONUP);
      if (event.type==SDL_MOUSEBUTTONUP){
        sdl_pushed=false;
        break;
      }
    }
    SDL_Delay(100);
  }
  while (SDL_PollEvent(&event)){
    if (event.type == SDL_QUIT)
      return 0;
  }
  return 1;
}

int wait_key_released(int T){
#if !defined __EMSCRIPTEN__
  if (sdk_in_worker()) return 0; // (SDL in the main thread only)
#endif
  SDL_Event event;
  Uint32 start = SDL_GetTicks();
  while (1){
    while (SDL_PollEvent(&event)){
      if (event.type == SDL_QUIT) return 0;
    }
    int numkeys = 0;
    Uint8 *keystate = SDL_GetKeyState(&numkeys);
    int pressed = 0;
    for (int i = 0; i < numkeys; ++i){
      if (keystate[i]){
        pressed = 1;
        break;
      }
    }
    if (!pressed) return 1;
    if (T > 0 && (int)(SDL_GetTicks() - start) >= T) return 0;
    SDL_Delay(10);
  }
}

#define SHIFTALPHA(x, y, z) (prime_alpha ? ((prime_alpha & 2) ? (z) - 0x20 : (z)) : prime_shift ? (y) : (x))
#define SHIFTCTRL(x, y, z)  (prime_alpha ? (z) : prime_shift ? (y) : (x))
#define SHIFT(x, y)        SHIFTCTRL(x, y, x)
#define CTRL(x, y)         SHIFTCTRL(x, x, y)
#define NORMAL(x)          SHIFTCTRL(x, x, x)

int prime_translate(int k,int arm) {
  if (k == KEY_MOUSE_PUSH || k == KEY_MOUSE_MOVE) {
    return k;
  }

  // --- Touches de direction ---
  if (k==SDLK_LEFT)  return SHIFT(KEY_CTRL_LEFT, KEY_SHIFT_LEFT);
  if (k==SDLK_RIGHT) return SHIFT(KEY_CTRL_RIGHT, KEY_SHIFT_RIGHT);
  if (k==SDLK_UP)    return SHIFT(KEY_CTRL_UP, KEY_CTRL_PAGEUP);
  if (k==SDLK_DOWN)  return SHIFT(KEY_CTRL_DOWN, KEY_CTRL_PAGEDOWN);

  // --- Touches système & Édition ---
  if (k==SDLK_RETURN || k==SDLK_KP_ENTER) return SHIFT(KEY_CTRL_EXE, '\n');
  if (k==SDLK_BACKSPACE)                    return KEY_CTRL_DEL;
  if (k==SDLK_ESCAPE)                       return SHIFT(KEY_CTRL_EXIT, KEY_CTRL_AC);
  printf("prime_translate 0x%x arm=%i\n",k,arm);
  // --- Touches de fonctions supérieures (Row 4 & Row 5 du DTS) ---
  if (k==0x136 || k==0x137 || k==SDLK_HOME || k==SDLK_LMETA)                       return SHIFT(KEY_CTRL_HOME, KEY_CTRL_SETUP);
  if (k==SDLK_MENU)                         return SHIFT(KEY_CTRL_MENU, KEY_CTRL_PASTE); 
  if (k==SDLK_F1)                           return SHIFT(KEY_CTRL_F1, KEY_CTRL_F7);     // Symb
  if (k==SDLK_F2)                           return SHIFT(KEY_CTRL_F2, KEY_CTRL_F8);     // Plot
  if (k==SDLK_F3)                           return SHIFT(KEY_CTRL_F3, KEY_CTRL_F9);     // Num
  if (k==SDLK_TAB)                          return SHIFT('\t', KEY_CTRL_USER);          // Help
  if (k==SDLK_F5)                           return SHIFT(KEY_CTRL_VIEW, KEY_CTRL_CLIP);  // View
  if (k==SDLK_F6)                           return SHIFT(KEY_CTRL_F6, KEY_CTRL_F10);    // Menu
  if (k==SDLK_LCTRL || k==SDLK_RCTRL)     return SHIFT(KEY_CTRL_CAS, KEY_CTRL_F11);   // CAS
  if (k==0xf9) return '%';
  if (arm){
    // --- Pavé alphabétique / Matrice principale ---
    if (k==SDLK_a) return SHIFTALPHA(KEY_CTRL_VARS, KEY_CTRL_INS, 'a');
    if (k==SDLK_b) return SHIFTALPHA(KEY_CTRL_CATALOG, 'B', 'b');
    if (k==SDLK_c) return SHIFTALPHA(KEY_EQW_TEMPLATE, 'C', 'c');
    if (k==SDLK_d) return SHIFTALPHA('x', 't', 'd');
    if (k==SDLK_e) return SHIFTALPHA(KEY_CTRL_MIXEDFRAC, 'E', 'e');
    if (k==SDLK_f) return SHIFTALPHA(KEY_CHAR_POW, KEY_CHAR_POWROOT, 'f');
    if (k==SDLK_g) return SHIFTALPHA(KEY_CHAR_SIN, KEY_CHAR_ASIN, 'g');
    if (k==SDLK_h) return SHIFTALPHA(KEY_CHAR_COS, KEY_CHAR_ACOS, 'h');
    if (k==SDLK_i) return SHIFTALPHA(KEY_CHAR_TAN, KEY_CHAR_ATAN, 'i');
    if (k==SDLK_j) return SHIFTALPHA(KEY_CHAR_LN, KEY_CHAR_EXPN, 'j');
    if (k==SDLK_k) return SHIFTALPHA(KEY_CHAR_LOG, KEY_CHAR_EXPN10, 'k');
    if (k==SDLK_l) return SHIFTALPHA(KEY_CHAR_SQUARE, KEY_CHAR_ROOT, 'l');
    if (k==SDLK_m) return SHIFTALPHA(KEY_CHAR_LPAR, '|', 'm');
    if (k==SDLK_n) return SHIFTALPHA(KEY_CHAR_RPAR, '\'', 'n');
    if (k==SDLK_o) return SHIFTALPHA(',', '\\', 'o');
    if (k==SDLK_p) return SHIFTALPHA(KEY_CHAR_EXP, KEY_CHAR_STORE, 'p');
    if (k==SDLK_q || k==SDLK_7) return SHIFTALPHA('7', KEY_CTRL_F13, 'q');
    // if (k==SDLK_7) return 'q'; 
    if (k==SDLK_r || k==SDLK_8) return SHIFTALPHA('8', KEY_CHAR_ACCOLADES, 'r');
    // if (k==SDLK_8) return 'r'; // Reçu si ALPHA + R combinés
    if (k==SDLK_s || k==SDLK_9) return SHIFTALPHA('9', '!', 's');
    // if (k==SDLK_9) return 's'; // Reçu si ALPHA + S combinés
    if (k==SDLK_t) return SHIFTALPHA('/', KEY_CHAR_RECIP, 't');
    if (k==SDLK_u || k==SDLK_4)     return SHIFTALPHA('4', KEY_CTRL_F7, 'u');
    if (k==SDLK_v || k==SDLK_5)     return SHIFTALPHA('5', KEY_CHAR_CROCHETS, 'v');
    if (k==SDLK_w || k==SDLK_6)     return SHIFTALPHA('6', '<', 'w');
    if (k==SDLK_x || k==SDLK_ASTERISK || k==SDLK_KP_MULTIPLY) return SHIFTALPHA('*', '>', 'x');
    if (k==SDLK_y || k==SDLK_1)     return SHIFTALPHA('1', KEY_CTRL_PRGM, 'y');
    if (k==SDLK_z || k==SDLK_2)     return SHIFTALPHA('2', 'i', 'z');
    if (k==0x2f || k==SDLK_3)     return SHIFTALPHA('3', KEY_CHAR_PI, '#');
    if (k==0x2c || k==SDLK_MINUS) return SHIFTALPHA('-', KEY_CHAR_PI, ':');
    if (k==0x27 || k==SDLK_0)     return SHIFTALPHA('0', '\'', '"');
    if (k==SDLK_PERIOD) return SHIFT('.', '=');
    if (k==SDLK_SPACE) return SHIFT(' ','_');
    if (k==0x3b || k==SDLK_PLUS)   return SHIFTALPHA('+', KEY_CHAR_ANS, ';');
  } else {
    if (k==0x2c) return SHIFT(',',azerty?'?':'<');
    if (k==SDLK_a) return SHIFT('a','A');
    if (k==SDLK_b) return SHIFT('b', 'B');
    if (k==SDLK_c) return SHIFT('c','C');
    if (k==SDLK_d) return SHIFT('d','D');
    if (k==SDLK_e) return SHIFT('e','E');
    if (k==SDLK_f) return SHIFT('f','F');
    if (k==SDLK_g) return SHIFT('g','G');
    if (k==SDLK_h) return SHIFT('h','H');
    if (k==SDLK_i) return SHIFT('i','I');
    if (k==SDLK_j) return SHIFT('j','J');
    if (k==SDLK_k) return SHIFT('k','K');
    if (k==SDLK_l) return SHIFT('l','L');
    if (k==SDLK_m) return SHIFT('m','M');
    if (k==SDLK_n) return SHIFT('n','N');
    if (k==SDLK_o) return SHIFT('o','O');
    if (k==SDLK_p) return SHIFT('p','P');
    if (k==SDLK_q) return SHIFT('q','Q');
    // if (k==SDLK_7) return 'q'; 
    if (k==SDLK_r) return SHIFT('r','R');
    // if (k==SDLK_8) return 'r'; // Reçu si ALPHA + R combinés
    if (k==SDLK_s) return SHIFT('s','S');
    // if (k==SDLK_9) return 's'; // Reçu si ALPHA + S combinés
    if (k==SDLK_t) return SHIFT('t','T');
    if (k==SDLK_u )     return SHIFT('u','U');
    if (k==SDLK_v )     return SHIFT('v','V');
    if (k==SDLK_w )     return SHIFT('w', 'W');
    if (k==SDLK_x ) return SHIFT('x','X');
    if (k==SDLK_y)     return SHIFT('y','Y');
    if (k==SDLK_z)     return SHIFT('z','Z');
    // azerty kbd
    if (azerty){
      if (k==SDLK_AMPERSAND || k=='1')  return SHIFT('&','1');
      if (k==233 || k=='2')             return SHIFT('~','2'); // é (SDLK_WORLD_0)
      if (k==SDLK_QUOTEDBL || k=='3')   return SHIFT('"','3');
      if (k==SDLK_QUOTE || k=='4')      return SHIFT('\'','4');
      if (k==SDLK_LEFTPAREN || k=='5')  return SHIFT('(','5');
      if (k==SDLK_MINUS || k=='6')      return SHIFT('-','6');
      if (k==232 || k=='7')             return SHIFT('`','7'); // è (SDLK_WORLD_1)
      if (k==SDLK_UNDERSCORE || k=='8') return SHIFT('_','8');
      if (k==231 || k=='9')             return SHIFT('^','9'); // ç (SDLK_WORLD_2)
      if (k==224 || k=='0')             return SHIFT('@','0'); // à (SDLK_WORLD_3)    }
      if (k==0x29)            return SHIFT(')',']'); 
      if (k==0x3d)            return SHIFT('=','+'); 
      if (k==0x5e)            return SHIFT('^','['); 
      if (k==0x24)            return SHIFT('$','{'); 
      if (k==0x75)            return SHIFT('|','%'); 
      if (k==0x2a || k==0x21)            return SHIFT('*','^'); 
      if (k==0x3a)            return SHIFT(':','/'); 
      if (k==0x3b)   return SHIFT(';','.');
    }
    if (k==SDLK_PERIOD) return SHIFT('.', azerty?'=':'>');
    if (k=='0')  return SHIFT('0',')');
    if (k=='1')  return SHIFT('1','!');
    if (k=='2')  return SHIFT('2','@');
    if (k=='3')  return SHIFT('3','#');
    if (k=='4')  return SHIFT('4','$');
    if (k=='5')  return SHIFT('5','%');
    if (k=='6')  return SHIFT('6','^');
    if (k=='7')  return SHIFT('7','&');
    if (k=='8')  return SHIFT('8','*');
    if (k=='9')  return SHIFT('9','(');
    if (k==0x5b)  return SHIFT('[','{');
    if (k==0x5d)  return SHIFT(']','}');
    if (k=='=')  return SHIFT('=','+');
    if (k=='/') return SHIFT('/','?');
    if (k==SDLK_3)     return SHIFTALPHA('3', KEY_CHAR_PI, '#');
    if (k==0x2c || k==SDLK_MINUS) return SHIFTALPHA('-', KEY_CHAR_PI, ':');
    if (k==0x27) return SHIFT('\'','"');
    if (k==SDLK_0)     return SHIFTALPHA('0', '\'', '"');
    if (k==SDLK_SPACE) return SHIFT(' ','_');
    if (k==0x3b) return SHIFT(';',':');
    if (k==0x5c) return SHIFT('\\','|');
    if (k==SDLK_PLUS)   return SHIFTALPHA('+', KEY_CHAR_ANS, ';');
  }
  return 0;
}

static int menu_nitems=6; // items of the menu line (mouse clicks: F1..F6, or F1..F5 for the TI)
static char menu_line[256]=""; // the menu line drawn (Numworks style: the key of the legend clicked)
static int menu_cw=8; // its char width

// Numworks style menu line ("shift-EXE menu|1 algb|2 calc|..."): the key of the legend at x,
// -1 if the menu line is not Numworks style, 0 if no key
static int menu_legend_key(int x){
  int numworks=1,i0=0;
  for (int i=0;;++i){ // each item starts with shift-EXE or a digit
    if (menu_line[i]=='|' || menu_line[i]==0){
      while (menu_line[i0]==' ')
        ++i0;
      if (!(menu_line[i0]>='0' && menu_line[i0]<='9') && strncmp(menu_line+i0,"shift-EXE",9))
        numworks=0;
      if (!menu_line[i])
        break;
      i0=i+1;
    }
  }
  if (!numworks || !menu_line[0])
    return -1;
  int c=x/menu_cw,l=strlen(menu_line);
  if (c>=l)
    return 0;
  while (c>0 && menu_line[c-1]!='|') // start of the item
    --c;
  while (menu_line[c]==' ')
    ++c;
  if (!strncmp(menu_line+c,"shift-EXE",9))
    return KEY_CTRL_MENU;
  if (menu_line[c]>='0' && menu_line[c]<='9'){ // as shift+digit on the Numworks keyboard
    const int n=sizeof(numworks_keypad)/sizeof(vkey);
    for (int i=0;i<n;++i){
      if (numworks_keypad[i].main[0]==menu_line[c] && !numworks_keypad[i].main[1])
        return numworks_keypad[i].code[1];
    }
  }
  return 0;
}

void displaymenu(const char * menu,int menubg){
  statusline(0);
#ifndef TARGET_ARM
  static int drawn_shift=0; // the shift key highlighted when shift is active
  if (buffer && drawn_shift!=prime_shift){
    drawn_shift=prime_shift;
    draw_g2_keyboard(buffer);
  }
#endif
  if (!menu){
    sync_screen();
    return;
  }
  int n=1;
  for (const char * ptr=menu;*ptr;++ptr){
    if (*ptr=='|')
      ++n;
  }
  menu_nitems=(strstr(menu,"shift-EXE") || n<2)?6:n; // Numworks style help line: F1..F6
  os_fill_rect(0,LCD_HEIGHT_PX-2*prime_statusarea,LCD_WIDTH_PX,prime_statusarea,menubg);
  strncpy(menu_line,menu,sizeof(menu_line)-1);
  menu_line[sizeof(menu_line)-1]=0;
  menu_cw=(int)strlen(menu)*8>LCD_WIDTH_PX?6:8;
  if (LCD_WIDTH_PX>VIR_LCD_PIX_W && n>=2 && n<=12 && !strstr(menu,"shift-EXE")){
    // a wider screen: each item centered in its part of the line (the part a click gives), | between
    const int y=LCD_HEIGHT_PX-2*prime_statusarea;
    char item[64];
    const char * p=menu;
    for (int i=0;i<n;++i){
      const char * e=strchr(p,'|');
      if (!e) e=p+strlen(p);
      while (p<e && *p==' ') ++p;
      int l=e-p;
      while (l>0 && p[l-1]==' ') --l;
      if (l>63) l=63;
      memcpy(item,p,l);
      item[l]=0;
      const int x0=i*LCD_WIDTH_PX/n,x1=(i+1)*LCD_WIDTH_PX/n;
      if (l*8<=x1-x0-8)
        os_draw_string(x0+(x1-x0-l*8)/2,y,0,menubg,item,false);
      else
        os_draw_string_small(x0+(x1-x0-l*6)/2,y+3,0,menubg,item,false);
      if (i)
        os_draw_string(x0-4,y,0,menubg,"|",false);
      p=*e?e+1:e;
    }
    sync_screen();
    return;
  }
  if (menu_cw==6) // too long: small font
    os_draw_string_small(0,LCD_HEIGHT_PX-2*prime_statusarea+3,0,menubg,menu,false);
  else
    os_draw_string(0,LCD_HEIGHT_PX-2*prime_statusarea,0,menubg,menu,false);
  sync_screen();
}


static void write_sysfs(const char *path, const char *val) {
  int fd = open(path, O_WRONLY);
  if (fd >= 0) {
    write(fd, val, __builtin_strlen(val));
    close(fd);
  }
}

#if 0
static int dir_exists(const char *path) {
  struct stat st;
  return (stat(path, &st) == 0 && S_ISDIR(st.st_mode));
}
#else
static int dir_exists(const char *path) {
  DIR *d = opendir(path);
  if (d) {
    closedir(d);
    return 1;
  }
  return 0;
}
#endif

#if 1 // add keyboard unbind/bind
char *find_evdev_by_name(const char *match){
  FILE *f = fopen("/proc/bus/input/devices", "r");
  if (!f)
    return NULL;
  
  char line[256];
  int in_matching_block = 0;
  char *result = NULL;
  
  while (fgets(line, sizeof(line), f)) {
    if (line[0] == 'N' && strstr(line, "Name=")) {
      in_matching_block = (strstr(line, match) != NULL);
    } else if (in_matching_block && line[0] == 'H' && strstr(line, "Handlers=")) {
      char *p = strstr(line, "event");
      if (p) {
        int n = atoi(p + 5);
        char buf[32];
        snprintf(buf, sizeof(buf), "/dev/input/event%d", n);
        result = strdup(buf);
      }
      break;
    } else if (line[0] == '\n') {
      /* ligne vide = fin du bloc pour ce device */
      in_matching_block = 0;
    }
  }
  
  fclose(f);
  return result;
}

void SysPowerOff(void) {
  sdk_end();
  usleep(100000);

  write_sysfs("/sys/class/firmware/timeout", "1");

  int touch_present = file_exists("/sys/bus/i2c/drivers/Goodix-TS/1-0014");
  if (touch_present) {
    write_sysfs("/sys/bus/i2c/drivers/Goodix-TS/unbind", "1-0014");
    usleep(10000);
  }

  int kpp_present = file_exists("/sys/bus/platform/drivers/imx-keypad/20b8000.kpp");
  // kpp_present = 0;
  if (kpp_present) {
    write_sysfs("/sys/bus/platform/drivers/imx-keypad/unbind", "20b8000.kpp");
    usleep(10000);
  }

  write_sysfs("/sys/power/state", "mem");

  if (kpp_present) {
    usleep(200000);
    write_sysfs("/sys/bus/platform/drivers/imx-keypad/bind", "20b8000.kpp");
  }

  if (dir_exists("/sys/bus/i2c/drivers/Goodix-TS") &&
      !file_exists("/sys/bus/i2c/drivers/Goodix-TS/1-0014")) {
    usleep(200000);
    write_sysfs("/sys/bus/i2c/drivers/Goodix-TS/bind", "1-0014");
    char *tsdev = find_evdev_by_name("Goodix");
    if (tsdev) {
#ifdef _WIN32 // (MinGW, ucrt64: no setenv)
      _putenv_s("TSLIB_TSDEVICE", tsdev);
#else
      setenv("TSLIB_TSDEVICE", tsdev, 1);
#endif
      free(tsdev);
    }    
  }

  usleep(100000);
  sdk_init();
}
#else

void SysPowerOff(void) {
  sdk_end();
  usleep(100000); 
  //printf("OFF\n"); return;
  // echo 1 > /sys/class/firmware/timeout
  write_sysfs("/sys/class/firmware/timeout", "1");

  // if [ -e /sys/bus/i2c/drivers/Goodix-TS/1-0014 ]; then
  //     echo "1-0014" > /sys/bus/i2c/drivers/Goodix-TS/unbind
  //     sleep 0.01
  // fi
  if (file_exists("/sys/bus/i2c/drivers/Goodix-TS/1-0014")) {
    write_sysfs("/sys/bus/i2c/drivers/Goodix-TS/unbind", "1-0014");
    usleep(10000); // 10 ms
  }

  // echo mem > /sys/power/state (mise en veille suspend-to-RAM)
  write_sysfs("/sys/power/state", "mem");

  // --- Le processeur reprend ici après le réveil ---

  // if [ -d /sys/bus/i2c/drivers/Goodix-TS ] && [ ! -e /sys/bus/i2c/drivers/Goodix-TS/1-0014 ]; then
  //     sleep 0.2
  //     echo "1-0014" > /sys/bus/i2c/drivers/Goodix-TS/bind
  // fi
  if (dir_exists("/sys/bus/i2c/drivers/Goodix-TS") && 
      !file_exists("/sys/bus/i2c/drivers/Goodix-TS/1-0014")) {
    usleep(200000); // 200 ms
    write_sysfs("/sys/bus/i2c/drivers/Goodix-TS/bind", "1-0014");
  }
  usleep(100000); 
  sdk_init();
}
#endif

#define BRIGHTNESS_PATH "/sys/class/backlight/backlight/brightness"
#define MAX_BRIGHTNESS_PATH "/sys/class/backlight/backlight/max_brightness"

// Lit un entier depuis un fichier sysfs
static int read_sysfs_int(const char *path) {
  int fd = open(path, O_RDONLY);
  if (fd < 0) return -1;
  char buf[16] = {0};
  ssize_t bytes_read = read(fd, buf, sizeof(buf) - 1);
  close(fd);
  if (bytes_read <= 0) return -1;
  return atoi(buf);
}

// Écrit un entier dans un fichier sysfs
static int write_sysfs_int(const char *path, int val) {
  int fd = open(path, O_WRONLY);
  if (fd < 0) return -1;
  char buf[16];
  int len = snprintf(buf, sizeof(buf), "%d\n", val);
  ssize_t bytes_written = write(fd, buf, len);
  close(fd);
  return (bytes_written == len) ? 0 : -1;
}

// Fonction d'incrémentation du rétroéclairage
void increase_backlight(int step) {
  int current=read_sysfs_int(BRIGHTNESS_PATH);
  if (current<0) {
    perror("Error brightness path");
    return;
  }
  int max_val=read_sysfs_int(MAX_BRIGHTNESS_PATH);
  if (max_val<0) 
    max_val=255; 
  int next_val=current+step;
  if (next_val>max_val)
    next_val=max_val;
  if (write_sysfs_int(BRIGHTNESS_PATH, next_val) < 0) {
    perror("Error writing brightness");
  }
}

void decrease_backlight(int step) {
  int current=read_sysfs_int(BRIGHTNESS_PATH);
  if (current<0) {
    perror("Error brightness path");
    return;
  }
  int max_val=read_sysfs_int(MAX_BRIGHTNESS_PATH);
  if (max_val<0) 
    max_val=255; 
  int next_val=current-step;
  if (next_val<1)
    next_val=1;
  if (write_sysfs_int(BRIGHTNESS_PATH, next_val) < 0) {
    perror("Error writing brightness");
  }
}


#if defined KHICAS_TEST && !defined TARGET_ARM && !defined __EMSCRIPTEN__
// test harness (host only, make -f Makefile.test): KHICAS_KEYS=file of whitespace separated
// tokens, replayed as keys; a number: that key code; "s:text": its characters; "S:" the rest of
// the line typed (spaces kept); "L:" the rest of the line pasted on the edit line (the console
// gets it as KEY_CTRL_PASTE, no 2D editor); a name (EXE EXIT UP DOWN LEFT RIGHT DEL F1..F6 AC
// MENU OK SPACE); "SHOT:file.bmp": the screen saved; "TAP:x,y": a touch; "QUIT": the session
// saved, the application closed (Esc to every dialog then); "KILL": exit at once
void khicas_test_paste(const char * s); // khicas_test.cc
static FILE * khicas_test_f=0;
static int khicas_test_inited=0,khicas_test_quit=0;
static char khicas_test_buf[4096]; static int khicas_test_pos=-1;
static int khicas_test_key(){
  if (!khicas_test_inited){
    khicas_test_inited=1;
    const char * fn=getenv("KHICAS_KEYS");
    if (fn) khicas_test_f=fopen(fn,"r");
  }
  if (khicas_test_quit){ // the session saved: its dialogs (QR code) dismissed
    if (++khicas_test_quit>1000) exit(2);
    return KEY_CTRL_EXIT;
  }
  if (!khicas_test_f) return -1;
  for (;;){
    if (khicas_test_pos>=0){
      char c=khicas_test_buf[khicas_test_pos];
      if (c){ ++khicas_test_pos; return (unsigned char)c; }
      khicas_test_pos=-1;
    }
    char tok[4096];
    if (fscanf(khicas_test_f,"%4095s",tok)!=1){ fclose(khicas_test_f); khicas_test_f=0; exit(0); }
    if (!strncmp(tok,"s:",2)){ strcpy(khicas_test_buf,tok+2); khicas_test_pos=0; continue; }
    if (!strncmp(tok,"S:",2) || !strncmp(tok,"L:",2)){ // the rest of the line
      char rest[4096]="";
      if (!fgets(rest,sizeof(rest),khicas_test_f)) rest[0]=0;
      size_t n=strlen(rest);
      while (n && (rest[n-1]=='\n' || rest[n-1]=='\r')) rest[--n]=0;
      char line[8192];
      snprintf(line,sizeof(line),"%s%s",tok+2,rest);
      if (tok[0]=='L'){ khicas_test_paste(line); return KEY_CTRL_PASTE; }
      strcpy(khicas_test_buf,line); khicas_test_pos=0; continue;
    }
    if (!strncmp(tok,"SHOT:",5)){ sync_screen(); SDL_SaveBMP(SDL_GetVideoSurface(),tok+5); continue; }
    if (!strcmp(tok,"QUIT")){ khicas_test_quit=1; return KEY_SHUTDOWN; } // the session saved
    if (!strcmp(tok,"KILL")) exit(0);
    if (!strncmp(tok,"TAP:",4)){ int x=0,y=0; sscanf(tok+4,"%d,%d",&x,&y); prime_mousex=prime_pushx=x; prime_mousey=prime_pushy=y; return KEY_MOUSE_PUSH; }
    static const struct { const char * n; int k; } names[]={
      {"EXE",KEY_CTRL_EXE},{"EXIT",KEY_CTRL_EXIT},{"UP",KEY_CTRL_UP},{"DOWN",KEY_CTRL_DOWN},
      {"LEFT",KEY_CTRL_LEFT},{"RIGHT",KEY_CTRL_RIGHT},{"DEL",KEY_CTRL_DEL},{"AC",KEY_CTRL_AC},
      {"F1",KEY_CTRL_F1},{"F2",KEY_CTRL_F2},{"F3",KEY_CTRL_F3},{"F4",KEY_CTRL_F4},{"F5",KEY_CTRL_F5},
      {"F6",KEY_CTRL_F6},{"MENU",KEY_CTRL_MENU},{"OK",KEY_CTRL_OK},{"SPACE",' '},{0,0}};
    for (int i=0;names[i].n;++i)
      if (!strcmp(tok,names[i].n)) return names[i].k;
    return atoi(tok);
  }
}
#endif

#if !defined __EMSCRIPTEN__
static int sdk_worker_menu_getkey(int allow_suspend,const char * menu,const char * menu_shift,const char * menu_alpha,int menubg); // below
#endif
int menu_getkey(int allow_suspend, const char *menu, const char *menu_shift, const char *menu_alpha, int menubg) {
#if !defined __EMSCRIPTEN__
  if (sdk_in_worker()) // the main thread reads it
    return sdk_worker_menu_getkey(allow_suspend,menu,menu_shift,menu_alpha,menubg);
#endif
  if (shutdown_state)
    return KEY_SHUTDOWN;
  prevalpha = prime_alpha;
  static int already_pressed = false;
  static Uint32 last_key_time = 0;
  displaymenu(prime_shift ? menu_shift : (prime_alpha ? menu_alpha : menu), menubg);
#if defined KHICAS_TEST && !defined TARGET_ARM && !defined __EMSCRIPTEN__
  { int tk=khicas_test_key(); if (tk>=0){ sync_screen(); return tk; } }
#endif
#ifndef TARGET_ARM
  // PC keyboard Shift/Ctrl: if released without another key, they act like the calculator
  // Shift key (sticky shift) or like the previous Ctrl behavior, otherwise they modify the keys
  // typed while they are held down, like on a PC (Ctrl+V paste, Ctrl+C copy)
  static int pc_mod_down=0,pc_mod_used=0;
#endif
  for (unsigned count=1;;++count) {
    // pasted text: one char per call
    int pc=paste_next();
    if (pc>=0)
      return pc;
#ifndef TARGET_ARM
    pc=hw_next(); // handwriting band
    if (pc>=0)
      return pc;
#endif
#ifdef __EMSCRIPTEN__
    pc=sdk_open_next(); // a file opened by the page (a LaTeX file)
    if (pc>0)
      return pc;
    pc=sdk_inject_next(); // a text sent by the page (a formula of a PDF beside the calculator)
    if (pc>0)
      return pc;
#endif
    if ( (count & 0x3f)==0)
      statusline(1); // sync time (about 6s., 256*25 ms)
    SDL_Event event;
    int raw_k = -1;
    int arm;
    const vkey * vk=0; // virtual keyboard key
    int vk_repeat=0; // vk from auto-repeat or mouse move (SDK keys ignored)
    static int vk_long=0; // the keyboard hidden (handwriting): a key held, its shifted function done
    int pc_shift=0,want_paste=0,want_copy=0;
    // --- Lecture non-bloquante des événements SDL ---
#ifdef TARGET_ARM
    arm=1;
#else
    arm=0;
#endif
    static unsigned last_repeat_time = 0;
    static unsigned last_push_time = 0;
    while (SDL_PollEvent(&event)) {
      switch (event.type) {
      case SDL_MOUSEBUTTONDOWN:
#ifndef TARGET_ARM
        if (hw_mouse(0,event.button.x/sdl_scale,event.button.y/sdl_scale))
          continue;
#endif
	last_push_time = last_repeat_time = SDL_GetTicks();
        sdl_pushed=true;
        vk_long=0;
        prime_mousex = prime_pushx = event.button.x/sdl_scale;
        prime_mousey = prime_pushy = event.button.y/sdl_scale;
        // printf("push x=%d y=%d\n",prime_pushx,prime_pushy);
        if (prime_pushy>LCD_HEIGHT_PX-prime_statusarea) // 2*
          break;
        return KEY_MOUSE_PUSH;
      case SDL_MOUSEMOTION:
#ifndef TARGET_ARM
        if (hw_mouse(1,event.motion.x/sdl_scale,event.motion.y/sdl_scale))
          continue;
#endif
	last_repeat_time = SDL_GetTicks();
        prime_mousex = event.motion.x/sdl_scale;
        prime_mousey = event.motion.y/sdl_scale;
        if (sdl_pushed && event.motion.state != 0) { // Clic maintenu + déplacement
          static Uint32 last_move_time = 0;
          Uint32 now = SDL_GetTicks();
          if (now - last_move_time >= 100 && now-last_push_time>150 && (!kbd_hidden || prime_pushy<LCD_HEIGHT_PX)) { // (hidden: a long press on the row below the screen, below; the screen: its drags); 150 ms after the push: a tap stays a tap, a drag starts soon
            // printf("move x=%d y=%d\n", prime_mousex, prime_mousey);
            last_move_time = now;
	    if (prime_mousey<LCD_HEIGHT_PX){
	      // the moves already queued (the app slower than the finger: a 3D rotation): the last
	      // position, not the oldest one (otherwise the drawing later and later behind the finger)
	      SDL_Event next;
	      while (SDL_PollEvent(&next)){
	        if (next.type==SDL_MOUSEMOTION && next.motion.state!=0){
	          prime_mousex=next.motion.x/sdl_scale;
	          prime_mousey=next.motion.y/sdl_scale;
	          continue;
	        }
	        if (next.type>=0x700 && next.type<0x800) // the finger's own events (Emscripten: one
	          continue; // with each mouse event of a touch, not read here): between the moves
	        SDL_PushEvent(&next); // (the release...: read next)
	        break;
	      }
	      last_move_time = SDL_GetTicks();
	      return KEY_MOUSE_MOVE;
	    }
            vk=find_vkey(prime_mousex,prime_mousey,0,LCD_HEIGHT_PX);
            if (vk) {
              vk_repeat=1;
              break;
            }
            continue;
          }
	  continue;
          // printf("ignored x=%d y=%d\n", prime_mousex, prime_mousey);
        }
        break;
      case SDL_MOUSEBUTTONUP:
#ifndef TARGET_ARM
        if (hw_mouse(2,event.button.x/sdl_scale,event.button.y/sdl_scale))
          continue;
#endif
	last_repeat_time = SDL_GetTicks();
        prime_mousex = event.motion.x/sdl_scale;
        prime_mousey = event.motion.y/sdl_scale;
        sdl_pushed=false;
        //printf("release x=%d y=%d pushx=%d pushy=%d Fy=%d\n", prime_mousex, prime_mousey,prime_pushx,prime_pushy,LCD_HEIGHT_PX-prime_statusarea);
        if (prime_pushy<prime_statusarea && prime_pushx>prime_statusline_x)
          return prime_shift?KEY_CTRL_RESERVE2:KEY_CTRL_RESERVE1;
        if (prime_pushy>LCD_HEIGHT_PX-prime_statusarea){ // 2*
#ifndef TARGET_ARM
          if (prime_pushy>=LCD_HEIGHT_PX){
            if (vk_long){ vk_long=0; continue; } // the shifted function done (a long press)
            // virtual keyboard
            vk=find_vkey(prime_mousex,prime_mousey,0,LCD_HEIGHT_PX);
            if (vk)
              break;
            continue;
          }
#endif
          //printf("release x=%d y=%d F%d\n", prime_mousex, prime_mousey,1+(6*prime_mousex)/LCD_WIDTH_PX);
          // F1-F6 menus
          int lk=menu_legend_key(prime_mousex);
          if (lk>0)
            return lk;
          if (lk==0) // Numworks style menu line, no key here
            continue;
          if (prime_shift)
            return KEY_CTRL_F7+(menu_nitems*prime_mousex)/LCD_WIDTH_PX;
          if (prime_alpha)
            return KEY_CTRL_F13+(menu_nitems*prime_mousex)/LCD_WIDTH_PX;
          return KEY_CTRL_F1+(menu_nitems*prime_mousex)/LCD_WIDTH_PX;
        }
        return KEY_MOUSE_MOVE;
      case SDL_KEYDOWN:
        if (event.key.keysym.sym == 0 && (event.key.keysym.scancode == 330 || event.key.keysym.scancode == 0)) {
          break; // Évite de polluer raw_k avec le contact tactile
        }
#ifndef TARGET_ARM
        {
          int sym=event.key.keysym.sym,mod=event.key.keysym.mod;
          if (sym==SDLK_LSHIFT || sym==SDLK_RSHIFT || sym==SDLK_LCTRL || sym==SDLK_RCTRL){
            if (pc_mod_down!=sym){ // ignore auto-repeat
              pc_mod_down=sym;
              pc_mod_used=0;
            }
            break;
          }
          if (pc_mod_down)
            pc_mod_used=1;
          if (sym==SDLK_RALT || sym==SDLK_MODE) // AltGr alone: nothing (the char typed with it, below)
            break;
#ifndef SDL2
          if (mod & (KMOD_MODE|KMOD_RALT)){ // AltGr (French keyboard: ^ ~ # { [ | ...): the char typed,
            // translated as the key of this char (Windows: AltGr is also Ctrl)
            const int u=event.key.keysym.unicode;
            if (u>' ' && u<127){
              prime_keydown=raw_k=u;
              printf("SDL AltGr: raw_k=char 0x%x\n",u);
              break;
            }
          }
#endif
          if (mod & KMOD_CTRL){
            if (sym==SDLK_v){
              want_paste=1;
              break;
            }
            if (sym==SDLK_c){
              want_copy=1;
              break;
            }
          }
          pc_shift=(mod & KMOD_SHIFT)!=0;
        }
#endif
        prime_keydown = raw_k = event.key.keysym.sym;
        printf("SDL raw_k=sym=0x%x (%d), scancode=0x%x (%d)\n", event.key.keysym.sym, event.key.keysym.sym, event.key.keysym.scancode, event.key.keysym.scancode);
        break;
#ifndef TARGET_ARM
      case SDL_KEYUP:
        if (pc_mod_down && (int)event.key.keysym.sym==pc_mod_down){
          if (!pc_mod_used) // Shift/Ctrl alone: calculator key
            prime_keydown=raw_k=pc_mod_down;
          pc_mod_down=0;
        }
        break;
#endif
      case SDL_QUIT:
        return KEY_SHUTDOWN;
#if defined SDL2 && !defined __EMSCRIPTEN__
      case SDL_WINDOWEVENT: // the window resized: the width and the height of the screen
        if (event.window.event==SDL_WINDOWEVENT_SIZE_CHANGED && sdl2_resize(event.window.data1,event.window.data2))
          return KEY_CTRL_NOP; // (the app draws its screen again)
        break;
#endif
      }
      if (raw_k!=-1 || vk || want_paste || want_copy)
        break; // one key per call, the other events stay in the queue
    }
    if (want_paste){
      int k=sdk_paste_action();
      if (k) return k;
      continue;
    }
#ifndef TARGET_ARM
    if (raw_k==-1 && !vk && !want_copy && hw_repeat()){ // a key of the band held (the events read)
      pc=hw_next();
      if (pc>=0)
        return pc;
    }
#endif
    if (want_copy){
      int k=sdk_copy_action();
      if (k) return k;
      continue;
    }
    // --- Répétition de touche clavier virtuel même sans mouvement de souris ---
    if (raw_k == -1 && sdl_pushed && prime_pushy >= LCD_HEIGHT_PX && kbd_hidden){ // the row of handwriting mode: a long press, the shifted function (no repeat)
      if (!vk_long && SDL_GetTicks()-last_push_time>=LONG_PRESS){
        const vkey * v=find_vkey(prime_pushx,prime_pushy,0,LCD_HEIGHT_PX);
        if (v && (v->keycode==VK_DIRECT?v->code[1]!=0:(v->keycode<=VK_PNG && v->keycode!=VK_COPY))){
          prime_shift=1; // shown, then the finger lifted (a menu opened now would take the release)
          draw_g2_keyboard(buffer);
          sync_screen();
          const Uint32 held=SDL_GetTicks();
          for (int up=0;!up;){
            SDL_Event ev;
            while (SDL_PollEvent(&ev)){
              if (ev.type==SDL_MOUSEBUTTONUP) up=1;
              else if (ev.type==SDL_QUIT){ SDL_PushEvent(&ev); up=1; break; }
            }
            if (!up && SDL_GetTicks()-held>5000) // a release lost (a browser's gesture): not stuck
              up=1;
            if (!up) sdk_sleep(20);
          }
          sdl_pushed=false;
          vk=v;
        }
      }
    }
    else if (raw_k == -1 && sdl_pushed && prime_pushy >= LCD_HEIGHT_PX ) {
      Uint32 now = SDL_GetTicks();
      if (now - last_repeat_time >= 125 && now-last_push_time >= 300 ) {
        last_repeat_time = now;
        vk = find_vkey(prime_mousex, prime_mousey, 0, LCD_HEIGHT_PX);
        vk_repeat = 1;
      }
    }
    if (vk){
      int kc=vk->keycode;
      if (kc<=VK_PNG){ // SDK keys (PNG, Paste, Copy, Kbd), not repeated
        if (!vk_repeat){
          int k=sdk_vkey_action(kc);
          if (k) return k;
        }
        continue;
      }
      if (kc==VK_DIRECT){
        int k=vk->code[0];
        if (prime_alpha && vk->code[2]){
          k=vk->code[2];
          if ((prime_alpha & 2) && k>='a' && k<='z')
            k -= 0x20;
        }
        else if (prime_shift && vk->code[1])
          k=vk->code[1];
        if (prime_alpha || prime_shift) {
          prime_shift = false;
          if ((prime_alpha & 4) == 0) // Alpha non verrouillé
            prime_alpha = 0;
          displaymenu(prime_shift ? menu_shift : (prime_alpha ? menu_alpha : menu), menubg);
        }
        if (k==VKC_COPY || k==VKC_PASTE){ // (the alphabetic keyboard: shift [ and ])
          if (vk_repeat) continue;
          draw_g2_keyboard(buffer); // (shift off)
          sync_screen();
          k=k==VKC_COPY?sdk_copy_action():sdk_paste_action();
          if (k) return k;
          continue;
        }
        return k;
      }
      raw_k=kc;
      arm=1;
    }
    // Aucun événement touche appuyée en attente
    if (raw_k == -1) {
      already_pressed = false;
      SDL_Delay(25);
      continue;
    }
    
    // --- Extinction / Veille (Shift + ON/OFF) ---
    if (allow_suspend && raw_k == 0 && prime_shift) {
      if (offon_handler)
        offon_handler(offon_param);
      SysPowerOff();
      prime_shift = false;
      displaymenu(prime_shift ? menu_shift : (prime_alpha ? menu_alpha : menu), menubg);
      return KEY_CTRL_NOP; // this should force a screen redraw inside app
    }
#ifdef TARGET_ARM
    // attempt to support ON + and ON -
    if (raw_k==0 && prime_alpha){
      // decrease backlight
      if (prime_alpha&2)
        increase_backlight(1);
      else
        decrease_backlight(1);
    }
#endif
#ifndef TARGET_ARM
    // the right Shift of the PC keyboard alone, a Casio keyboard: AC/ON (the left one: shift)
    if (raw_k == SDLK_RSHIFT && (kbd_layout==KBD_CASIO || kbd_layout==KBD_GRAPH90)) {
      prime_shift = false;
      displaymenu(prime_shift ? menu_shift : (prime_alpha ? menu_alpha : menu), menubg);
      return KEY_CTRL_AC;
    }
#endif
    // --- Touche SHIFT ---
    if (raw_k == SDLK_LSHIFT || raw_k == SDLK_RSHIFT) {
      if (prime_alpha) {
        prime_shift = false;
        prime_alpha ^= 2;
      } else {
        prime_shift = !prime_shift;
      }
      displaymenu(prime_shift ? menu_shift : (prime_alpha ? menu_alpha : menu), menubg);
      continue;
    }
    // --- Touche ALPHA  ---
    if (raw_k == 0x132 || raw_k == SDLK_LALT || raw_k == SDLK_CAPSLOCK) {
      if (prime_alpha & 4)
        prime_alpha = 0; // Unlocks alpha
      else if (prime_alpha & 1)
        prime_alpha = 4; // Locks alpha
      else
        prime_alpha = 1; // 1-alpha

      displaymenu(prime_shift ? menu_shift : (prime_alpha ? menu_alpha : menu), menubg);
      continue;
    }

    // --- Traduction de la touche et réinitialisation des modificateurs ---
#ifndef TARGET_ARM
    if (raw_k==SDLK_ESCAPE && !arm && !prime_alpha && (prime_shift || pc_shift)){
      // the PC keyboard's Esc shifted: as the Esc key shown, the one of the row of the handwriting
      // mode (Esc, shift Photo) if there is no Esc key (Esc, shift Clear) on the keyboard shown
      if (!cur_nvkeys) build_vkeys();
      int esc=0,escphoto=0;
      for (int i=0;i<cur_nvkeys;++i){
        if (cur_vkeys[i].keycode==SDLK_ESCAPE) esc=1;
        if (cur_vkeys[i].keycode==VK_ESCPHOTO) escphoto=1;
      }
      if (escphoto && !esc){
        prime_shift=1;
        const int k=sdk_vkey_action(VK_ESCPHOTO); // (shift used)
        displaymenu(prime_shift ? menu_shift : (prime_alpha ? menu_alpha : menu), menubg);
        if (k) return k;
        continue;
      }
    }
#endif
    if (pc_shift && !arm)
      prime_shift = true; // PC Shift held down
    int k = prime_translate(raw_k,arm);
    if (prime_alpha || prime_shift) {
      prime_shift = false;
      if ((prime_alpha & 4) == 0) // Alpha non verrouillé
        prime_alpha = 0;
      displaymenu(prime_shift ? menu_shift : (prime_alpha ? menu_alpha : menu), menubg);
    }
    return k;
  } // end for(;;)
}

int getkey(int allow_suspend){
  return menu_getkey(allow_suspend,0,0,0,0);
}

#if !defined __EMSCRIPTEN__
// ---- a computation in its own thread (the native app): the main thread keeps reading the keys.
// AC/ON (On, Esc, annul; Esc of the PC): a break request, giac stops at its next control_c (the
// status line says so); shift AC/ON (Off; shift Esc): the thread is cancelled at once (giac's
// state may be left inconsistent: save, quit, start again). SDL is used by the main thread only:
// the worker's sync_screen marks the screen to show, its getkey is read by the main thread.
// The calculator (Linux): the same, its stack as large as the main thread's (its limit, 8 MB by
// default: reserved, the pages used only taken)
#include <pthread.h>
#ifdef TARGET_ARM
#include <sys/resource.h>
#endif
static pthread_t sdk_main_th,sdk_worker_th;
static volatile int sdk_worker_on=0;
static pthread_mutex_t sdk_wm=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t sdk_wc=PTHREAD_COND_INITIALIZER;
static int sdk_rq=0,sdk_rq_allow,sdk_rq_bg,sdk_rq_res; // 1: a key asked by the worker, 2: read
static const char * sdk_rq_m,* sdk_rq_ms,* sdk_rq_ma;
static int sdk_in_worker(void){
  return sdk_worker_on && !pthread_equal(pthread_self(),sdk_main_th);
}
static int sdk_worker_menu_getkey(int allow_suspend,const char * menu,const char * menu_shift,const char * menu_alpha,int menubg){
  pthread_mutex_lock(&sdk_wm);
  sdk_rq_allow=allow_suspend; sdk_rq_m=menu; sdk_rq_ms=menu_shift; sdk_rq_ma=menu_alpha; sdk_rq_bg=menubg;
  sdk_rq=1;
  while (sdk_rq!=2)
    pthread_cond_wait(&sdk_wc,&sdk_wm);
  sdk_rq=0;
  const int r=sdk_rq_res;
  pthread_mutex_unlock(&sdk_wm);
  return r;
}
struct sdk_work { void (*fn)(void *); void * arg; volatile int done; };
static void * sdk_worker_main(void * p){
  struct sdk_work * w=(struct sdk_work *)p;
  pthread_setcanceltype(PTHREAD_CANCEL_ASYNCHRONOUS,0);
  w->fn(w->arg);
  w->done=1;
  return 0;
}
// fn(arg) in a thread of its own (the main thread: the keys, the screen); 0 done, 1 cancelled
// (shift AC/ON), 2 cancelled by closing the window
int sdk_run_worker(void (*fn)(void *),void * arg){
  static struct sdk_work w;
  sdk_main_th=pthread_self();
  w.fn=fn; w.arg=arg; w.done=0;
  sdk_worker_break=sdk_worker_dirty=0;
  sdk_rq=0;
  memset(custom_keystate,0,NKEYS);
  pthread_attr_t at;
  pthread_attr_init(&at);
#ifdef TARGET_ARM
  { size_t st=(size_t)8<<20;
    struct rlimit rl;
    if (!getrlimit(RLIMIT_STACK,&rl) && rl.rlim_cur!=RLIM_INFINITY && rl.rlim_cur>=((rlim_t)1<<20)) st=rl.rlim_cur;
    pthread_attr_setstacksize(&at,st); }
#else
  pthread_attr_setstacksize(&at,(size_t)256<<20); // (giac's recursions: the main thread's stack is large too)
#endif
  sdk_worker_on=1;
  if (pthread_create(&sdk_worker_th,&at,sdk_worker_main,&w)){ // no thread: here
    pthread_attr_destroy(&at);
    sdk_worker_on=0;
    fn(arg);
    return 0;
  }
  pthread_attr_destroy(&at);
  const int fr=sdk_french();
  int asked=0,killed=0;
  while (!w.done){
    pthread_mutex_lock(&sdk_wm);
    if (sdk_rq==1){ // a key for the worker: read here
      pthread_mutex_unlock(&sdk_wm);
      sdk_worker_on=0; // (menu_getkey here: the real one)
      const int r=menu_getkey(sdk_rq_allow,sdk_rq_m,sdk_rq_ms,sdk_rq_ma,sdk_rq_bg);
      sdk_worker_on=1;
      pthread_mutex_lock(&sdk_wm);
      sdk_rq_res=r;
      sdk_rq=2;
      pthread_cond_broadcast(&sdk_wc);
    }
    pthread_mutex_unlock(&sdk_wm);
    if (sdk_worker_dirty){
      sdk_worker_dirty=0;
      sdk_worker_on=0; sync_screen(); sdk_worker_on=1;
    }
    SDL_Event e;
    while (!killed && SDL_PollEvent(&e)){
      int brk=0,kill=0;
      sdk_keystate_event(&e); // (keydown in the computation)
      if (e.type==SDL_QUIT)
        kill=2;
      else if (e.type==SDL_KEYDOWN && (e.key.keysym.sym==SDLK_LSHIFT || (e.key.keysym.sym==SDLK_RSHIFT && kbd_layout!=KBD_CASIO && kbd_layout!=KBD_GRAPH90))) // shift (the calculator's: sticky)
        prime_shift=!prime_shift;
      else if (e.type==SDL_KEYDOWN && (e.key.keysym.sym==SDLK_ESCAPE || e.key.keysym.sym==SDLK_BACKSPACE || (e.key.keysym.sym==SDLK_RSHIFT && (kbd_layout==KBD_CASIO || kbd_layout==KBD_GRAPH90)))){ // (a Casio keyboard: the right Shift, AC/ON)
        if ((e.key.keysym.mod & KMOD_SHIFT) || prime_shift) kill=1; else brk=1;
        prime_shift=0;
      }
#ifndef TARGET_ARM
      else if (e.type==SDL_MOUSEBUTTONDOWN){
        const vkey * k=find_vkey(e.button.x/sdl_scale,e.button.y/sdl_scale,0,LCD_HEIGHT_PX);
        if (k && k->keycode==SDLK_LSHIFT){ // shift: for the next key
          prime_shift=!prime_shift;
          if (buffer) draw_g2_keyboard(buffer);
          sdk_worker_on=0; sync_screen(); sdk_worker_on=1;
        }
        else if (k && (k->keycode==SDLK_ESCAPE || k->keycode==VK_ESCPHOTO || (k->keycode==VK_DIRECT && (k->code[0]==KEY_CTRL_EXIT || k->code[0]==KEY_CTRL_AC)))){
          if (prime_shift) kill=1; else brk=1;
          prime_shift=0;
          if (buffer) draw_g2_keyboard(buffer);
        }
      }
#endif
      if (brk){
        sdk_worker_break=1;
        if (!asked){
          asked=1;
          sdk_worker_on=0;
          statuslinemsg(fr?"Interruption demandee. Shift AC/ON (Off): arret force":"Break request. Shift AC/ON (Off): kill");
          sync_screen();
          sdk_worker_on=1;
        }
      }
      if (kill && !w.done){
        pthread_cancel(sdk_worker_th);
        pthread_detach(sdk_worker_th);
        killed=kill;
        if (kill==2){ SDL_Event q; memset(&q,0,sizeof(q)); q.type=SDL_QUIT; SDL_PushEvent(&q); } // (the window closed after)
      }
    }
    if (killed)
      break;
    SDL_Delay(5);
  }
  if (!killed)
    pthread_join(sdk_worker_th,0);
  sdk_worker_on=0;
  sdk_worker_break=0;
  prime_shift=0; // (a shift pressed for nothing: not for the next key)
  pthread_mutex_lock(&sdk_wm); sdk_rq=0; pthread_mutex_unlock(&sdk_wm);
  sync_screen();
  return killed;
}
#else
int sdk_run_worker(void (*fn)(void *),void * arg){ fn(arg); return 0; } // (the web: here)
#endif

void GetKey(int * key){
  *key=getkey(true);
}

int handle_f5(){
  if (prime_alpha&4)
    prime_alpha ^=2;
  else
    prime_alpha |= 4;
  return 0;
}

int alphawasactive(int * key){
#if 1
  return prevalpha;
#else // for keyboards without alpha key (like nspire)
  if (*key==KEY_DOWN_CTRL){
    *key=KEY_CTRL_DOWN;
    return true;
  }
  if (*key==KEY_UP_CTRL){
    *key=KEY_CTRL_UP;
    return true;
  }
  if (*key==KEY_LEFT_CTRL){
    *key=KEY_CTRL_LEFT;
    return true;
  }
  if (*key==KEY_RIGHT_CTRL){
    *key=KEY_CTRL_RIGHT;
    return true;
  }
  return false;
#endif
}

int isalphaactive(){
  return prime_alpha;
}

void lock_alpha(){
  prime_alpha=4;
}

int GetSetupSetting(int k){
  if (k!=0x14) return -1;
  if (!isalphaactive()) return 0;
  return 4;
}

void reset_kbd(){
  prime_alpha=prime_shift=0;
}

int on_key_enabled=true;

void enable_back_interrupt(){
  on_key_enabled=true;
}

void disable_back_interrupt(){
  on_key_enabled=false;
}

#endif // HPG2

#if defined FXCG || defined HPG2
#define LINE_HEIGHT 12 // Hauteur en pixels d'une ligne

#ifdef HPG2
// Variables globales de couleur pour PrintMini (à adapter selon tes besoins)
static int g_bgcolor = 0x0; 
static int g_fgcolor = 0xffff; 
void rgbSetColor(unsigned c){ g_fgcolor=c;}
void rgbSetBkColor(unsigned c){ g_bgcolor=c;}

#endif

#include <stdarg.h>
// Fonction basique pour afficher directement aux coordonnées choisies
void PrintfXY(int x, int y, const char *format, ...) {
  char buffer[128];
  va_list args;
  va_start(args, format);
  vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
#ifdef FXCG
  int cur_x = x;
  int cur_y = y;
  PrintMini(&cur_x, &cur_y, (unsigned char*)buffer, 0x40, 0xFFFFFFFF, 0, 0, g_fgcolor, g_bgcolor, 1, 0);
#else
  os_draw_string_medium(x,y-prime_statusarea,g_fgcolor,g_bgcolor,buffer,0);
#endif
}

// Fonction Printf séquentielle (conserve xpos et ypos)
void Printf(const char *format, ...) {
  static int xpos = 0; // Position horizontale courante
  static int ypos = 0; // Position verticale courante
  char buffer[256];
  va_list args;
  va_start(args, format);
  vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  char line_buffer[128];
  int line_idx = 0;
  for (int i = 0; buffer[i] != '\0'; i++) {
    char c = buffer[i];
    if (c == '\f') {
      // Affiche ce qui a été accumulé jusqu'ici avant le saut de page
      if (line_idx > 0) {
	line_buffer[line_idx] = '\0';
#ifdef HPG2
        xpos=os_draw_string_medium(xpos,ypos-prime_statusarea,g_fgcolor,g_bgcolor,line_buffer,0);
#else
	PrintMini(&xpos, &ypos, (unsigned char*)line_buffer, 0x40, 0xFFFFFFFF, 0, 0, g_fgcolor, g_bgcolor, 1, 0);
#endif
	line_idx = 0;
      }
      // Reset affichage sans impacter le plateau
      xpos = 0;
      ypos = 0;
    }
    else if (c == '\n') {
      // Affiche la fin du segment de texte sur la ligne actuelle
      if (line_idx > 0) {
	line_buffer[line_idx] = '\0';
#ifdef HPG2
        xpos=os_draw_string_medium(xpos-prime_statusarea,ypos,g_fgcolor,g_bgcolor,line_buffer,0);
#else
	PrintMini(&xpos, &ypos, (unsigned char*)line_buffer, 0x40, 0xFFFFFFFF, 0, 0, g_fgcolor, g_bgcolor, 1, 0);
#endif
	line_idx = 0;
      }
      // Passage à la ligne suivante
      xpos = 0;
      ypos += LINE_HEIGHT;
    }
    else {
      // Accumulation du caractère courant
      if (line_idx < (int)sizeof(line_buffer) - 1) {
	line_buffer[line_idx++] = c;
      }
    }
  }

  // Affiche le reste du morceau de texte s'il n'y a pas eu de '\n' à la fin
  if (line_idx > 0) {
    line_buffer[line_idx] = '\0';
    // PrintMini va afficher le morceau et mettre à jour xpos automatiquement !
#ifdef HPG2
    xpos=os_draw_string_medium(xpos,ypos-prime_statusarea,g_fgcolor,g_bgcolor,line_buffer,0);
#else
    PrintMini(&xpos, &ypos, (unsigned char*)line_buffer, 0x40, 0xFFFFFFFF, 0, 0, g_fgcolor, g_bgcolor, 1, 0);
#endif
  }
}
#endif // FXCG || HPG2


/*
  ******************
  *  HP PRIME G1  *
  ******************
*/
#if defined HPG1 && !defined HPG2
#include <string.h> 
#include "k_csdk.h"
#include "muteki.h"

void (*offon_handler)(const void * param)=0;
const void * offon_param=0;
void (*autosave_handler)(const void * param)=0; // the session saved without a dialog (the web app hidden)
const void * autosave_param=0;
volatile unsigned prime_keydown;
volatile unsigned prime_mousex,prime_mousey,prime_event;
volatile unsigned prime_keydown=0;
volatile unsigned prime_pushx=0,prime_pushy=0,prime_mousex=0,prime_mousey=0,prime_event=0;
int prime_statusarea=18;

unsigned long SetSystemVariable(unsigned short type,unsigned short mode,unsigned long value);

void * ev_threadptr;

unsigned * fb_screen=0;

typedef struct {
  uint16_t SomeVal;
  uint16_t x_res;
  uint16_t y_res;
  uint16_t pixel_bits;
  uint16_t bytes_per_line;
  uint16_t brightness_level;
  uint32_t unk1_0;
  uint32_t window1_bufferstart;
} LCD_MAGIC;

#define SWI_GET_LCD             0x1008D

#define NAKED_SWI(code)				\
  __asm volatile (				\
        "push {r0}\n\t" \
        "push {lr}\n\t" \
        "swi %0\n\t" \
        :: "i" (code) \
    )

LCD_MAGIC** __attribute__((target("arm"), naked)) sys_get_lcd(void) { NAKED_SWI(SWI_GET_LCD); }

int get_fb(){
  LCD_MAGIC** ppLcd = sys_get_lcd();
  if (!ppLcd)
    return 1;
  //int screen_w = (*ppLcd)->x_res;
  fb_screen = (unsigned *)(*ppLcd)->window1_bufferstart;
  if (!fb_screen)
    return 2;
  ClearScreen(0);
  // vGL_putString(0,0,"INIT",0xffffff,0,16); loopsleep(2000);
  return 0;
}

int sdk_init(){
  ev_threadptr=OSCreateThread(event_manager,0 /* pointer passed to event_manager*/,0 /* system default stack size*/,0 /* run immediatly*/);
  int res=get_fb();
  return res;
}

int sdk_end(){
  OSTerminateThread((thread_t*) ev_threadptr,0);
  return 0;
}


unsigned getbrightness(){
  devio_descriptor_t * backlight_ptr=CreateFile( "\\\\?\\BACK", 3, 0, NULL, 3, 0, NULL );
  if (!backlight_ptr) return 128;
  unsigned u=SetSystemVariable(6, (unsigned short)-1 /*GET*/, 0 );
  CloseHandle(backlight_ptr);
  return u;
}

short setbrightness(short level){
  devio_descriptor_t * backlight_ptr=CreateFile( "\\\\?\\BACK", 3, 0, NULL, 3, 0, NULL );
  if (!backlight_ptr) return -1;
  unsigned m;
  DeviceIoControl(backlight_ptr, 265 /*BLDEV_IO_GETMAXLEVEL*/, NULL, 0, &m, 4, NULL, NULL); // max level
  if (level<=(int)m)
    level=SetSystemVariable(6, (unsigned short) 2 /* SET*/,level);
  CloseHandle(backlight_ptr);
  return level;
}

typedef short (*usb_cb_t)(unsigned short , unsigned short);
void USBMassStorageRun(usb_cb_t usb_cb,unsigned short u);
short usb_cb(unsigned short u, unsigned short v){
  return 0;
}

int event_manager(void * p){
  ClearAllEvents();
  prime_keydown=0;prime_mousex=0,prime_mousey=0,prime_event=0;
  ui_event_t e;
  for (int i=0;;++i){
    if (GetEvent(&e)){
      unsigned * ptr=(unsigned *) &e;
      prime_event=ptr[7];
      // ui_event_prime_s in include/ui/common.h
      // ptr[0]==destinataire, ignored
      if (prime_event==0x10){
	if (p)
	  Printf("keydown: %i 0 %x %x %x %x %x %x %x %x\n",i,ptr[1],ptr[2],ptr[3],ptr[4],ptr[5],ptr[6],ptr[7],ptr[8]);
	prime_keydown=ptr[8]>>16;
	OSSleep(30);
      }
      else if (prime_event==0x100000){
	// if (p) Printf("\fkeyup: %i 0 %x %x %x %x %x %x %x %x\n",i,ptr[1],ptr[2],ptr[3],ptr[4],ptr[5],ptr[6],ptr[7],ptr[8]);
	//if (1){ Printf("\fkeyup: %x\n",ptr[8]>>16); loopsleep(200); }
	if (prime_keydown==0x83){
	  rgbSetColor(0xff0000);  rgbSetBkColor(0);  Printf("\f  *** ON pressed *** "); // loopsleep(200);
	  sdk_ctrl_c=1;
	}
	prime_keydown=0;
	OSSleep(10);
      }
      else if (prime_event==0x1){
	prime_pushx=prime_mousex=ptr[8]>>16;
	prime_pushy=prime_mousey=ptr[9];
	if (prime_mousey>=220)
	  prime_keydown=KEY_CTRL_F1+prime_mousex/54;
	else
	  prime_keydown=KEY_MOUSE_PUSH;
	if (p) Printf("touchpush: %i pos=%i,%i 0 %x %x %x %x %x %x %x %x %x %x\n",i,prime_mousex,prime_mousey,ptr[1],ptr[2],ptr[3],ptr[4],ptr[5],ptr[6],ptr[7],ptr[8],ptr[9],ptr[10]);
	OSSleep(30);
      }
      else if (prime_event==0x2){
	prime_mousex=ptr[8]>>16;
	prime_mousey=ptr[9];
	if (p) Printf("touchmove: %i pos=%i,%i 0 %x %x %x %x %x %x %x %x %x %x\n",i,prime_mousex,prime_mousey,ptr[1],ptr[2],ptr[3],ptr[4],ptr[5],ptr[6],ptr[7],ptr[8],ptr[9],ptr[10]);
	if (prime_keydown<KEY_CTRL_F1 || prime_keydown>KEY_CTRL_F6)
	  prime_keydown=KEY_MOUSE_MOVE;
      }
      else if (prime_event==0x8){
	prime_mousex=ptr[8]>>16;
	prime_mousey=ptr[9];
	prime_keydown=0;
	if (p) Printf("touchup: %i pos=%i,%i 0 %x %x %x %x %x %x %x %x %x %x\n",i,prime_mousex,prime_mousey,ptr[1],ptr[2],ptr[3],ptr[4],ptr[5],ptr[6],ptr[7],ptr[8],ptr[9],ptr[10]);
      }
      else {
	if (ptr[1]==0x4000 ){
	  // Printf("Battery status\n");
	  // battery status
	}
	else if (ptr[1]==0x100){
	  if (ptr[2]==0x24){
	    // Printf("Disable Com\n");
	  }
	  else if (ptr[2]==0x2d){
	    // Printf("Enable Com\n");
	    loopsleep(500);
	    os_fill_rect(10,80,300,80,0);
	    os_draw_string(20,95,0x1f,0,"Prime storage as PC USB key?",false);
	    os_draw_string(20,115,0x1f,0,"Press Enter to run",false);
	    os_draw_string(20,135,0xffff,0,"Any other key to cancel",false);
	    for (;;){
	      if (GetEvent(&e))
		break;
	    }
	    //Printf("\f%x %x %x\n",ptr[1],ptr[7],ptr[8]>>16);
	    if (ptr[1]==0x4000 ){
	      for (;;){
		if (GetEvent(&e))
		  break;
	      }
	    }
	    prime_event=ptr[7];
	    //Printf("%x %x %x\n",ptr[1],prime_event,ptr[8]>>16);
	    if (prime_event==0x10){
	      os_draw_string(20,115,0x1f<<11,0,"Now release the key",false);
	      os_draw_string(20,135,0xffff,0,"                       ",false);
	      for (;;){
		if (GetEvent(&e))
		  break;
	      }
	      ptr=(unsigned *) &e;
	      prime_event=ptr[7];
	      prime_keydown=ptr[8]>>16;
	      //Printf("%x %x %x\n",ptr[1],prime_event,prime_keydown);
	    }
	    if (prime_event==0x100000 && prime_keydown==KEY_ENTER){
	      os_fill_rect(10,80,300,80,0);
	      os_draw_string(20,95,0xffff,0,"Prime storage as PC USB key",false);
	      os_draw_string(20,115,0xffff,0,"Eject key on PC to end exchange",false);
	      os_draw_string(20,135,0xffff,0,"Then disconnect the Prime",false);
	      USBMassStorageRun(usb_cb,false);
	      os_fill_rect(10,80,300,80,0);
	      os_draw_string(20,120,0xffff,0,"USB ended",false);
	    }
	    else {
	      os_fill_rect(10,80,300,80,0);
	      os_draw_string(20,120,0xffff,0,"USB cancelled",false);
	    }
	    prime_keydown=0;
	  }
	  else if (1|| p){
	    Printf("other: %x %x %x %x %x %x %x %x\n",ptr[0],ptr[1],ptr[2],ptr[3],ptr[4],ptr[5],ptr[6],ptr[7]);
	    Printf("   %x %x %x %x %x %x %x %x\n",ptr[8],ptr[9],ptr[10],ptr[11],ptr[12],ptr[13],ptr[14],ptr[15]);
	  }
	}
      }
    }
  }  
}

int waitforvblank(){
  return 0;
}

int back_key_pressed(){
  return prime_keydown==KEY_ESC;
}
// next 3 functions may be void if not inside a window class hierarchy
void os_show_graph(){} // show graph inside Python shell (Numworks), not used
void os_hide_graph(){} // hide graph, not used anymore
void os_redraw(){} // force redraw of window class hierarchy

int os_set_angle_unit(int mode){
  return false;
}
int os_get_angle_unit(){
  return 0;
}

double millis(){ // increasing time value
  datetime_t dt;
  GetSysTime(&dt);
  return ((dt.hour*60.+dt.minute)*60+dt.second)*1000.+dt.millis;
}


void get_hms(int *h,int *m,int *s){
  datetime_t dt;
  GetSysTime(&dt);
  *h=dt.hour;
  *m=dt.minute;
  *s=dt.second;
}

void get_time(int *h,int *m){
  int s;
  get_hms(h,m,&s);
}

void set_time(int h,int m){
  // FIXME
  datetime_t dt;
  GetSysTime(&dt);
  dt.hour=h;
  dt.minute=m;
  SetSysTime(&dt);
}

void ck_msleep(int ms){
  OSSleep(ms);
  // loopsleep(ms);
}

void os_wait_1ms(int ms){
#if 1
  OSSleep(ms);
#else
  ck_msleep(ms);
#endif
}

int file_exists(const char * filename){
  char buf[256]="c:\\xcas\\";
  strcat(buf,filename);
  //rgbSetColor(0xff0000); Printf("file_exist %s\n",buf); OSSleep(2000);
  file_descriptor_t * f = _afopen(buf,"rb");
  if (!f)
    return 0;
  _fclose(f);
  return 1;
}

int erase_file(const char * filename){
  char buf[256]="c:\\xcas\\";
  strcat(buf,filename);
  return _aremove(buf);
}

// the buffer of the files read (HPG1_FILEBUFFER bytes, k_csdk.h: 512K; the image of KhiCAS with
// MicroPython: 7 MB at most, externalappsize of Upsilon; link with -mcpu=arm926ej-s -Wl,--use-blx)
char hpg1_filebuf[HPG1_FILEBUFFER];
int _feof(file_descriptor_t *);
int _fgetc(file_descriptor_t *);
int _fputc(int,file_descriptor_t *);

const char * read_file_size(const char * filename,unsigned * sizeptr){
  if (sizeptr) *sizeptr=0;
  if (exam_mode &&
      (strcmp(filename,"session.xw")!=0 &&
       strcmp(filename,"session.xw.tns")!=0 &&
       strcmp(filename,"session.py")!=0 &&
       strcmp(filename,"session.py.tns")!=0 
       )
      )
    return 0;
  char buf[256]="c:\\xcas\\";
  strcat(buf,filename);
  file_descriptor_t * f = _afopen(buf,"rb");
  if (!f) return 0;
  __fseek(f,0L,SEEK_END);
  unsigned s = _ftell(f);
  __fseek(f,0L,SEEK_SET);
  //rgbSetColor(0xff0000); Printf("_afopen rb %s %i\n",buf,s); OSSleep(2000);
  if (s>HPG1_FILEBUFFER-1){
    _fclose(f);    
    return 0;
  }
#if 1
  int lus=_fread(hpg1_filebuf,1,s,f);
  hpg1_filebuf[s]=0;
  _fclose(f);
  if (lus==s && sizeptr)
    *sizeptr=s;
  return lus!=s?0:hpg1_filebuf;
#else
  for (int i=0;i<s;++i){
    if (_feof(f))
      break;
    hpg1_filebuf[i]=_fgetc(f);
  }
  hpg1_filebuf[s]=0;
  _fclose(f);
  return hpg1_filebuf;
#endif
}

const char * read_file(const char * filename){
  unsigned s;
  return read_file_size(filename,&s);
}

int write_file(const char * filename,const char * s,int len){
  if (exam_mode &&
      (strcmp(filename,"session.xw")!=0 &&
       strcmp(filename,"session.xw.tns")!=0 &&
       strcmp(filename,"session.py")!=0 &&
       strcmp(filename,"session.py.tns")!=0 
       )
      )
    return false;
  char buf[256]="c:\\xcas\\";
  strcat(buf,filename);
  // if (1) {rgbSetColor(0xff0000); rgbSetBkColor(0); Printf("_afopen w %s %i\n",buf,len); OSSleep(2000);}
  file_descriptor_t * f=_afopen(buf,"wb+");
  if (!f) return false;
  if (!len) len=strlen(s);
  for (int i=0;i<len;++i)
    _fputc(s[i],f);
  _fclose(f);
  return true;
}

#define FILENAME_MAXRECORDS 64
#define FILENAME_MAXSIZE 16
char os_filenames[FILENAME_MAXRECORDS][FILENAME_MAXSIZE];
int c_trialpha(const void *p1,const void * p2){
  int i=strcmp(* (char * const *) p1, * (char * const *) p2);
  return i;
}

char minuscule(char c){
  if (c>='a' && c<='z')
    return c-0x20;
  return c;
}

int my_strcmp(const char *s1, const char *s2) {
  while (*s1 && minuscule(*s1) == minuscule(*s2)) {
    s1++;
    s2++;
  }
  return minuscule(*s1) - minuscule(*s2);
}

int os_file_browser(const char ** filenames,int maxrecords,const char * extension,int storage){ // storage is ignored on hpg1
  find_context_t ctx;
  char motif[256]="c:\\xcas\\*.*";
  short s=_afindfirst(motif,&ctx,0);
  if (s==-1){
    filenames[0]=0;
    return 0;
  }
  int cur=0;
  while (1){
    const char * s_=ctx.filename,*ext=0;
    int l=strlen(s_),j;
    char s[l+1];
    strcpy(s,s_);
    for (j=l-1;j>0;--j){
      if (s[j]=='.'){
	ext=s+j+1;
	break;
      }
    }
    //Printf("find ext=%s f=%s\n",ext,s_); OSSleep(2000);
    if (ext && my_strcmp(ext,"tns")==0){
      s[j]=0;
      for (;j>0;--j){
	if (s[j]=='.'){
	  ext=s+j+1;
	  break;
	}
      }
    }
    if (ext && my_strcmp(ext,extension)==0){
      if (exam_mode &&
	  (my_strcmp(s_,"session.xw")!=0 &&
	   my_strcmp(s_,"session.xw.tns")!=0 &&
	   my_strcmp(s_,"session.py")!=0 &&
	   my_strcmp(s_,"session.py.tns")!=0 
	   )
	  )
	continue;
      //Printf("find ext=%s f=%s\n",ext,s_); OSSleep(2000);
      strncpy(os_filenames[cur],s_,FILENAME_MAXSIZE);
      filenames[cur]=os_filenames[cur];
      ++cur;
    }
    if (_afindnext(&ctx)!=0)
      break;
  }
  _findclose (&ctx);
  filenames[cur]=NULL;
#if 1
  qsort(filenames,cur,sizeof(char *),c_trialpha);
#else
  // qsort would be faster for large n, but here n<FILENAME_MAXRECORDS
  for (;;){
    int finished=true;
    for (int i=1;i<cur;++i){
      if (strcmp(filenames[i-1],filenames[i])>0){
	finished=false;
	const char * tmp=filenames[i-1];
	filenames[i-1]=filenames[i];
	filenames[i]=tmp;
      }
    }
    if (finished)
      break;
  }
#endif
  return cur;
}

int c_rgb565to888(int c){
  c &= 0xffff;
  int r=(c>>11)&0x1f,g=(c>>5)&0x3f,b=c&0x1f;
  return (r<<19)|(g<<10)|(b<<3);
}

int c_rgb888to565(int c){
  c &= 0xffffff;
  int r=(c>>19),g=((c>>8)&0xff)>>2,b=(c&0xff)>>3;
  return (r<<11)|(g<<5)|(b);
}

void os_set_pixel(int x,int y,int c){
  if (x>=0 && x<LCD_WIDTH_PX && y>=-prime_statusarea && y<LCD_HEIGHT_PX-prime_statusarea){
    rgbSetColor(c_rgb565to888(c));
    FillRect(x,y+prime_statusarea,x,y+prime_statusarea,0);
  }
}

void os_fill_rect(int x,int y,int w,int h,int c){
  y += prime_statusarea;
  if (x<0){ w+=x; x=0;}
  if (x+w>=LCD_WIDTH_PX){w=LCD_WIDTH_PX-x;}
  if (y<0){ h+=y; y=0;}
  if (y+h>=LCD_HEIGHT_PX){h=LCD_HEIGHT_PX-y;}
  if (w>0 && h>0){
    rgbSetColor(c_rgb565to888(c));
    FillRect(x,y,x+w-1,y+h-1,0);
  }
}

int os_get_pixel(int x,int y){
  if (x<0 || x>=LCD_WIDTH_PX || y<0 || y>=LCD_HEIGHT_PX)
    return -1;
  return c_rgb888to565(GetPixel(x,y));
}

int write_string(int x,int y,const char * s,int fake){
  if (!s) return x;
  if (fake){
    return x+8*strlen(s);
  }
  for (int i=0;;++i){
    unsigned char c=s[i];
    if (c==0 || x>=LCD_WIDTH_PX)
      break;
    if (x<0 || c>=0x80 || c<0x20) // avoid crash (missing char in besta font)!
      x+=8;
    else
      x=WriteChar(x,y,c,0);
  }
  return x;
}

int os_draw_string(int x,int y,int c,int bg,const char * s,int fake){
#if 0
  if (fake)
    return x+strlen(s)*8;
  return vGL_putString(x,y+prime_statusarea,s,c_rgb565to888(c),c_rgb565to888(bg),16);
#endif
  // old code
  rgbSetColor(c_rgb565to888(c));
  rgbSetBkColor(c_rgb565to888(bg));
  //Printf("FontType %x\n",GetFontType());
  // SetFontType(10); // 0, 4, 8
  return write_string(x,y+prime_statusarea,s,fake); //??
}

int os_draw_string_medium(int x,int y,int c,int bg,const char * s,int fake){
#if 0
  if (fake)
    return x+strlen(s)*7;
  return vGL_putString(x,y+prime_statusarea,s,c_rgb565to888(c),c_rgb565to888(bg),14);
#endif
  rgbSetColor(c_rgb565to888(c));
  rgbSetBkColor(c_rgb565to888(bg));
  // SetFontType(4); // 0, 4, 8
  return write_string(x,y+prime_statusarea,s,fake?0x40:0); //??
}

int os_draw_string_small(int x,int y,int c,int bg,const char * s,int fake){
  if (fake)
    return x+strlen(s)*6;
  return vGL_putString(x,y+prime_statusarea,s,c_rgb565to888(c),c_rgb565to888(bg),12);
  rgbSetColor(c_rgb565to888(c));
  rgbSetBkColor(c_rgb565to888(bg));
  // SetFontType(0); // 0, 4, 8
  return write_string(x,y+prime_statusarea,s,fake?0x40:0); //??
}

const int statuscolor=COLOR_CYAN;
void statuslinemsg(const char * msg){
  rgbSetColor(c_rgb565to888(statuscolor));
  FillRect(0,0,230,prime_statusarea,0);
  os_draw_string(0,-prime_statusarea,SDK_BLACK,statuscolor,msg,false);
}

void display_time(){
  int h,m,s;
  get_hms(&h,&m,&s);
  char msg[10];
  msg[0]=' ';
  msg[1]='0'+(h/10);
  msg[2]='0'+(h%10);
  msg[3]= 'h';
  msg[4]= ('0'+(m/10));
  msg[5]= ('0'+(m%10));
  msg[6]=0;
  //msg[6]= 'm';
  //msg[7] = ('0'+(s/10));
  //msg[8] = ('0'+(s%10));
  //msg[9]=0;
  int bg=exam_bg();
  rgbSetColor(c_rgb565to888(bg));
  FillRect(270,0,LCD_WIDTH_PX,prime_statusarea,0);
  rgbSetColor(0);
  write_string(270,0,msg,false);
}

void sync_screen(){
}

int prime_shift=0;
int prime_alpha=0,prevalpha=0;
int prime_select=false;
void statusline(int mode){
  char *msg=0;
  if (prime_alpha==1)
    msg="1alpha";
  else if (prime_alpha==3)
    msg="1ALPHA";
  else if (prime_alpha==4)
    msg="alock";
  else if (prime_alpha==6)
    msg="ALOCK";  
  else if (prime_shift)
      msg="shift";
  else {
    power_battery_status_t g1_bat={0};
    GetBatteryValue(0,&g1_bat);
    int i=g1_bat.level;
    if (i<=1)
      msg=" --- ";
    else if (i==2)
      msg=" +-- ";
    else if (i==3)
      msg=" ++- ";
    else
      msg=" +++ ";
  }
  int bg=exam_bg();
  rgbSetColor(c_rgb565to888(bg));
  FillRect(230,0,LCD_WIDTH_PX,prime_statusarea,0);
  rgbSetColor(0);
  rgbSetBkColor(c_rgb565to888(bg));
  write_string(230,0,msg,false);
  //rgbSetColor(0xff0000);
  //write_string(190,0," CAS ",false);    
  display_time();
  if (mode==0)
    return;
  sync_screen();
}

int isKeyPressed(int key){
  return prime_keydown==key;
}

#define SHIFTALPHA(x, y, z) (prime_alpha ? ((prime_alpha&2)?z-0x20:z) : prime_shift ? (y) : (x))
#define SHIFTCTRL(x, y, z) (prime_alpha ? (z) : prime_shift ? (y) : (x))
#define SHIFT(x, y) SHIFTCTRL(x, y, x)
#define CTRL(x, y) SHIFTCTRL(x, x, y)
#define NORMAL(x) SHIFTCTRL(x, x, x)

int prime_translate(int k){
  if (k==KEY_MOUSE_PUSH || k==KEY_MOUSE_MOVE){
    // Printf("\f\nmouse\n"); OSSleep(1000);
    return k;
  }
  if (k>=KEY_CTRL_F1 && k<=KEY_CTRL_F6){
    if (prime_shift)
      return k+(KEY_CTRL_F7-KEY_CTRL_F1);
    else if (prime_alpha)
      return k+(KEY_CTRL_F13-KEY_CTRL_F1);
    else return k;
  }
#if 1
  if (k==KEY_LEFT)
    return SHIFT(KEY_CTRL_LEFT,KEY_SHIFT_LEFT);
  if (k==KEY_RIGHT)
    return SHIFT(KEY_CTRL_RIGHT,KEY_SHIFT_RIGHT);
  if (k==KEY_UP)
    return SHIFT(KEY_CTRL_UP,KEY_CTRL_PAGEUP);
  if (k==KEY_DOWN)
    return SHIFT(KEY_CTRL_DOWN,KEY_CTRL_PAGEDOWN);
#else
  if (k==KEY_LEFT)
    return SHIFTCTRL(KEY_CTRL_LEFT,KEY_SHIFT_LEFT,KEY_LEFT_CTRL);
  if (k==KEY_RIGHT)
    return SHIFTCTRL(KEY_CTRL_RIGHT,KEY_SHIFT_RIGHT,KEY_RIGHT_CTRL);
  if (k==KEY_UP)
    return SHIFTCTRL(KEY_CTRL_UP,KEY_CTRL_PAGEUP,KEY_UP_CTRL);
  if (k==KEY_DOWN)
    return SHIFTCTRL(KEY_CTRL_DOWN,KEY_CTRL_PAGEDOWN,KEY_DOWN_CTRL);
#endif
  if (k==13) return SHIFT(KEY_CTRL_EXE,'\n');
  if (k==12) return KEY_CTRL_DEL ;   
  if (k==177) return KEY_SHIFT_ANS ;   
  if (k==57415) return SHIFT(KEY_CTRL_HOME,KEY_CTRL_SETUP) ;
  if (k==145) return SHIFT(KEY_CTRL_F1,KEY_CTRL_F7); // KEY_CTRL_SYMB ;   
  if (k==178) return SHIFT(KEY_CTRL_F3,KEY_CTRL_F8); // KEY_CTRL_PLOT ;   
  if (k==179) return SHIFT(KEY_CTRL_F11,KEY_CTRL_F9); // KEY_CTRL_NUM ;   
  if (k==149) return SHIFT('\t',KEY_CTRL_USER); // KEY_CTRL_HELP ;   
  if (k==180) return SHIFT(KEY_CTRL_VIEW,KEY_CTRL_CLIP); // KEY_CTRL_VIEW or F16
  if (k==KEY_PRIME_MENU) return SHIFT(KEY_CTRL_MENU,KEY_CTRL_PASTE) ;
  if (k==KEY_ESC) return SHIFT(KEY_CTRL_EXIT,KEY_CTRL_AC) ;
  if (k==181) return SHIFT(KEY_CTRL_CAS,KEY_CTRL_F10); // KEY_CTRL_CAS ;  
  if (k==KEY_A) return SHIFTALPHA(KEY_CTRL_VARS,KEY_CTRL_INS,'a') ;
  if (k==KEY_B) return SHIFTALPHA(KEY_CTRL_CATALOG,'B','b') ;
  if (k==KEY_C) return SHIFTALPHA(KEY_EQW_TEMPLATE,'C','c') ;
  if (k==KEY_D) return SHIFTALPHA('x','t','d') ;
  if (k==KEY_E) return SHIFTALPHA(KEY_CTRL_MIXEDFRAC,'E','e') ;
  if (k==KEY_F) return SHIFTALPHA(KEY_CHAR_POW,KEY_CHAR_POWROOT,'f') ;
  if (k==KEY_G) return SHIFTALPHA(KEY_CHAR_SIN,KEY_CHAR_ASIN,'g') ;
  if (k==KEY_H) return SHIFTALPHA(KEY_CHAR_COS,KEY_CHAR_ACOS,'h') ;
  if (k==KEY_I) return SHIFTALPHA(KEY_CHAR_TAN,KEY_CHAR_ATAN,'i') ;
  if (k==KEY_J) return SHIFTALPHA(KEY_CHAR_LN,KEY_CHAR_EXPN,'j') ;
  if (k==KEY_K) return SHIFTALPHA(KEY_CHAR_LOG,KEY_CHAR_EXPN10,'k') ;
  if (k==KEY_L) return SHIFTALPHA(KEY_CHAR_SQUARE,KEY_CHAR_ROOT,'l') ;
  if (k==KEY_M) return SHIFTALPHA(KEY_CHAR_LPAR,'|','m') ;
  if (k==KEY_N) return SHIFTALPHA(KEY_CHAR_RPAR,'\'','n') ;
  if (k==KEY_O) return SHIFTALPHA(',','\\','o') ;
  if (k==KEY_P) return SHIFTALPHA(KEY_CHAR_EXP,KEY_CHAR_STORE,'p') ;
  if (k==KEY_Q) return SHIFTALPHA('7',KEY_CTRL_F13,'q') ;
  if (k==KEY_R) return SHIFTALPHA('8',KEY_CHAR_ACCOLADES,'r') ;
  if (k==KEY_S) return SHIFTALPHA('9','!','s') ;
  if (k==KEY_T) return SHIFTALPHA('/',KEY_CHAR_RECIP,'t') ;
  if (k==KEY_U) return SHIFTALPHA('4',KEY_CTRL_F7,'u') ;
  if (k==KEY_V) return SHIFTALPHA('5',KEY_CHAR_CROCHETS,'v') ;
  if (k==KEY_W) return SHIFTALPHA('6','<','w') ;
  if (k==KEY_X) return SHIFTALPHA('*','>','x') ;
  if (k==KEY_Y) return SHIFTALPHA('1',KEY_CTRL_PRGM,'y') ;
  if (k==KEY_Z) return SHIFTALPHA('2','i','z') ;
  if (k=='3') return SHIFTALPHA('3',KEY_CHAR_PI,'#') ;
  if (k==183) return SHIFTALPHA('-',KEY_CHAR_PI,':') ;
  if (k=='0') return SHIFTALPHA('0','\'','"') ;
  if (k==184) return SHIFT('.','=') ;
  if (k==' ') return SHIFT(' ','_') ;
  if (k==185) return SHIFTALPHA('+',KEY_CHAR_ANS,';') ;  
  if (k==0x83) return SHIFT(KEY_CTRL_AC,KEY_PRGM_ACON) ;   // KEY_SHUTDOWN?
  return 0; // k;
}

int nspire_scan(int * adaptive_cursor_state){
  if (isKeyPressed(KEY_PRIME_ALPHA)){
    while (isKeyPressed(KEY_PRIME_ALPHA))
      OSSleep(25);
    prime_alpha=!prime_alpha;
    prime_shift=0;
    statusline(1);
    return -2;
  }
  if (isKeyPressed(KEY_SHIFT)){
    while (isKeyPressed(KEY_SHIFT))
      ;
    prime_shift=!prime_shift;
    prime_alpha=0;
    statusline(1);
    return -1;
  }
  *adaptive_cursor_state = SHIFTCTRL(0, 1, 4);
  return prime_translate(prime_keydown);
}

int handle_f5(){
  if (prime_alpha&4)
    prime_alpha ^=2;
  else
    prime_alpha |= 4;
  return 0;
}
int iskeydown(int key){
  return prime_keydown==key;
}

int ascii_get(int* adaptive_cursor_state){
  int res=nspire_scan(adaptive_cursor_state);;
  return res;
}

void wait_no_key_pressed(){
  while (1){
    DMB;
    if (prime_keydown==0)
      break;
    OSSleep(25);
  }
}

int wait_key_released(int T){
  for (int t=0;t<T;t+=25){
    DMB;
    if (prime_keydown==0)
      return 1;
    OSSleep(25);
  }
  return 0;
}

void displaymenu(const char * menu,int menubg){
  statusline(0);
  if (!menu) return;
  os_fill_rect(0,LCD_HEIGHT_PX-2*prime_statusarea,LCD_WIDTH_PX,prime_statusarea,menubg);
  os_draw_string(0,LCD_HEIGHT_PX-2*prime_statusarea,0,menubg,menu,false);
}

#if 1
int menu_getkey(int allow_suspend,const char * menu,const char * menu_shift,const char * menu_alpha,int menubg){
  if (shutdown_state)
    return KEY_SHUTDOWN;
  prevalpha=prime_alpha;
  static bool already_pressed=false;
  displaymenu(prime_shift?menu_shift:(prime_alpha?menu_alpha:menu),menubg);
  for (;;){
    DMB; // data memory barrier
    int k=prime_keydown;
    if (k==0){
      OSSleep(25);
      continue;
    }
    if (k==KEY_MOUSE_PUSH)
      return k;
    if (k==KEY_MOUSE_MOVE){
      OSSleep(100);
      return k;
    }
    else if (k==KEY_LEFT || k==KEY_RIGHT)
      already_pressed=!wait_key_released(already_pressed?100:300); // about 10 repetition/second
    else if  (k==KEY_UP || k==KEY_DOWN)
      already_pressed=!wait_key_released(already_pressed?150:300); // about 6-7 repetition/second
    else if (k==12) // del key
      already_pressed=!wait_key_released(already_pressed?175:300); // about 5-6 repetition/second
    else {
      wait_no_key_pressed();
      already_pressed=false;
    }
    if (allow_suspend && k==0x83 && prime_shift){ // OFF
      //OSSuspendThread(ev_threadptr);
      if (offon_handler)
	offon_handler(offon_param);
      SysPowerOff();
      //OSResumeThread(ev_threadptr);
      prime_shift=false;
      displaymenu(prime_shift?menu_shift:(prime_alpha?menu_alpha:menu),menubg);
      continue;
    }
    if (k==KEY_SHIFT){
      if (prime_alpha){
	prime_shift=false;
	prime_alpha ^= 2;
      }
      else
	prime_shift=!prime_shift;	
      displaymenu(prime_shift?menu_shift:(prime_alpha?menu_alpha:menu),menubg);
      continue;
    }
    if (k==KEY_PRIME_ALPHA){
      if (prime_alpha & 4)
	prime_alpha =0; // unlock alpha
      else if (prime_alpha & 1)
	prime_alpha=4; // lock alpha
      else
	prime_alpha=1; // 1-alpha
      displaymenu(prime_shift?menu_shift:(prime_alpha?menu_alpha:menu),menubg);
      continue;
    }
    k=prime_translate(k);
    if (prime_alpha || prime_shift){
      prime_shift=false;
      if ((prime_alpha&4)==0) // alpha not locked
	prime_alpha=0;
      displaymenu(prime_shift?menu_shift:(prime_alpha?menu_alpha:menu),menubg);
    }
    return k;
  }
  // void send_key_event(struct s_ns_event* eventbuf, unsigned short keycode_asciicode, INT is_key_up, INT unknown): since r721. Simulate a key event
}

int getkey(int allow_suspend){
  return menu_getkey(allow_suspend,0,0,0,0);
}
#else
int getkey(int allow_suspend){
  sync_screen();
  if (shutdown_state)
    return KEY_SHUTDOWN;
  int lastkey=-1;
  for (;;){
    if (prime_keydown==0){
      OSSleep(25);
      continue;
    }
    int cursor_state=0;
    int i=0;
    if (prime_keydown==KEY_SHIFT){
      while (i==0 && prime_keydown==KEY_SHIFT){
	// will not work now, requires a prime_secondkey 
	if (isKeyPressed(KEY_LEFT))
	  i=KEY_SELECT_LEFT;
	if (isKeyPressed(KEY_RIGHT))
	  i=KEY_SELECT_RIGHT;
	if (isKeyPressed(KEY_UP))
	  i=KEY_SELECT_UP;
	if (isKeyPressed(KEY_DOWN))
	  i=KEY_SELECT_DOWN;
	OSSleep(25); // wait shift release
      }
      if (i!=0){
	prime_select=true;
      }
      if (i==0){
	prime_shift=!prime_shift;
	statusline(0);
	sync_screen();
	i=-1;
      }
    }
    else {
      if (prime_select){
	prime_select=prime_shift=false;
	statusline(0);
	sync_screen();
	continue;
      }
      i=ascii_get(&cursor_state);
    }
    if (i<0){
      wait_no_key_pressed();
      continue;
    }
    if ( (i>=KEY_CTRL_LEFT && i<=KEY_CTRL_RIGHT) ||
	 (i>=KEY_UP_CTRL && i<=KEY_RIGHT_CTRL) ||
	 (i>=KEY_SELECT_LEFT && i<=KEY_SELECT_RIGHT) ||
	 i==KEY_CTRL_DEL){
      int delay=(lastkey==i)?5:60,j;
      for (j=0;j<delay && prime_keydown!=0;++j){
	if (0) // (nspireemu)
	  ck_msleep(14);
	else
	  ck_msleep(1);
      }
      if (prime_keydown!=0)
	lastkey=i;
      else 
	lastkey=-1;
    }
    else {
      wait_no_key_pressed();
      lastkey=-1;
    }
    if (prime_alpha || prime_shift){
      prime_alpha=prime_shift=false;
      statusline(0);
      sync_screen();
    }
    return i;
  }
  // void send_key_event(struct s_ns_event* eventbuf, unsigned short keycode_asciicode, INT is_key_up, INT unknown): since r721. Simulate a key event
}
#endif

void GetKey(int * key){
  *key=getkey(true);
}

int alphawasactive(int * key){
#if 1
  return prevalpha;
#else // for keyboards without alpha key (like nspire)
  if (*key==KEY_DOWN_CTRL){
    *key=KEY_CTRL_DOWN;
    return true;
  }
  if (*key==KEY_UP_CTRL){
    *key=KEY_CTRL_UP;
    return true;
  }
  if (*key==KEY_LEFT_CTRL){
    *key=KEY_CTRL_LEFT;
    return true;
  }
  if (*key==KEY_RIGHT_CTRL){
    *key=KEY_CTRL_RIGHT;
    return true;
  }
  return false;
#endif
}

int isalphaactive(){
  return prime_alpha;
}

void lock_alpha(){
  prime_alpha=4;
}

int GetSetupSetting(int k){
  if (k!=0x14) return -1;
  if (!isalphaactive()) return 0;
  return 4;
}

void reset_kbd(){
  prime_alpha=prime_shift=0;
}

int on_key_enabled=true;

void enable_back_interrupt(){
  on_key_enabled=true;
}

void disable_back_interrupt(){
  on_key_enabled=false;
}
#endif  // HPG1

#ifdef TICE
int clip_ymin=0;
// TI83
const int STATUS_AREA_PX=18;
// debug: dbg_printf() Add #include <debug.h> to a source file, and use make debug instead of make to build a debug program. You may need to run make clean beforehand in order to ensure all source files are rebuilt.
// ASM syscalls: https://wikiti.brandonw.net/index.php?title=Category:84PCE:Syscalls:By_Name
// doc: https://ce-programming.github.io/toolchain/index.html
// Makefile options https://ce-programming.github.io/toolchain/static/makefile-options.html
// memory layout: https://ce-programming.github.io/toolchain/static/faq.html
// parameters are in CEdev/meta (and app_tools if present)
// makefile.mk:
// BSSHEAP_LOW ?= D052C6
// BSSHEAP_HIGH ?= D13FD8
// STACK_HIGH ?= D1A87E
// INIT_LOC ?= D1A87F
// Can we set STACK_HIGH to another value? I think the global area stack+data could be "reversed", I mean stack top at 0xD2A87F and data(+code+ro_data for RAM programs) at a new position: INIT_LOC=D1987E (maybe +1 or +2)

// TI stack 4K D1A87Eh: Top of the SPL stack.
// change stack pointer (if STACK_HIGH change does not work)
// requires assembly code (https://0x04.net/~mwk/doc/z80/eZ80.pdf),
// save stack pointer
// LD (Mmn), SP
// set HL to the new stack address (top of the area-3)
// LD SP,HL
// call main
// restore stack pointer
// LD SP,(Mmn)
// 1023 bytes: uint8_t[1023] os_RamCode (do not use if flash write occurs)
// 0xD052C6: 60989 bytes used for bss+heap (temp buffers in TI OS)
// 0xD1A881: Start of UserMem. 64K for code, data, ro data
// size_t os_MemChk(void **free) size and position of free ram area
// Or we could create a VarApp in RAM with no real data inside and use this area for temporary storage.
// 0xD40000: Start of VRAM. 320x240x2 bytes = 153600 bytes.
// half may be used in 8 bits palette mode (graphx)
#include "k_csdk.h"
#include <ti/getkey.h>
#include <keypadc.h>
#include <ti/getcsc.h>
#include <ti/screen.h>
#include <ti/flags.h>
#include <sys/rtc.h> // boot_GetTime(uint8_t *seconds, uint8_t *minutes, uint8_t *hours), boot_SetTime(uint8_t seconds, uint8_t minutes, uint8_t hours)
#include <sys/timers.h>
#include <graphx.h>
#include <fileioc.h>
#include <string.h>
#include <debug.h>
#define FILENAME_MAXRECORDS 32
#define FILENAME_MAXSIZE 9
#define FILE_MAXSIZE 16384
char os_filenames[FILENAME_MAXRECORDS][FILENAME_MAXSIZE];

void sdk_init(){
  dbg_printf("SDK Init\n");
  gfx_Begin();
  unsigned short * addr=gfx_palette;
  for (int r=0;r<4;r++){
    for (int g=0;g<8;g++){
      for (int b=0;b<4;b++){
        int R=r*255/3,G=g*255/7,B=b*255/3;
        addr[(r<<5)|(g<<2)|b]=gfx_RGBTo1555(R,G,B);
        // dbg_printf("palette %i %i %i %i\n",(r<<5)|(g<<2)|b,R,G,B);
      }
    }
  }
  // 128-254 arc-en-ciel? 255 should remain white
}

void sdk_end(){
  dbg_printf("SDK End\n");
  gfx_End();
}

void clear_screen(void){
  gfx_FillScreen(255); // gfx_ZeroScreen(void);
}

int alpha=0,alphalock=0,prevalpha=0,shift=0;
int handle_f5(){
  if (alphalock)
    alphalock=3-alphalock;
  else
    alphalock=2;
  return alphalock;
}
void dbgprint(int i){
  char buf[16]={0};
  buf[0]='0'+i/100;
  buf[1]='0'+(i % 100)/10;
  buf[2]='0'+(i % 10);
  os_draw_string(20,60,SDK_WHITE,SDK_BLACK,buf,false);
}
int getkey(int allow_suspend){
  sync_screen();
  statusline(0);
  for (;;){
    int i=0;
    while (!i){
      i=os_GetCSC();
    }
    // dbgprint(i);
    int decal=(alpha>>1)<<5; // 0 or 32 for upper or lowercase
    int Alpha=alpha,Shift=shift;
    shift=0; prevalpha=alpha;
    if (!alphalock)
      alpha=0;
    switch (i){
    case sk_Fx:
      return Alpha?KEY_CTRL_F11:Shift?KEY_CTRL_F6:KEY_CTRL_F1;
    case sk_Fenetre:
      return Alpha?KEY_CTRL_F12:Shift?KEY_CTRL_F7:KEY_CTRL_F2;
    case sk_Zoom:
      return Alpha?KEY_CTRL_F13:Shift?KEY_CTRL_F8:KEY_CTRL_F3;      
    case sk_Trace:
      return Alpha?KEY_CTRL_F14:Shift?KEY_CTRL_F9:KEY_CTRL_F4;      
    case sk_Graph:
      return Alpha?KEY_CTRL_F15:Shift?KEY_CTRL_F10:KEY_CTRL_F5;      
    case sk_Mode:
      return KEY_CTRL_SETUP;
    case sk_Del:
      return KEY_CTRL_DEL;
    case sk_GraphVar:
      return KEY_CTRL_XTT;
      // sk_Stats
    case sk_Right:
      return Shift?KEY_SHIFT_RIGHT:KEY_CTRL_RIGHT;
    case sk_Left:
      return Shift?KEY_SHIFT_LEFT:KEY_CTRL_LEFT;
    case sk_Up:
      return Shift?KEY_CTRL_PAGEUP:KEY_CTRL_UP;
    case sk_Down:
      return Shift?KEY_CTRL_PAGEDOWN:KEY_CTRL_DOWN;
    case sk_Enter:
      return Alpha?KEY_SHIFT_ANS:KEY_CTRL_EXE;    
    case sk_Alpha:
      if (alphalock){
        alpha=alphalock=0;
      }
      else {
        if (Shift)
          alphalock=alpha=2;
        else {
          alpha=2;
          if (prevalpha)
            alphalock=alpha=prevalpha;            
        }
      }
      statusline(0);
      continue;
    case sk_2nd:
      if (alphalock)
        alpha=3-alpha; // maj <> min
      else
        shift=!Shift;
      statusline(0);
      continue;
    case sk_Math:
      return Alpha?KEY_CHAR_A+decal:KEY_CTRL_F6;
    case sk_Matrice:
      return Alpha?KEY_CHAR_B+decal:KEY_CHAR_MAT;
    case sk_Prgm:
      return Alpha?KEY_CHAR_C+decal:KEY_CTRL_PRGM;
    case sk_Vars:
      return KEY_CTRL_VARS;
    case sk_Annul:
      return Shift?KEY_CTRL_AC:KEY_CTRL_EXIT;
    case sk_TglExact:
      return KEY_CHAR_D+decal;
    case sk_Trig:
      return Alpha?KEY_CHAR_E+decal:(Shift?KEY_CHAR_PI:KEY_CHAR_SIN);
    case sk_Cos:
      return Alpha?KEY_CHAR_F+decal:KEY_CHAR_COS;
    case sk_Tan:
      return Alpha?KEY_CHAR_G+decal:KEY_CHAR_TAN;
    case sk_Power:
      return Alpha?KEY_CHAR_H+decal:KEY_CHAR_POW;
    case sk_Square:
      return Alpha?KEY_CHAR_I+decal:Shift?KEY_CHAR_ROOT:KEY_CHAR_SQUARE;
    case sk_Comma:
      return Alpha?KEY_CHAR_J+decal:Shift?KEY_CHAR_E:KEY_CHAR_COMMA;      
    case sk_LParen:
      return Alpha?KEY_CHAR_K+decal:Shift?KEY_CHAR_LBRACE:KEY_CHAR_LPAR;      
    case sk_RParen:
      return Alpha?KEY_CHAR_L+decal:Shift?KEY_CHAR_RBRACE:KEY_CHAR_RPAR;      
    case sk_Div:
      return Alpha?KEY_CHAR_M+decal:Shift?KEY_CHAR_E+32:KEY_CHAR_DIV;
    case sk_Log:
      return Alpha?KEY_CHAR_N+decal:Shift?KEY_CHAR_EXPN10:KEY_CHAR_LOG;
    case sk_7:
      return Alpha?KEY_CHAR_O+decal:KEY_CHAR_7;
    case sk_8:
      return Alpha?KEY_CHAR_P+decal:KEY_CHAR_8;
    case sk_9:
      return Alpha?KEY_CHAR_Q+decal:KEY_CHAR_9;
    case sk_Mul:
      return Alpha?KEY_CHAR_R+decal:Shift?KEY_CHAR_LBRCKT:KEY_CHAR_MULT;
    case sk_Ln:
      return Alpha?KEY_CHAR_S+decal:Shift?KEY_CHAR_EXP:KEY_CHAR_LN;
    case sk_4:
      return Alpha?KEY_CHAR_T+decal:KEY_CHAR_4;
    case sk_5:
      return Alpha?KEY_CHAR_U+decal:KEY_CHAR_5;
    case sk_6:
      return Alpha?KEY_CHAR_V+decal:KEY_CHAR_6;
    case sk_Sub:
      return Alpha?KEY_CHAR_W+decal:Shift?KEY_CHAR_RBRCKT:KEY_CHAR_MINUS;
    case sk_Store:
      return Alpha?KEY_CHAR_X+decal:KEY_CHAR_STORE;
    case sk_1:
      return Alpha?KEY_CHAR_Y+decal:KEY_CHAR_1;
    case sk_2:
      return Alpha?KEY_CHAR_Z+decal:KEY_CHAR_2;
    case sk_3:
      return Alpha?KEY_CHAR_THETA:KEY_CHAR_3;
    case sk_Add:
      return KEY_CHAR_PLUS;
    case sk_0:
      return Alpha?KEY_CHAR_SPACE:Shift?KEY_CTRL_CATALOG:KEY_CHAR_0;
    case sk_DecPnt:
      return Alpha?':':Shift?KEY_CHAR_I+32:KEY_CHAR_DP;
    case sk_Chs:
      return Alpha?'?':Shift?KEY_CHAR_ANS:KEY_CHAR_PMINUS;
    default:
      return i;
    }
  }
}
void GetKey(int * key){
  *key=getkey(0);
}
int iskeydown(int key){
  kb_Scan();
  return kb_IsDown(key);
}

// if (kb_On) ...
void enable_back_interrupt(){
  kb_EnableOnLatch();
}
void disable_back_interrupt(){
  kb_DisableOnLatch();
}
int isalphaactive(){
  return alpha;
}
int alphawasactive(int * key){
  return prevalpha;
}
void lock_alpha(){
  alpha=alphalock=1;
}
void reset_kbd(){
  shift=alpha=alphalock=0;
}
int GetSetupSetting(int k){
  if (k!=0x14) return -1;
  if (!alpha) return 0;
  if (!alphalock) return alpha==2?8:4;
  return alpha==2?0x88:0x84;
}

void os_wait_1ms(int ms){
  msleep(ms); // delay(ms)?
}
double millis(){
  return rtc_Days*86400.0+rtc_Hours*3600.+rtc_Minutes*60.+rtc_Seconds;
}
int os_set_angle_unit(int mode){
  if (mode) os_ResetFlag(TRIG,DEGREES); else os_SetFlag(TRIG,DEGREES);
  return true;
}

int os_get_angle_unit(){
  int i=os_TestFlag(TRIG,DEGREES);
  return i?0:1;
}
int file_exists(const char * filename){
  int h=ti_Open(filename, "r");
  if (!h)
    return false;
  ti_Close(h);
  return true;
}
int erase_file(const char * filename){
  if (!file_exists(filename))
    return false;
  ti_Delete(filename);
  return true;
}
const char * read_file(const char * filename){
  const char * ext=0;
  int l=strlen(filename);
  char var[9]={0};
  strncpy(var,filename,8);
  for (--l;l>0;--l){
    if (filename[l]=='.'){
      ext=filename+l+1;
      if (l<9)
        var[l]=0;
      break;
    }
  }
  int h=ti_Open(var, "r");
  if (!h)
    return 0;
  int s=ti_GetSize(h);
  if (s>7){
    //unsigned short u;
    //ti_Read(&u,1,2,h);
    char subtype[8]={0};
    ti_Read(subtype,1,4,h);
    if (strncmp(subtype,"PYCD",4)==0 || strncmp(subtype,"XCAS",4)==0){
      unsigned char dx;
      ti_Read(&dx,1,1,h);
      if (dx!=0){
        // skip desktop filename
        char buf[256]={0};
        ti_Read(buf,1,1,dx);
        s -= 4+dx;
        dbg_printf("subtype=%s filename=%s %i %i\n",subtype,buf,dx,s);
      }
      else
        s -= 4;
    }
    else
      ti_Seek(0,SEEK_SET,h);
  }
  char * ptr=0;
#if 0
  // Direct access to the data, ptr should not be used if any change to the TI variables occurs, unfortunately there is no 0 at end of string
  ptr= ti_GetDataPtr(h);
  ti_Close(h);
  dbg_printf("data=%x %x %x %x %x %x %x %x\n",ptr[0],ptr[1],ptr[2],ptr[3],ptr[4],ptr[5],ptr[6],ptr[7]);
  return ptr;
#endif
  // Code requiring a copy
  // if it starts with 
  // char * ptr=(char *) gfx_vram+LCD_WIDTH_PX*LCD_HEIGHT_PX; // pointer in vram buffer
  int S=os_MemChk((void **)&ptr);
  if (s>=S)
    return 0;
  S=ti_Read(ptr,1,s,h);
  ptr[S]=0;
  ti_Close(h);
  dbg_printf("data=%s\n",ptr);
  return ptr;
}
int write_file(const char * filename,const char * s,int len){
  // find extension
  const char * ext=0;
  int l=strlen(filename);
  char var[9]={0};
  strncpy(var,filename,8);
  for (--l;l>0;--l){
    if (filename[l]=='.'){
      ext=filename+l+1;
      if (l<9)
        var[l]=0;
      break;
    }
  }
  int h=ti_Open(var,"w");
  if (!h) return false;
  if (ext){
    bool ispy=strncmp(ext,"py",2)==0;
    bool isxw=strncmp(ext,"xw",2)==0;
    if (ispy || isxw){
      const char * subtype=isxw?"XCAS":"PYCD";
      ti_Write(subtype,strlen(subtype),1,h);
      unsigned char dx=strlen(filename)+1;
      ti_Write(&dx,1,1,h);
      ti_Write(filename,dx-1,1,h);
    }
  }
  int Len=ti_Write(s,1,len,h);
  ti_Close(h);
  return Len==len;
}

int os_file_browser(const char ** filenames,int maxrecords,const char * extension,int storage){
  if (maxrecords>FILENAME_MAXRECORDS)
    maxrecords=FILENAME_MAXRECORDS;
  void * ptr=os_GetSymTablePtr();
  int cur=0;
  for (int count=0;cur<maxrecords && ptr;count++){
    uint24_t type, l,j;
    char s[16]={0};
    char * dataptr=0;
    char * ext=0;
    ptr=os_NextSymEntry(ptr, &type, &l, s,&dataptr);
    if (l>=FILENAME_MAXSIZE || !dataptr)
      continue;
    s[l]=0;
    dbg_printf("filebrowser %s %i %x %x %x %x %x %x %x %x %x %x %x %x %x\n",s,type,dataptr[0]&0xff,dataptr[1]&0xff,dataptr[2]&0xff,dataptr[3]&0xff,dataptr[4]&0xff,dataptr[5]&0xff,dataptr[6]&0xff,dataptr[7]&0xff,dataptr[8]&0xff,dataptr[9]&0xff,dataptr[10]&0xff,dataptr[11]&0xff,dataptr[12]&0xff);
    // if type==21 dataptr[1]*256+dataptr[0]==size, then data
    // xcas session begins with 4 bytes size, on the 83 should be 00 00 xx xx
    if (type==21 && dataptr[2]==0 && dataptr[3]==0)
      ext="xw";
    // python app, starts with 2 bytes size, "PYCD" or "PYSC"
    // the script ifself begins at data.begin() + 6 + scriptOffset
    // where scriptOffset = dataptr[6] + 1
    if (!ext){
      if (strncmp(&dataptr[2],"PYCD",4)==0 || strncmp(&dataptr[2],"PYSC",4)==0)
        ext="py";
      else if (strncmp(&dataptr[2],"XCAS",4)==0)
        ext="xw";
      else { // extension from filename _xw or _py or _...
        //dbg_printf("os_file_browser %i %i %x\n",type,l,dataptr);
        //dbg_printf("filename %i %s\n",count,s);
        for (j=l-1;j>0;--j){
          if (s[j]=='_'){
            ext=s+j+1;
            break;
          }
        }
      }
    }
    if (ext && strcmp(ext,extension)==0){
      if (exam_mode &&
          (strcmp(s,"session")!=0
           )
          )
        continue;
      strncpy(os_filenames[cur],s,FILENAME_MAXSIZE);
      filenames[cur]=os_filenames[cur];
      dbg_printf("extension match %i %s %s\n",cur,s,filenames[cur]);
      ++cur;
    }
  }
  dbg_printf("filebrowser %i\n",cur);
  return cur;
}
// gfx_Begin, gfx_SetDrawBuffer(); gfx_End
// GFX_LCD_WIDTH, HEIGHT, gfx_vbuffer=LCD RAM buffer 76800 bytes
// gfx_vram Total of 153600 bytes in size = 320x240x2
// gfx_SetDrawBuffer()gfx_SetDrawScreen()
// uint8_t gfx_SetColor(uint8_t index)
// gfx_SetPixel(uint24_t x, uint8_t y)
// uint8_t gfx_GetPixel(uint24_t x, uint8_t y)
// gfx_FillRectangle(int x, int y, int width, int height)
// gfx_FillRectangle_NoClip(uint24_t x, uint8_t y, uint24_t width, uint8_t height)
// gfx_Wait(void)
// gfx_PrintStringXY(const char *string, int x, int y)
//gfx_SetTextFGColor(uint8_t color)
// gfx_SetTextScale(uint8_t width_scale, uint8_t height_scale)
// gfx_SetTextConfig
void sync_screen(){
  //gfx_Wait();
  // gfx_BlitBuffer(); // shoud be done if gfx_SetDrawBuffer() is active;
}
int c_rgb565to888(int c){
  c &= 0xffff;
  int r=(c>>11)&0x1f,g=(c>>5)&0x3f,b=c&0x1f;
  return (r<<19)|(g<<10)|(b<<3);
}

int convertcolor(int c){
  // convert 16 bits to default palette
  c &= 0xffff;
  int r=(c>>11)&0x1f,g=(c>>5)&0x3f,b=c&0x1f;
  int R = ((r>>3)<<5) | ((g>>3)<<2) | (b>>3);
  //dbg_printf("convert %i r=%i g=%i b=%i to %i\n",c,r,g,b,R);
  return R;
}
void setcolor(int c){
  gfx_SetColor(convertcolor(c));
  //gfx_SetTextTransparentColor(0);
}
void os_set_pixel(int x,int y,int c){
  setcolor(c);
  gfx_SetPixel(x,y);
}
void os_fill_rect(int x,int y,int w,int h,int c){
  setcolor(c);
  gfx_FillRectangle(x,y,w,h);
}
int os_get_pixel(int x,int y){
  return gfx_GetPixel(x,y);
}

// FIXME? use gfx_SetTransparentColor with a value != FG and BG instead of fill rectangle
int os_draw_string_small(int x,int y,int c,int bg,const char * s,int fake){
  y+=STATUS_AREA_PX;
  gfx_SetTextScale(1,1);
  int dx=gfx_GetStringWidth(s);
  if (!fake){
    gfx_SetColor(bg);
    gfx_FillRectangle(x,y,dx,8);
    int c_=gfx_SetTextFGColor(c);
    int bg_=gfx_SetTextBGColor(bg);
    gfx_PrintStringXY(s,x,y);
    gfx_SetTextFGColor(c_);
    gfx_SetTextBGColor(bg_);
  }
  return x+dx; 
}
int os_draw_string_medium(int x,int y,int c,int bg,const char * s,int fake){
  y+=STATUS_AREA_PX;
  gfx_SetTextScale(1,2);
  //gfx_SetFontHeight(12);
  int dx=gfx_GetStringWidth(s);
  if (!fake){
    gfx_SetColor(bg);
    gfx_FillRectangle(x,y,dx,16);
    int c_=gfx_SetTextFGColor(c);
    int bg_=gfx_SetTextBGColor(bg);
    gfx_PrintStringXY(s,x,y);
    gfx_SetTextFGColor(c_);
    gfx_SetTextBGColor(bg_);
  }
  return x+dx; 
}
int os_draw_string(int x,int y,int c,int bg,const char * s,int fake){
  y+=STATUS_AREA_PX;
  gfx_SetTextScale(2,2);
  int dx=gfx_GetStringWidth(s);
  if (!fake){
    gfx_SetColor(bg);
    gfx_FillRectangle(x,y,dx,16);
    int c_=gfx_SetTextFGColor(c);
    int bg_=gfx_SetTextBGColor(bg);
    gfx_PrintStringXY(s,x,y);
    gfx_SetTextFGColor(c_);
    gfx_SetTextBGColor(bg_);
  }
  return x+dx; 
}

const int statuscolor=12345;
void statuslinemsg(const char * msg){
  os_draw_string(0,-STATUS_AREA_PX,statuscolor,SDK_BLACK,msg,false);
}

void set_time(int h,int m){
  rtc_Set(rtc_Seconds,m,h,rtc_Days);
}

void get_time(int *h,int *m){
  *h=rtc_Hours;
  *m=rtc_Minutes;
}

void display_time(){
  int h=rtc_Hours,m=rtc_Minutes;
  char msg[10];
  msg[0]=' ';
  msg[1]='0'+(h/10);
  msg[2]='0'+(h%10);
  msg[3]= 'h';
  msg[4]= ('0'+(m/10));
  msg[5]= ('0'+(m%10));
  msg[6]=0;
  //msg[6]= 'm';
  //msg[7] = ('0'+(s/10));
  //msg[8] = ('0'+(s%10));
  //msg[9]=0;
  os_fill_rect(270,0,LCD_WIDTH_PX-270,15,SDK_BLACK);
  os_draw_string_medium(270,-STATUS_AREA_PX,statuscolor,SDK_BLACK,msg,false);
}

void statusflags(){
  char *msg=0;
  if (alpha==2){
      msg=alphalock?"alock":"alpha";
  }
  else if (alpha==1){
      msg=alphalock?"ALOCK":"ALPHA";
  }
  else {
    if (shift)
      msg="2nd";
    else
      msg="";
  }
  os_fill_rect(0,0,LCD_WIDTH_PX,16,SDK_BLACK);
  os_draw_string_medium(225,-STATUS_AREA_PX,statuscolor,SDK_BLACK,msg,false);
  os_draw_string_medium(160,-STATUS_AREA_PX,statuscolor,SDK_BLACK,os_get_angle_unit()?" rad ":" deg ",false);  
  display_time();
}
void statusline(int mode){
  statusflags();
  if (mode==0)
    os_draw_string_medium(190,-STATUS_AREA_PX,statuscolor,SDK_BLACK," CAS ",false);
  if (mode==0)
    return;
  sync_screen();
}
#endif

#ifdef NSPIRE_NEWLIB
// NB changes for the nspire cx ii
// on_key_pressed() should be modified (returns always true)
// https://hackspire.org/index.php?title=Memory-mapped_I/O_ports_on_CX_II#90140000_-_Power_management
// cx ii power management 0x90140000,
// cx 900B0018 (R/W), 900B0020 (?)
// cx ii 90140050 (R/W): Disable bus access to peripherals. Reads will just return the last word read from anywhere in the address range, and writes will be ignored.
// cx 900F0020 (R/W): LCD contrast/backlight. Valid range for contrast: 0x11a to 0x1ce; normal value is 0x174. However, it can range from 0x100 (backlight off) to about 0x1d0 (about max brightness).
// -> cx ii The OS controls the LCD backlight by writing to 90130018.
#include <libndls.h>
#include "os.h" // Ndless/ndless-sdk/include/os.h
#include <unistd.h>
#include <stdio.h>
#include <dirent.h>
#include <ngc.h>
#include "k_defs.h"

void sdk_init(void){
  lcd_init(lcd_type()); // clrscr();
}

void sdk_end(void){
  lcd_init(SCR_TYPE_INVALID);
  refresh_osscr();
}

int c_rgb565to888(int c){
  c &= 0xffff;
  int r=(c>>11)&0x1f,g=(c>>5)&0x3f,b=c&0x1f;
  return (r<<19)|(g<<10)|(b<<3);
}

const int nspire_statusarea=18;
int nspireemu=false;

int waitforvblank(){
  return 0;
}

int back_key_pressed(){
  return isKeyPressed(KEY_NSPIRE_DEL);
}
// next 3 functions may be void if not inside a window class hierarchy
void os_show_graph(){} // show graph inside Python shell (Numworks), not used
void os_hide_graph(){} // hide graph, not used anymore
void os_redraw(){} // force redraw of window class hierarchy

int os_set_angle_unit(int mode){
  return false;
}
int os_get_angle_unit(){
  return 0;
}

double millis(){
  unsigned NSPIRE_RTC_ADDR=0x90090000;
  unsigned t1= * (volatile unsigned *) NSPIRE_RTC_ADDR;
  return 1000.0*t1;
}


void get_hms(int *h,int *m,int *s){
  unsigned NSPIRE_RTC_ADDR=0x90090000;
  unsigned t1= * (volatile unsigned *) NSPIRE_RTC_ADDR;
  if (exam_mode){
    unsigned t=t1-exam_start;
    if (exam_duration>0 && t>exam_duration){
      ;//set_exam_mode(0);
    }
    else {
      if (exam_duration>0)
	t1=exam_duration-t;
      else {
	if (exam_duration<0 && t<-exam_duration)
	  t1=-exam_duration-t;
      }	
    }
  }
  unsigned d=t1/86400;
  *s=t1%86400;
  *h=*s/3600;
  *m=(*s-3600* *h)/60;
  *s%=60;
}

void get_time(int *h,int *m){
  int s;
  get_hms(h,m,&s);
}

void set_time(int h,int m){
  // FIXME
}

#ifndef is_cx2
#define is_cx2 false
#endif

double loopsleep(int ms){
  double n=ms*(is_cx2?3000:1000),j=0.0;
  for (double i=0;i<n;++i){
    j+=i;
  }
  return j;
}

void ck_msleep(int ms){
  //msleep(ms);
  loopsleep(ms);
}

void os_wait_1ms(int ms){
  ck_msleep(ms);
}

int file_exists(const char * filename){
  if (access(filename,R_OK))
    return false;
  return true;
}

int erase_file(const char * filename){
  return remove(filename)==0;
}

char nspire_filebuf[NSPIRE_FILEBUFFER];

const char * read_file(const char * filename){
  if (exam_mode &&
      (strcmp(filename,"session.xw")!=0 &&
       strcmp(filename,"session.xw.tns")!=0 &&
       strcmp(filename,"session.py")!=0 &&
       strcmp(filename,"session.py.tns")!=0 
       )
      )
    return 0;
  FILE * f = fopen(filename,"r");
  if (!f) return 0;
  fseek(f,0L,SEEK_END);
  unsigned s = ftell(f);
  fseek(f,0L,SEEK_SET);
  if (s>NSPIRE_FILEBUFFER-1){
    fclose(f);    
    return 0;
  }
  for (int i=0;i<s;++i){
    if (feof(f))
      break;
    nspire_filebuf[i]=fgetc(f);
  }
  nspire_filebuf[s]=0;
  fclose(f);
  return nspire_filebuf;
}

int write_file(const char * filename,const char * s,int len){
  if (exam_mode &&
      (strcmp(filename,"session.xw")!=0 &&
       strcmp(filename,"session.xw.tns")!=0 &&
       strcmp(filename,"session.py")!=0 &&
       strcmp(filename,"session.py.tns")!=0 
       )
      )
    return 0;
  FILE * f=fopen(filename,"wb");
  if (!f) return false;
  if (!len) len=strlen(s);
  for (int i=0;i<len;++i)
    fputc(s[i],f);
  fclose(f);
  return 1;
}

#define FILENAME_MAXRECORDS 64
#define FILENAME_MAXSIZE 16
char os_filenames[FILENAME_MAXRECORDS][FILENAME_MAXSIZE];
int c_trialpha(const void *p1,const void * p2){
  int i=strcmp(* (char * const *) p1, * (char * const *) p2);
  return i;
}
int os_file_browser(const char ** filenames,int maxrecords,const char * extension,int storage){ // storage is ignored on nspire
  DIR *dp;
  struct dirent *ep;
  if (maxrecords>FILENAME_MAXRECORDS-1)
    maxrecords=FILENAME_MAXRECORDS-1;
  dp = opendir (".");
  if (dp == NULL){
    filenames[0]=0;
    return 0;
  }
  int cur=0;
  while ( (ep = readdir (dp)) && cur<maxrecords){
    const char * s_=ep->d_name,*ext=0;
    int l=strlen(s_),j;
    char s[l+1];
    strcpy(s,s_);
    for (j=l-1;j>0;--j){
      if (s[j]=='.'){
	ext=s+j+1;
	break;
      }
    }
    if (ext && strcmp(ext,"tns")==0){
      s[j]=0;
      for (;j>0;--j){
	if (s[j]=='.'){
	  ext=s+j+1;
	  break;
	}
      }
    }
    if (ext && strcmp(ext,extension)==0){
      if (exam_mode &&
	  (strcmp(s_,"session.xw")!=0 &&
	   strcmp(s_,"session.xw.tns")!=0 &&
	   strcmp(s_,"session.py")!=0 &&
	   strcmp(s_,"session.py.tns")!=0 
	   )
	  )
	continue;
      strncpy(os_filenames[cur],s_,FILENAME_MAXSIZE);
      filenames[cur]=os_filenames[cur];
      ++cur;
    }
  }
  closedir (dp);
  filenames[cur]=NULL;
#if 0
  qsort(filenames,cur,sizeof(char *),c_trialpha);
#else
  // qsort would be faster for large n, but here n<FILENAME_MAXRECORDS
  for (;;){
    int finished=true;
    for (int i=1;i<cur;++i){
      if (strcmp(filenames[i-1],filenames[i])>0){
	finished=false;
	const char * tmp=filenames[i-1];
	filenames[i-1]=filenames[i];
	filenames[i]=tmp;
      }
    }
    if (finished)
      break;
  }
#endif
  return cur;
}

Gc nspire_gc=0;

void reset_gc(){
  if (nspire_gc){
    gui_gc_finish(nspire_gc);
    //gui_gc_free(nspire_gc);
  }
  nspire_gc=0;
}

Gc * get_gc(){
  if (!nspire_gc){
    nspire_gc=gui_gc_global_GC();
    gui_gc_setRegion(nspire_gc, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    gui_gc_begin(nspire_gc);
  }
  return &nspire_gc;
}

void os_set_pixel(int x,int y,int c){
  get_gc();
  gui_gc_setColor(nspire_gc,c_rgb565to888(c));
  gui_gc_drawRect(nspire_gc,x,y+nspire_statusarea,0,0);
}

void os_fill_rect(int x,int y,int w,int h,int c){
  get_gc();
  gui_gc_setColor(nspire_gc,c_rgb565to888(c));
  gui_gc_fillRect(nspire_gc,x,y+nspire_statusarea,w,h);
}

int os_get_pixel(int x,int y){
  if (x<0 || x>=SCREEN_WIDTH || y<0 || y>=SCREEN_HEIGHT)
    return -1;
#if 1
  get_gc();
  char ** off_buff = ((((char *****)nspire_gc)[9])[0])[0x8];
  int res = *(unsigned short *) (off_buff[y+nspire_statusarea] + 2*x);
  return res;
#else
  unsigned short * addr=*(unsigned short **) 0xC0000010;
  int r=addr[(y+nspire_statusarea)*SCREEN_WIDTH+x];
  return r;
#endif
}

int nspire_draw_string(int x,int y,int c,int bg,int f,const char * s,int fake){
  // void ascii2utf16(void *buf, const char *str, int max_size): converts the UTF-8 string str to the UTF-16 string buf of size max_size.
  int l=strlen(s);
  char utf16[2*l+2];
  ascii2utf16(utf16,s,l);
  utf16[2*l]=0;
  utf16[2*l+1]=0;
  get_gc();
  gui_gc_setFont(nspire_gc,f);
  int dx=gui_gc_getStringWidth(nspire_gc, f, utf16, 0, l) ;
  if (fake)
    return x+dx;
  int dy=17;
  if (f==Regular9)
    dy=13;
  if (f==Regular11)
    dy=16;
  gui_gc_setColor(nspire_gc,c_rgb565to888(bg));
  gui_gc_fillRect(nspire_gc,x,y,dx,dy);
  gui_gc_setColor(nspire_gc,c_rgb565to888(c));
  //gui_gc_setPen(nspire_gc, GC_PS_MEDIUM, GC_PM_SMOOTH);
  gui_gc_drawString(nspire_gc, utf16, x, y-1, GC_SM_NORMAL | GC_SM_TOP); // normal mode
  return x+dx;
}

int os_draw_string(int x,int y,int c,int bg,const char * s,int fake){
  get_gc();
  gui_gc_clipRect(nspire_gc,0,nspire_statusarea,SCREEN_WIDTH,SCREEN_HEIGHT-nspire_statusarea,0);
  int i=nspire_draw_string(x,y+nspire_statusarea,c,bg,Regular12,s,fake);
  gui_gc_clipRect(nspire_gc,0,0,SCREEN_WIDTH,SCREEN_HEIGHT,GC_CRO_RESET);
  return i;
}
int os_draw_string_small(int x,int y,int c,int bg,const char * s,int fake){
  get_gc();
  gui_gc_clipRect(nspire_gc,0,nspire_statusarea,SCREEN_WIDTH,SCREEN_HEIGHT-nspire_statusarea,GC_CRO_SET);
  int i=nspire_draw_string(x,y+nspire_statusarea,c,bg,Regular9,s,fake);
  gui_gc_clipRect(nspire_gc,0,0,SCREEN_WIDTH,SCREEN_HEIGHT,GC_CRO_RESET);
  return i;
}

int os_draw_string_medium(int x,int y,int c,int bg,const char * s,int fake){
  get_gc();
  gui_gc_clipRect(nspire_gc,0,nspire_statusarea,SCREEN_WIDTH,SCREEN_HEIGHT-nspire_statusarea,GC_CRO_SET);
  int i=nspire_draw_string(x,y+nspire_statusarea,c,bg,Regular11,s,fake);
  gui_gc_clipRect(nspire_gc,0,0,SCREEN_WIDTH,SCREEN_HEIGHT,GC_CRO_RESET);
  return i;
}

void statuslinemsg(const char * msg){
  get_gc();
  int bg=exam_bg();
  gui_gc_setColor(nspire_gc,c_rgb565to888(bg));
  gui_gc_fillRect(nspire_gc,0,0,SCREEN_WIDTH,nspire_statusarea);
  nspire_draw_string(0,0,exam_mode?0xffff:0,bg,Regular9,msg,false);
  if (nspireemu)
    nspire_draw_string(190,0,exam_mode?0xffff:0,bg,Regular9," emu ",false);
  else
    nspire_draw_string(190,0,exam_mode?0xffff:0,bg,Regular9," CAS ",false);    
}

void display_time(){
  int h,m,s;
  get_hms(&h,&m,&s);
  char msg[10];
  msg[0]=' ';
  msg[1]='0'+(h/10);
  msg[2]='0'+(h%10);
  msg[3]= 'h';
  msg[4]= ('0'+(m/10));
  msg[5]= ('0'+(m%10));
  msg[6]=0;
  //msg[6]= 'm';
  //msg[7] = ('0'+(s/10));
  //msg[8] = ('0'+(s%10));
  //msg[9]=0;
  int bg=exam_bg();
  gui_gc_setColor(nspire_gc,c_rgb565to888(bg));
  gui_gc_fillRect(nspire_gc,270,0,SCREEN_WIDTH-270,nspire_statusarea);
  nspire_draw_string(270,0,exam_mode?0xffff:0,bg,Regular9,msg,false);
}

void sync_screen(){
  get_gc();
  //gui_gc_finish(nspire_gc);
  gui_gc_blit_to_screen(nspire_gc);
  ck_msleep(10);
  //nspire_gc=0;
  // gui_gc_begin(nspire_gc);
}

// Nspire peripheral reset :
// https://github.com/nDroidProject/nDroid-bootloader/blob/master/kernel.c
// https://hackspire.org/index.php?title=Memory-mapped_I/O_ports_on_CX#CC000000_-_SHA-256_hash_generator
// hardware ports
// https://hackspire.org/index.php?title=Memory-mapped_I/O_ports_on_CX

int nspire_shift=0;
int nspire_ctrl=0;
int nspire_select=false;
void statusflags(){
  char *msg=0;
  if (nspire_ctrl){
    if (nspire_shift)
      msg="shift ctrl";
    else
      msg="        ctrl";
  }
  else {
    if (nspire_shift)
      msg="shift";
    else
      msg="";
  }
  int bg=exam_bg();
  gui_gc_setColor(nspire_gc,c_rgb565to888(bg));
  gui_gc_fillRect(nspire_gc,210,0,SCREEN_WIDTH-210,nspire_statusarea);
  nspire_draw_string(224,0,exam_mode?0xffff:0,bg,Regular9,msg,false);
  if (nspireemu)
    nspire_draw_string(190,0,exam_mode?0xffff:0,bg,Regular9," emu ",false);
  else
    nspire_draw_string(190,0,0xf800,bg,Regular9," CAS ",false);    
}
void statusline(int mode){
  statusflags();
  display_time();
  if (mode==0)
    return;
  sync_screen();
}

#define EVENT_QUEUE_SIZE 64 // Doit de préférence être une puissance de 2

typedef struct {
  SDL_Event events[EVENT_QUEUE_SIZE];
  volatile int head; // Seul le thread d'entrée écrit ici
  volatile int tail; // Seul le thread principal écrit ici
} event_queue_t;

static volatile event_queue_t g_event_queue = { .head = 0, .tail = 0 };

int push_event(const SDL_Event *event) {
  if (0) PrintfXY(0,0,"push %x %x                  ",event->type,event->key.sym); // loopsleep(1000);
  int next_head = (g_event_queue.head + 1) % EVENT_QUEUE_SIZE;
  // Si la file est pleine, on abandonne l'événement (head rattrape tail)
  if (next_head == g_event_queue.tail) 
    return 0; 
  g_event_queue.events[g_event_queue.head] = *event;
  DMB; // Barrière mémoire 
  g_event_queue.head = next_head;
  return 1;
}

static void enqueue_sdl_mouse_event(Uint8 type, Uint8 button, int x, int y) {
  if (0) PrintfXY(0,0,"mouse %x %x                  ",x,y); // loopsleep(1000);
  SDL_Event ev;
  ev.type = type;
  // Recadrage Y et clamp pour rester dans les bornes du jeu (320x200)
  if (y < 0) y = 0;
  if (y >= LCD_HEIGHT_PX) game_y = LCD_HEIGHT_PX-1;
  if (x < 0) x = 0;
  if (x >= LCD_WIDTH_PX) x = LCD_WIDTH_PX-1;
  if (type == SDL_MOUSEMOTION) {
    ev.motion.x = x;
    ev.motion.y = game_y;
  } else { // SDL_MOUSEBUTTONDOWN / SDL_MOUSEBUTTONUP
    ev.button.button = button;
    ev.button.x = x;
    ev.button.y = game_y;
  }
  push_event(&ev);
}

int queue_event_manager(void *ptr) {
  ui_event_t e;
  for (int i = 0;; i++) {
    if (GetEvent(&e)) {
      unsigned *ptr_ev = (unsigned *)&e;
      unsigned prime_event = ptr_ev[7];
      if (prime_event == 0x10) { // Key down
	prime_keydown = ptr_ev[8] >> 16;
	unsigned k = prime_translate(prime_keydown);
	SDL_Event ev;
	ev.type = SDL_KEYDOWN;
	ev.key.sym = k;
	push_event(&ev);
      } else if (prime_event == 0x100000) { // Key up
	if (prime_keydown==0x83){
	  rgbSetColor(0xff0000);  rgbSetBkColor(0);  Printf("\f  *** ON pressed *** "); // loopsleep(200);
	  sdk_ctrl_c=1;
	}
	unsigned k = prime_translate(ptr_ev[8] >> 16);
	SDL_Event ev;
	ev.type = SDL_KEYUP;
	ev.key.sym = k;
	push_event(&ev);
	prime_keydown = 0;
      }
      else if (prime_event == 0x1) { // Mouse Push
	prime_mousex = ptr_ev[8] >> 16;
	prime_mousey = ptr_ev[9];
	prime_mousedown = 1;
	// 1. Déplacer la souris sous le point de contact
	enqueue_sdl_mouse_event(SDL_MOUSEMOTION, 0, prime_mousex, prime_mousey);
	// 2. Enfoncer le bouton gauche
	enqueue_sdl_mouse_event(SDL_MOUSEBUTTONDOWN, SDL_BUTTON_LEFT, prime_mousex, prime_mousey);
      } else if (prime_event == 0x2 && prime_mousedown) { // Mouse Drag
	prime_mousex = ptr_ev[8] >> 16;
	prime_mousey = ptr_ev[9];
	// Déplacement de la souris pendant l'appui
	enqueue_sdl_mouse_event(SDL_MOUSEMOTION, 0, prime_mousex, prime_mousey);
      } else if (prime_event == 0x8 && prime_mousedown) { // Mouse Release
	prime_mousex = ptr_ev[8] >> 16;
	prime_mousey = ptr_ev[9];
	prime_mousedown = 0;
	// Relâchement du bouton gauche
	enqueue_sdl_mouse_event(SDL_MOUSEBUTTONUP, SDL_BUTTON_LEFT, prime_mousex, prime_mousey);
      }
    }
    // Petite pause pour relâcher le CPU si la file GetEvent est vide
    OSSleep(5);
  }
  return 0;
}

// SDL_PollEvent: non blocking read of events
int SDL_PollEvent(SDL_Event *event) {
  DMB;
  if (g_event_queue.head == g_event_queue.tail) 
    return 0;    // Si head == tail, la file est vide
  //Printf("\fpollevent %i",g_event_queue.tail); loopsleep(1000);
  *event = g_event_queue.events[g_event_queue.tail];
  g_event_queue.tail = (g_event_queue.tail + 1) % EVENT_QUEUE_SIZE;
  return 1;
}

int SDL_Init(unsigned flags) {
  if (get_fb() == 2) 
    return -1; // Échec d'initialisation de l'affichage
  start_ticks = millis(); 
  // reset queue
  g_event_queue.head = 0;
  g_event_queue.tail = 0;
  if (!ev_threadptr){
    ev_threadptr = OSCreateThread(queue_event_manager, 0,0,0);
    if (ev_threadptr == NULL) 
      return -1;
  }  
  ++flags; // does not do anything
  return 0; // 0 = Succès selon la spécification SDL
}

void SDL_Quit(void) {
  if (ev_threadptr != NULL) {
    OSTerminateThread((thread_t*) ev_threadptr,0);
    ev_threadptr = NULL;
  }
}

#define SHIFTCTRL(x, y, z) (nspire_ctrl ? (z) : nspire_shift ? (y) : (x))
#define SHIFT(x, y) SHIFTCTRL(x, y, x)
#define CTRL(x, y) SHIFTCTRL(x, x, y)
#define NORMAL(x) SHIFTCTRL(x, x, x)

int ascii_get(int* adaptive_cursor_state){
  if (isKeyPressed(KEY_NSPIRE_CTRL)){
    nspire_ctrl=!nspire_ctrl;
    statusline(0);
    sync_screen();
    return -2;
  }
  if (isKeyPressed(KEY_NSPIRE_SHIFT)){
    nspire_shift=!nspire_shift;
    statusline(0);
    sync_screen();
    return -1;
  }
  *adaptive_cursor_state = SHIFTCTRL(0, 1, 4);
  if (isKeyPressed(KEY_NSPIRE_LEFT)|| isKeyPressed(KEY_NSPIRE_LEFTUP) || isKeyPressed(KEY_NSPIRE_DOWNLEFT))		return SHIFTCTRL(KEY_CTRL_LEFT,KEY_SHIFT_LEFT,KEY_LEFT_CTRL);
  if (isKeyPressed(KEY_NSPIRE_RIGHT)|| isKeyPressed(KEY_NSPIRE_UPRIGHT) || isKeyPressed(KEY_NSPIRE_RIGHTDOWN))		return SHIFTCTRL(KEY_CTRL_RIGHT,KEY_SHIFT_RIGHT,KEY_RIGHT_CTRL);
  if (isKeyPressed(KEY_NSPIRE_UP))		return SHIFTCTRL(KEY_CTRL_UP,KEY_CTRL_PAGEUP,KEY_UP_CTRL);
  if (isKeyPressed(KEY_NSPIRE_DOWN))		return SHIFTCTRL(KEY_CTRL_DOWN,KEY_CTRL_PAGEDOWN,KEY_DOWN_CTRL);
	
  if (isKeyPressed(KEY_NSPIRE_ESC)) return KEY_CTRL_EXIT ;
  if (isKeyPressed(KEY_NSPIRE_HOME)) return KEY_CTRL_MENU ;
  if (isKeyPressed(KEY_NSPIRE_MENU)) return KEY_CTRL_CATALOG ;
  if (isKeyPressed(KEY_NSPIRE_SIN))		return SHIFT(KEY_CHAR_SIN,KEY_CHAR_ASIN);
  if (isKeyPressed(KEY_NSPIRE_COS))		return SHIFT(KEY_CHAR_COS,KEY_CHAR_ACOS);
  if (isKeyPressed(KEY_NSPIRE_TAN))		return SHIFT(KEY_CHAR_TAN,KEY_CHAR_ATAN);
  
  // Characters
  if (isKeyPressed(KEY_NSPIRE_A)) return SHIFTCTRL('a','A',KEY_CTRL_A);
  if (isKeyPressed(KEY_NSPIRE_B)) return SHIFTCTRL('b','B',KEY_BOOK);
  if (isKeyPressed(KEY_NSPIRE_C)) return SHIFTCTRL('c','C',KEY_CTRL_CLIP);
  if (isKeyPressed(KEY_NSPIRE_D)) return SHIFTCTRL('d','D',KEY_CTRL_D);
  if (isKeyPressed(KEY_NSPIRE_E)) return SHIFTCTRL('e','E',KEY_CTRL_F10);
  if (isKeyPressed(KEY_NSPIRE_F)) return SHIFTCTRL('f','F',KEY_CTRL_F11);
  if (isKeyPressed(KEY_NSPIRE_G)) return SHIFTCTRL('g','G',KEY_CTRL_F12);
  if (isKeyPressed(KEY_NSPIRE_H)) return SHIFTCTRL('h','H',KEY_CTRL_F13);
  if (isKeyPressed(KEY_NSPIRE_I)) return SHIFTCTRL('i','I',KEY_CTRL_F14);
  if (isKeyPressed(KEY_NSPIRE_J)) return SHIFTCTRL('j','J',KEY_CTRL_F15);
  if (isKeyPressed(KEY_NSPIRE_K)) return SHIFTCTRL('k','K',KEY_CTRL_AC);
  if (isKeyPressed(KEY_NSPIRE_L)) return SHIFTCTRL('l','L',KEY_CTRL_F14);
  if (isKeyPressed(KEY_NSPIRE_M)) return SHIFTCTRL('m','M',KEY_CTRL_CATALOG);
  if (isKeyPressed(KEY_NSPIRE_N)) return SHIFTCTRL('n','N',KEY_CTRL_N);
  if (isKeyPressed(KEY_NSPIRE_O)) return SHIFTCTRL('o','O',KEY_SHIFT_OPTN);
  if (isKeyPressed(KEY_NSPIRE_P)) return SHIFTCTRL('p','P',KEY_CTRL_PRGM);
  if (isKeyPressed(KEY_NSPIRE_Q)) return SHIFT('q','Q');
  if (isKeyPressed(KEY_NSPIRE_R)) return SHIFTCTRL('r','R',KEY_CTRL_R);
  if (isKeyPressed(KEY_NSPIRE_S)) return SHIFTCTRL('s','S',KEY_CTRL_S);
  if (isKeyPressed(KEY_NSPIRE_T)) return SHIFTCTRL('t','T',KEY_CTRL_T);
  if (isKeyPressed(KEY_NSPIRE_U)) return SHIFTCTRL('u','U',KEY_CTRL_F13);
  if (isKeyPressed(KEY_NSPIRE_V)) return SHIFTCTRL('v','V',KEY_CTRL_PASTE);
  if (isKeyPressed(KEY_NSPIRE_W)) return SHIFT('w','W');
  if (isKeyPressed(KEY_NSPIRE_X)) return SHIFTCTRL('x','X',KEY_CTRL_CUT);
  if (isKeyPressed(KEY_NSPIRE_Y)) return SHIFT('y','Y');
  if (isKeyPressed(KEY_NSPIRE_Z)) return SHIFTCTRL('z','Z',KEY_CTRL_UNDO);

  // Numbers
  if (nspireemu){ // for firebird, redefine ctrl
    if (isKeyPressed(KEY_NSPIRE_0)) return SHIFTCTRL('0',KEY_CTRL_F10,')');
    if (isKeyPressed(KEY_NSPIRE_1)) return SHIFTCTRL('1',KEY_CTRL_F1,'!');
    if (isKeyPressed(KEY_NSPIRE_2)) return SHIFTCTRL('2',KEY_CTRL_F2,'@');
    if (isKeyPressed(KEY_NSPIRE_3)) return SHIFTCTRL('3',KEY_CTRL_F3,'#');
    if (isKeyPressed(KEY_NSPIRE_4)) return SHIFTCTRL('4',KEY_CTRL_F4,'$');
    if (isKeyPressed(KEY_NSPIRE_5)) return SHIFTCTRL('5',KEY_CTRL_F5,'%');
    if (isKeyPressed(KEY_NSPIRE_6)) return SHIFTCTRL('6',KEY_CTRL_F6,'^');
    if (isKeyPressed(KEY_NSPIRE_7)) return SHIFTCTRL('7',KEY_CTRL_F7,'&');
    if (isKeyPressed(KEY_NSPIRE_8)) return SHIFTCTRL('8',KEY_CTRL_F8,'*');
    if (isKeyPressed(KEY_NSPIRE_9)) return SHIFTCTRL('9',KEY_CTRL_F9,'(');
  }
  else {
    if (isKeyPressed(KEY_NSPIRE_0)) return SHIFTCTRL('0',KEY_CTRL_F10,KEY_CTRL_F10);
    if (isKeyPressed(KEY_NSPIRE_1)) return SHIFTCTRL('1',KEY_CTRL_F1,KEY_CTRL_F1);
    if (isKeyPressed(KEY_NSPIRE_2)) return SHIFTCTRL('2',KEY_CTRL_F2,KEY_CTRL_F2);
    if (isKeyPressed(KEY_NSPIRE_3)) return SHIFTCTRL('3',KEY_CTRL_F3,KEY_CTRL_F3);
    if (isKeyPressed(KEY_NSPIRE_4)) return SHIFTCTRL('4',KEY_CTRL_F4,KEY_CTRL_F4);
    if (isKeyPressed(KEY_NSPIRE_5)) return SHIFTCTRL('5',KEY_CTRL_F5,KEY_CTRL_F5);
    if (isKeyPressed(KEY_NSPIRE_6)) return SHIFTCTRL('6',KEY_CTRL_F6,KEY_CTRL_F6);
    if (isKeyPressed(KEY_NSPIRE_7)) return SHIFTCTRL('7',KEY_CTRL_F7,KEY_CTRL_F7);
    if (isKeyPressed(KEY_NSPIRE_8)) return SHIFTCTRL('8',KEY_CTRL_F8,KEY_CTRL_F8);
    if (isKeyPressed(KEY_NSPIRE_9)) return SHIFTCTRL('9',KEY_CTRL_F9,KEY_CTRL_F9);
  }
  
  // Symbols
  if (isKeyPressed(KEY_NSPIRE_FRAC)) return SHIFTCTRL(KEY_EQW_TEMPLATE,KEY_AFFECT,KEY_AFFECT);
  if (isKeyPressed(KEY_NSPIRE_SQU)) return CTRL(KEY_CHAR_SQUARE,KEY_CHAR_ROOT);
  if (isKeyPressed(KEY_NSPIRE_TENX)) return CTRL(KEY_CHAR_EXPN10,KEY_CHAR_LOG);
  if (isKeyPressed(KEY_NSPIRE_eEXP)) return CTRL(KEY_CHAR_EXPN,KEY_CHAR_LN);
  if (isKeyPressed(KEY_NSPIRE_COMMA))		return SHIFTCTRL(',',';',':');
  if (isKeyPressed(KEY_NSPIRE_PERIOD)) 	return SHIFTCTRL('.',KEY_CTRL_F11,':');
  if (isKeyPressed(KEY_NSPIRE_COLON))		return NORMAL(':');
  if (isKeyPressed(KEY_NSPIRE_LP))			return SHIFTCTRL('(',KEY_CTRL_F13,KEY_CHAR_CROCHETS);
  if (isKeyPressed(KEY_NSPIRE_RP))			return SHIFTCTRL(')',KEY_CTRL_F14,KEY_CHAR_ACCOLADES);
  if (isKeyPressed(KEY_NSPIRE_SPACE))		return SHIFTCTRL(' ','_','_');
  if (isKeyPressed(KEY_NSPIRE_DIVIDE))
    return SHIFTCTRL('/','%','\\');
  if (isKeyPressed(KEY_NSPIRE_MULTIPLY))	return SHIFTCTRL('*','\'','\"');
  if (isKeyPressed(KEY_NSPIRE_MINUS))		return SHIFTCTRL('-','_', '<');
  if (isKeyPressed(KEY_NSPIRE_NEGATIVE))	return SHIFTCTRL('-',KEY_CTRL_F12,KEY_CHAR_ANS);
  if (isKeyPressed(KEY_NSPIRE_PLUS))		return SHIFTCTRL('+', KEY_CHAR_NORMAL,'>');
  if (isKeyPressed(KEY_NSPIRE_EQU))		return SHIFTCTRL('=', '|',KEY_CHAR_STORE);
  if (isKeyPressed(KEY_NSPIRE_LTHAN))		return NORMAL('<');
  if (isKeyPressed(KEY_NSPIRE_GTHAN))		return NORMAL('>');
  if (isKeyPressed(KEY_NSPIRE_QUOTE))		return NORMAL('\"');
  if (isKeyPressed(KEY_NSPIRE_APOSTROPHE))	return NORMAL('\'');
  if (isKeyPressed(KEY_NSPIRE_QUES))		return SHIFTCTRL('?','|','!');
  if (isKeyPressed(KEY_NSPIRE_QUESEXCL))	return SHIFTCTRL('?','|','!');
  if (isKeyPressed(KEY_NSPIRE_BAR))		return NORMAL('|');
  if (isKeyPressed(KEY_NSPIRE_EXP))		return SHIFT('^',KEY_CHAR_RECIP);
  if (isKeyPressed(KEY_NSPIRE_EE))		return SHIFTCTRL('&','%', '@');
  if (isKeyPressed(KEY_NSPIRE_PI)) return KEY_CHAR_PI;
  if (isKeyPressed(KEY_NSPIRE_FLAG)) return SHIFTCTRL(';',':',KEY_CHAR_IMGNRY);
  if (isKeyPressed(KEY_NSPIRE_ENTER))		return SHIFTCTRL(KEY_CTRL_OK,'~',KEY_CTRL_EXE);
  if (isKeyPressed(KEY_NSPIRE_TRIG))		return SHIFTCTRL(KEY_CHAR_SIN,KEY_CHAR_COS,KEY_CHAR_TAN);
  
  // Special chars
  if (isKeyPressed(KEY_NSPIRE_SCRATCHPAD)) return SHIFTCTRL(KEY_CTRL_SETUP,KEY_LOAD,KEY_SAVE);
  if (isKeyPressed(KEY_NSPIRE_VAR)) return SHIFTCTRL(KEY_CTRL_VARS,KEY_CHAR_FACTOR,KEY_CHAR_STORE);
  if (isKeyPressed(KEY_NSPIRE_DOC))		return SHIFTCTRL(KEY_CTRL_MENU,KEY_CTRL_SD,KEY_CTRL_INS);
  if (isKeyPressed(KEY_NSPIRE_CAT))		return KEY_BOOK;
  if (isKeyPressed(KEY_NSPIRE_DEL))		return SHIFTCTRL(KEY_CTRL_DEL,KEY_CTRL_DEL,KEY_CTRL_AC);
  if (isKeyPressed(KEY_NSPIRE_RET))		return KEY_CTRL_EXE;
  if (isKeyPressed(KEY_NSPIRE_TAB))		return '\t';
  
  return 0;
}

int handle_f5(){ return 0; }
int iskeydown(int key){
  t_key t=KEY_NSPIRE_SPACE;
  switch (key){
  case 0:
    t=KEY_NSPIRE_LEFT;
    break;
  case 1:
    t=KEY_NSPIRE_UP;
    break;
  case 2:
    t=KEY_NSPIRE_DOWN;
    break;
  case 3:
    t=KEY_NSPIRE_RIGHT;
    break;
  case 4:
    t=KEY_NSPIRE_ENTER;
    break;
  case 5:
    t=KEY_NSPIRE_ESC;
    break;
  case 6:
    t=KEY_NSPIRE_HOME;
    break;
  case 7:
    t=KEY_NSPIRE_MENU;
    break;
  case 12:
    t=KEY_NSPIRE_SHIFT;
    break;
  case 13:
    t=KEY_NSPIRE_CTRL;
    break;
  case 14:
    t=KEY_NSPIRE_SCRATCHPAD;
    break;
  case 15:
    t=KEY_NSPIRE_VAR;
    break;
  case 16:
    t=KEY_NSPIRE_DOC;
    break;
  case 17:
    t=KEY_NSPIRE_DEL;
    break;
  case 18:
    t=KEY_NSPIRE_eEXP;
    break;
  case 19:
    t=KEY_NSPIRE_EQU;
    break;
  case 20:
    t=KEY_NSPIRE_TENX;
    break;
  case 21:
    t=KEY_NSPIRE_I;
    break;
  case 22:
    t=KEY_NSPIRE_COMMA;
    break;
  case 23:
    t=KEY_NSPIRE_EXP;
    break;
  case 24:
    t=KEY_NSPIRE_TRIG;
    break;
  case 25:
    t=KEY_NSPIRE_C;
    break;
  case 26:
    t=KEY_NSPIRE_T;
    break;
  case 27:
    t=KEY_NSPIRE_PI;
    break;
  case 28:
    t=KEY_NSPIRE_S;
    break;
  case 29:
    t=KEY_NSPIRE_SQU;
    break;
  case 30:
    t=KEY_NSPIRE_7;
    break;
  case 31:
    t=KEY_NSPIRE_8;
    break;
  case 32:
    t=KEY_NSPIRE_9;
    break;
  case 33:
    t=KEY_NSPIRE_LP;
    break;
  case 34:
    t=KEY_NSPIRE_RP;
    break;
  case 36:
    t=KEY_NSPIRE_4;
    break;
  case 37:
    t=KEY_NSPIRE_5;
    break;
  case 38:
    t=KEY_NSPIRE_6;
    break;
  case 39:
    t=KEY_NSPIRE_MULTIPLY;
    break;
  case 40:
    t=KEY_NSPIRE_DIVIDE;
    break;
  case 42:
    t=KEY_NSPIRE_1;
    break;
  case 43:
    t=KEY_NSPIRE_2;
    break;
  case 44:
    t=KEY_NSPIRE_3;
    break;
  case 45:
    t=KEY_NSPIRE_PLUS;
    break;
  case 46:
    t=KEY_NSPIRE_MINUS;
    break;
  case 48:
    t=KEY_NSPIRE_0;
    break;
  case 49:
    t=KEY_NSPIRE_PERIOD;
    break;
  case 50:
    t=KEY_NSPIRE_EE;
    break;
  case 51:
    t=KEY_NSPIRE_NEGATIVE;
    break;
  case 52:
    t=KEY_NSPIRE_RET;
    break;
  }
  return isKeyPressed(t);
}


// ? see also ndless-sdk/thirdparty/nspire-io/arch-nspire/nspire.c nio_ascii_get
int getkey(int allow_suspend){
  sync_screen();
  if (shutdown_state)
    return KEY_SHUTDOWN;
  int lastkey=-1;
  unsigned NSPIRE_RTC_ADDR=0x90090000;
  static unsigned lastt=0;
  for (;;){
    unsigned t1= * (volatile unsigned *) NSPIRE_RTC_ADDR;
    if (lastt==0)
      lastt=t1;
    if (t1-lastt>10){
      display_time();
      sync_screen();
    }
    int autosuspend=(t1-lastt>=100);
    if (nspire_exam_mode!=2 &&
	is_cx2 && nspire_ctrl && on_key_pressed()){
      os_fill_rect(50,90,200,40,0x1234);
      nspire_draw_string(60,120,0,0xffff,Regular12,"Quit KhiCAS to shutdown",false);
      nspire_ctrl=false;
      statusline(1);
      continue;
    }
    if ( (nspire_exam_mode==2 || !is_cx2) &&
	allow_suspend && (autosuspend || (nspire_ctrl && on_key_pressed()))){
      nspire_ctrl=nspire_shift=false;
      while (!autosuspend && on_key_pressed())
	loopsleep(10);
      // somewhat OFF by setting LCD to 0
      unsigned NSPIRE_CONTRAST_ADDR=is_cx2?0x90130014:0x900f0020;
      unsigned oldval=*(volatile unsigned *)NSPIRE_CONTRAST_ADDR,oldval2;
      if (is_cx2){
	oldval2=*(volatile unsigned *) (NSPIRE_CONTRAST_ADDR+4);
	*(volatile unsigned *) (NSPIRE_CONTRAST_ADDR+4)=0xffff;
      }
      *(volatile unsigned *)NSPIRE_CONTRAST_ADDR=is_cx2?0xffff:0x100;
      static volatile uint32_t *lcd_controller = (volatile uint32_t*) 0xC0000000;
      lcd_controller[6] &= ~(0b1 << 11);
      loopsleep(20);
      lcd_controller[6] &= ~ 0b1;
      unsigned offtime=* (volatile unsigned *) NSPIRE_RTC_ADDR;
      for (int n=0;!on_key_pressed();++n){
	loopsleep(100);
	idle();
	if (!exam_mode && nspire_exam_mode!=2 && khicas_shutdown
	    // && n&0xff==0
	    ){
	  unsigned curtime=* (volatile unsigned *) NSPIRE_RTC_ADDR;
	  if (curtime-offtime>7200){
	    shutdown_state=1;
	    // after 2 hours, leave KhiCAS
	    // that way the OS will really shutdown the calc
	    lcd_controller[6] |= 0b1;
	    loopsleep(20);
	    lcd_controller[6]|= 0b1 << 11;
	    if (is_cx2)
	      *(volatile unsigned *)(NSPIRE_CONTRAST_ADDR+4)=oldval2;
	    *(volatile unsigned *)NSPIRE_CONTRAST_ADDR=oldval;
	    statuslinemsg("Press ON to disable KhiCAS auto shutdown");
	    //os_fill_rect(0,0,320,222,0xffff);
	    sync_screen();
	    int m=0,mmax=150;
	    for (;m<mmax;++m){
	      if (on_key_pressed()){
		break;
	      }
	      loopsleep(100);
	      idle();
	    }
	    if (m==mmax){
	      if (khicas_shutdown())
		return KEY_SHUTDOWN;
	    }
	    else {
	      shutdown_state=0;
	      break;
	    }
	  }
	}
      }
      if (nspire_exam_mode==2){
	os_fill_rect(20,30,280,150,0x1234);
	os_fill_rect(25,45,270,121,0xffff);
	nspire_draw_string(25,60,0,0xffff,Regular12,"Mode examen de KhiCAS, avec CAS.",false);
	nspire_draw_string(25,77,0,0xffff,Regular12,"Mode conforme à la règlementation",false);
	nspire_draw_string(25,94,0,0xffff,Regular12,"du bac en France (les fichiers non",false);
	nspire_draw_string(25,111,0,0xffff,Regular12,"autorisés ont été effacés et les",false);
	nspire_draw_string(25,128,0,0xffff,Regular12,"sauvegardes sont desactivées).",false);
	nspire_draw_string(25,150,0,0xffff,Regular12,"Quitter KhiCAS (ou appuyer sur reset)",false);
	nspire_draw_string(25,167,0,0xffff,Regular12,"relancera le clignotement des leds.",false);
      }
      lcd_controller[6] |= 0b1;
      loopsleep(20);
      lcd_controller[6]|= 0b1 << 11;
      if (is_cx2)
	*(volatile unsigned *)(NSPIRE_CONTRAST_ADDR+4)=oldval2;
      *(volatile unsigned *)NSPIRE_CONTRAST_ADDR=oldval;
      statusline(0);
      sync_screen();
      lastt=* (volatile unsigned *) NSPIRE_RTC_ADDR;
      continue;
    }
    if (!any_key_pressed()){
      if (nspireemu)
	ck_msleep(50); // 100?
      else // real calculator
	ck_msleep(1);
      continue;
    }
    lastt=t1;
    int cursor_state=0;
    int i=0;
    if (isKeyPressed(KEY_NSPIRE_SHIFT)){
      while (i==0 && isKeyPressed(KEY_NSPIRE_SHIFT)){
	if (isKeyPressed(KEY_NSPIRE_LEFT)|| isKeyPressed(KEY_NSPIRE_LEFTUP) || isKeyPressed(KEY_NSPIRE_DOWNLEFT))
	  i=KEY_SELECT_LEFT;
	if (isKeyPressed(KEY_NSPIRE_RIGHT)|| isKeyPressed(KEY_NSPIRE_UPRIGHT) || isKeyPressed(KEY_NSPIRE_RIGHTDOWN))
	  i=KEY_SELECT_RIGHT;
	if (isKeyPressed(KEY_NSPIRE_UP))
	  i=KEY_SELECT_UP;
	if (isKeyPressed(KEY_NSPIRE_DOWN))
	  i=KEY_SELECT_DOWN;
      }
      if (i!=0){
	nspire_select=true;
      }
      if (i==0){
	nspire_shift=!nspire_shift;
	statusline(0);
	sync_screen();
	i=-1;
      }
    }
    else {
      if (nspire_select){
	nspire_select=nspire_shift=false;
	statusline(0);
	sync_screen();
	continue;
      }
      i=ascii_get(&cursor_state);
    }
    if (i<0){
      wait_no_key_pressed();
      continue;
    }
    if (i==KEY_CTRL_N){
      nspireemu=!nspireemu;
      nspire_ctrl=nspire_shift=false;
      statusline(0);
      sync_screen();
      continue;
    }
    if ( (i>=KEY_CTRL_LEFT && i<=KEY_CTRL_RIGHT) ||
	 (i>=KEY_UP_CTRL && i<=KEY_RIGHT_CTRL) ||
	 (i>=KEY_SELECT_LEFT && i<=KEY_SELECT_RIGHT) ||
	 i==KEY_CTRL_DEL){
      int delay=(lastkey==i)?5:60,j;
      for (j=0;j<delay && any_key_pressed();++j){
	if (nspireemu)
	  ck_msleep(14);
	else
	  ck_msleep(1);
      }
      if (any_key_pressed())
	lastkey=i;
      else 
	lastkey=-1;
    }
    else {
      wait_no_key_pressed();
      lastkey=-1;
    }
    if (nspire_ctrl || nspire_shift){
      nspire_ctrl=nspire_shift=false;
      statusline(0);
      sync_screen();
    }
    return i;
  }
  // void send_key_event(struct s_ns_event* eventbuf, unsigned short keycode_asciicode, INT is_key_up, INT unknown): since r721. Simulate a key event
}

// void idle(void)
// void msleep(unsigned ms)
// cfg_register_fileext(const char *ext, const char *prgm): (since v3.1 r797) associate for Ndless the file extension ext (without leading '.') to the program name prgm. Does nothing if the extension is already registered.

void GetKey(int * key){
  *key=getkey(true);
}

int alphawasactive(int * key){
  if (*key==KEY_DOWN_CTRL){
    *key=KEY_CTRL_DOWN;
    return true;
  }
  if (*key==KEY_UP_CTRL){
    *key=KEY_CTRL_UP;
    return true;
  }
  if (*key==KEY_LEFT_CTRL){
    *key=KEY_CTRL_LEFT;
    return true;
  }
  if (*key==KEY_RIGHT_CTRL){
    *key=KEY_CTRL_RIGHT;
    return true;
  }
  return false;
}

int isalphaactive(){
  return false;//nspire_ctrl;
}

void lock_alpha(){
  //nspire_ctrl=true;
}

int GetSetupSetting(int k){
  if (k!=0x14) return -1;
  if (!isalphaactive()) return 0;
  return 4;
}

void reset_kbd(){
  nspire_ctrl=nspire_shift=false;
}

int on_key_enabled=true;

void enable_back_interrupt(){
  on_key_enabled=true;
}

void disable_back_interrupt(){
  on_key_enabled=false;
}
#else // NSPIRE_NEWLIB

void set_exam_mode(int i){
  exam_mode=i;
}
#endif // NSPIRE_NEWLIB

#if defined HPG1 || defined HPG2 || defined SDL // not used elsewhere (Numworks: no fb_screen)
// drawing strings without OS
#if defined SDL && !defined TARGET_ARM
#define VGL_PIX_H LCD_HEIGHT_PX // simulators: more rows when the virtual keyboard is hidden
#else
#define VGL_PIX_H VIR_LCD_PIX_H
#endif
#define COLOR_WHITE 0xffffff
#define COLOR_BLACK 0

extern fb_screen_t * fb_screen; 

static int console_x = 0;
static int console_y = 0;

void vGL_set_pixel(unsigned x,unsigned y,int c){
  //if (y==93) printf("glsetp:%d,%d,%d\n",x,y,c);
  if (x>=LCD_WIDTH_PX || y>=VGL_PIX_H)
    return;
  fb_screen[x + y * LCD_WIDTH_PX] = c;
}

void vGL_SetPoint(unsigned int x, unsigned int y, int c)
{
  if ((x >= LCD_WIDTH_PX)) {
    x = LCD_WIDTH_PX - 1;
  }
  if ((y >= VGL_PIX_H)) {
    y = VGL_PIX_H - 1;
  }
  vGL_set_pixel(x,y,c);
} 

int vGL_GetPoint(unsigned int x,unsigned int y)
{
  if ((x >= LCD_WIDTH_PX)) {
    x = LCD_WIDTH_PX - 1;
  }
  if ((y >= VGL_PIX_H)) {
    y = VGL_PIX_H - 1;
  }
  return fb_screen[x + y * LCD_WIDTH_PX];
}  
    
#ifdef HIRES_TEXT
// The text drawn sharper on the native window (sdl_scale 2 or 3): each glyph drawn by vGL_putChar
// is noted (its cell, char, font, colors, a hash of its pixels); sync_screen, after the stretch,
// draws again those still there (the same pixels) with the glyphs of k_hires.h, at the window's
// resolution. Everything else (and the text partly overwritten) stays as the enlarged pixels.
#include "k_hires.h"
typedef struct { short x,y; unsigned char ch,fs,used; unsigned fg,bg,hash; } hires_cell;
enum { HIRES_N=16384 }; // a hash table (position -> cell), linear probing
static hires_cell hires_tab[HIRES_N],hires_live[HIRES_N];
static int hires_count;
static unsigned hires_hash(int x0,int y0,int w,int h){
  unsigned k=2166136261u;
  for (int y=y0;y<y0+h;++y){
    const unsigned * p=fb_screen+y*LCD_WIDTH_PX+x0;
    for (int x=0;x<w;++x)
      k=(k^p[x])*16777619u;
  }
  return k;
}
static int hires_fi(int fs){ return fs==8?0:fs==12?1:fs==14?2:fs==16?3:-1; }
static const int hires_w[4]={5,6,7,8},hires_h[4]={8,12,14,16};
static void hires_put(const hires_cell * c){
  int i=(((unsigned)c->x*73856093u)^((unsigned)c->y*19349663u))&(HIRES_N-1);
  for (int n=0;n<HIRES_N;++n,i=(i+1)&(HIRES_N-1)){
    if (hires_tab[i].used && (hires_tab[i].x!=c->x || hires_tab[i].y!=c->y))
      continue;
    if (!hires_tab[i].used){
      if (hires_count>=HIRES_N*3/4) // full: forgotten (drawn enlarged until drawn again)
        return;
      ++hires_count;
    }
    hires_tab[i]=*c;
    hires_tab[i].used=1;
    return;
  }
}
static void hires_note(int x0,int y0,char ch,int fg,int bg,int fs){
  const int f=hires_fi(fs);
  if (!sdk_hires_text || (sdl_scale!=2 && sdl_scale!=3) || f<0 || ch<32 || ch>126 || !buffer || x0<0 || y0<0 || x0+hires_w[f]>LCD_WIDTH_PX || y0+hires_h[f]>buffer->h) // (the keyboard under the screen too)
    return;
  hires_cell c;
  c.x=x0; c.y=y0; c.ch=ch; c.fs=f; c.used=1; c.fg=fg; c.bg=bg;
  c.hash=hires_hash(x0,y0,hires_w[f],hires_h[f]);
  hires_put(&c);
}
// the glyph of char ch in font f at scale s: a coverage 0..15 per pixel (decoded once)
static const unsigned char * hires_glyph(int s,int f,int ch){
  static unsigned char * cache[2][4][95];
  unsigned char ** g=&cache[s-2][f][ch-32];
  if (!*g){
    static const char * const src[2][4]={{hires_2_5x8,hires_2_6x12,hires_2_7x14,hires_2_8x16},{hires_3_5x8,hires_3_6x12,hires_3_7x14,hires_3_8x16}};
    const int n=hires_w[f]*hires_h[f]*s*s;
    const char * p=src[s-2][f]+(ch-32)*n;
    *g=(unsigned char *)malloc(n);
    if (!*g)
      return 0;
    for (int i=0;i<n;++i)
      (*g)[i]=p[i]<='9'?p[i]-'0':p[i]-'a'+10;
  }
  return *g;
}
static unsigned hires_mix(unsigned fg,unsigned bg,int a){ // a: 0 (bg) .. 15 (fg)
  unsigned r=fg&0xff000000u; // (the alpha of the canvas's pixels)
  for (int k=0;k<24;k+=8){
    const int cf=(fg>>k)&0xff,cb=(bg>>k)&0xff;
    r|=(unsigned)((cb*(15-a)+cf*a+7)/15)<<k;
  }
  return r;
}
// after the stretch to the window: the glyphs still on the screen at the window's resolution;
// the others forgotten
static void hires_draw(void){
  const int s=sdl_scale;
  if (!sdk_hires_text || (s!=2 && s!=3) || !screen || !buffer || !fb_screen)
    return;
  int n=0;
  for (int i=0;i<HIRES_N;++i){
    const hires_cell * c=&hires_tab[i];
    if (c->used && c->y+hires_h[c->fs]<=buffer->h && c->x+hires_w[c->fs]<=LCD_WIDTH_PX && hires_hash(c->x,c->y,hires_w[c->fs],hires_h[c->fs])==c->hash)
      hires_live[n++]=*c;
  }
  memset(hires_tab,0,sizeof(hires_tab));
  hires_count=0;
  if (SDL_MUSTLOCK(screen))
    SDL_LockSurface(screen);
  const int pitch=screen->pitch/4;
  for (int k=0;k<n;++k){
    const hires_cell * c=&hires_live[k];
    hires_put(c);
    const int W=hires_w[c->fs]*s,H=hires_h[c->fs]*s;
    const unsigned char * g=hires_glyph(s,c->fs,c->ch);
    if (!g || (c->x+hires_w[c->fs])*s>screen->w || (c->y+hires_h[c->fs])*s>screen->h)
      continue;
    for (int y=0;y<H;++y){
      unsigned * p=(unsigned *)screen->pixels+(c->y*s+y)*pitch+c->x*s;
      for (int x=0;x<W;++x,++g){
        const int a=*g;
        p[x]=a==0?c->bg:a==15?c->fg:hires_mix(c->fg,c->bg,a);
      }
    }
  }
  if (SDL_MUSTLOCK(screen))
    SDL_UnlockSurface(screen);
}
#ifdef SDL2
static void sdl2_hires(void){
  hires_stretch();
  hires_draw();
}
#endif
#if defined SDL2 && !defined __EMSCRIPTEN__
static void hires_reset(void){
  memset(hires_tab,0,sizeof(hires_tab));
  memset(hires_live,0,sizeof(hires_live));
  hires_count=0;
}
#endif
#endif

void vGL_putChar(int x0, int y0, char ch, int fg, int bg, int fontSize) {
  int font_w;
  int font_h;
  const unsigned char *pCh;
  unsigned int x = 0, y = 0, i = 0, j = 0; 
 
  if ((ch < ' ') || (ch > '~' + 1)) {
    return;
  } 

  switch (fontSize) {
  case 8:
    font_w = 5;
    font_h = 8;
    pCh = VGA_Ascii_5x8 + (ch - ' ') * font_h;
    break;

  case 12:
    font_w = 6;
    font_h = 12;
    pCh = orp_Ascii_6x12 + (ch - ' ') * font_h;
    break;

  case 16:
    font_w = 8;
    font_h = 16;
    pCh = VGA_Ascii_8x16 + (ch - ' ') * font_h;
    break;

  case 14:
    font_w = 7;
    font_h = 14;
    pCh = VGA_Ascii_7x14 + (ch - ' ') * font_h;
    break;

  default:
    return;
  }

  while (y < font_h) {
    while (x < font_w) {
      if (((x0 + x) < LCD_WIDTH_PX) && ((y0 + y) < VGL_PIX_H))
	//fb_screen[(x0 + x) + LCD_WIDTH_PX * (y0 + y)] = ((*pCh << x) & 0x80U)?fg:bg;
	vGL_set_pixel(x0+x,y0+y, ((*pCh << x) & 0x80U)?fg:bg);
      x++;
    }
    x = 0;
    y++;
    pCh++;
  }
#ifdef HIRES_TEXT
  if (y0+font_h<=VGL_PIX_H) // (a char of the screen cut at its bottom: not drawn over the keyboard in high resolution)
    hires_note(x0,y0,ch,fg,bg,fontSize);
#endif
}

int vGL_putString(int x0, int y0, const char *s, int fg, int bg, int fontSize) {
  int font_w=8;
  int font_h=16;
  int len = strlen(s);
  int x = 0, y = 0;

  if (fontSize <= 16) {
    switch (fontSize) {
    case 8:
      font_w = 5;
      break;
    case 12:
      font_w = 6;
      break;
    case 14:
      font_w = 7;
      break;
    case 16:
      font_w = 8;
      break;
    default:
      font_w = 8;
      break;
    }
    font_h = fontSize;
    while (*s) {
      vGL_putChar((x0) + x, (y0) + y, *s, fg, bg, fontSize);
      s++;
      x += font_w;
      if (x > LCD_WIDTH_PX) {
	break; // or wrap next line?
	x = 0;
	y += font_h;
	if (y > VGL_PIX_H) {
	  break;
	}
      }
    }
    return x0+x;
  }
    
}


void vGL_clearArea(unsigned int x0, unsigned int y0, unsigned int x1, unsigned int y1) {
  if ((x0 >= LCD_WIDTH_PX)) {
    x0 = LCD_WIDTH_PX - 1;
  }
  if ((y0 >= VGL_PIX_H)) {
    y0 = VGL_PIX_H - 1;
  }
  if ((x1 >= LCD_WIDTH_PX)) {
    x1 = LCD_WIDTH_PX - 1;
  }
  if ((y1 >= VGL_PIX_H)) {
    y1 = VGL_PIX_H - 1;
  }

  printf("clra:%d,%d,%d,%d\n", x0, x1, y0, y1);
  for (int y = y0; y < y1; y++){
    for (int x = x0; x < x1; x++) {
      vGL_set_pixel(x,y,COLOR_WHITE); // fb_screen[x + y * LCD_WIDTH_PX] = COLOR_WHITE;
    }
  }    
    
}

void vGL_setArea(unsigned int x0, unsigned int y0, unsigned int x1, unsigned int y1, unsigned int color) 
{
  if ((x0 >= LCD_WIDTH_PX)) {
    x0 = LCD_WIDTH_PX - 1;
  }
  if ((y0 >= VGL_PIX_H)) {
    y0 = VGL_PIX_H - 1;
  }
  if ((x1 >= LCD_WIDTH_PX)) {
    x1 = LCD_WIDTH_PX - 1;
  }
  if ((y1 >= VGL_PIX_H)) {
    y1 = VGL_PIX_H - 1;
  }

  for (int y = y0; y < y1; y++)
    for (int x = x0; x < x1; x++) {
      {
	vGL_set_pixel(x,y,color); // fb_screen[x + y * LCD_WIDTH_PX] = color;
      }
    }

}

void vGL_ConsLocate(int x, int y)
{
  console_x = x;
  console_y = y;
}

void vGL_ConsOut(char *s, int rev)
{
  if (rev)
    vGL_putString(console_x * 6, console_y * 12, (char *)s, COLOR_WHITE, COLOR_BLACK, 12);
  else
    vGL_putString(console_x * 6, console_y * 12, (char *)s, COLOR_BLACK, COLOR_WHITE, 12);
}


extern int shell_fontw,shell_fonth;


// Created from bdf2c Version 3, (c) 2009, 2010 by Lutz Sammer
//	License AGPLv3: GNU Affero General Public License version 3
/// @{ defines to have human readable font files
#define ________ 0x00
#define _______X 0x01
#define ______X_ 0x02
#define ______XX 0x03
#define _____X__ 0x04
#define _____X_X 0x05
#define _____XX_ 0x06
#define _____XXX 0x07
#define ____X___ 0x08
#define ____X__X 0x09
#define ____X_X_ 0x0A
#define ____X_XX 0x0B
#define ____XX__ 0x0C
#define ____XX_X 0x0D
#define ____XXX_ 0x0E
#define ____XXXX 0x0F
#define ___X____ 0x10
#define ___X___X 0x11
#define ___X__X_ 0x12
#define ___X__XX 0x13
#define ___X_X__ 0x14
#define ___X_X_X 0x15
#define ___X_XX_ 0x16
#define ___X_XXX 0x17
#define ___XX___ 0x18
#define ___XX__X 0x19
#define ___XX_X_ 0x1A
#define ___XX_XX 0x1B
#define ___XXX__ 0x1C
#define ___XXX_X 0x1D
#define ___XXXX_ 0x1E
#define ___XXXXX 0x1F
#define __X_____ 0x20
#define __X____X 0x21
#define __X___X_ 0x22
#define __X___XX 0x23
#define __X__X__ 0x24
#define __X__X_X 0x25
#define __X__XX_ 0x26
#define __X__XXX 0x27
#define __X_X___ 0x28
#define __X_X__X 0x29
#define __X_X_X_ 0x2A
#define __X_X_XX 0x2B
#define __X_XX__ 0x2C
#define __X_XX_X 0x2D
#define __X_XXX_ 0x2E
#define __X_XXXX 0x2F
#define __XX____ 0x30
#define __XX___X 0x31
#define __XX__X_ 0x32
#define __XX__XX 0x33
#define __XX_X__ 0x34
#define __XX_X_X 0x35
#define __XX_XX_ 0x36
#define __XX_XXX 0x37
#define __XXX___ 0x38
#define __XXX__X 0x39
#define __XXX_X_ 0x3A
#define __XXX_XX 0x3B
#define __XXXX__ 0x3C
#define __XXXX_X 0x3D
#define __XXXXX_ 0x3E
#define __XXXXXX 0x3F
#define _X______ 0x40
#define _X_____X 0x41
#define _X____X_ 0x42
#define _X____XX 0x43
#define _X___X__ 0x44
#define _X___X_X 0x45
#define _X___XX_ 0x46
#define _X___XXX 0x47
#define _X__X___ 0x48
#define _X__X__X 0x49
#define _X__X_X_ 0x4A
#define _X__X_XX 0x4B
#define _X__XX__ 0x4C
#define _X__XX_X 0x4D
#define _X__XXX_ 0x4E
#define _X__XXXX 0x4F
#define _X_X____ 0x50
#define _X_X___X 0x51
#define _X_X__X_ 0x52
#define _X_X__XX 0x53
#define _X_X_X__ 0x54
#define _X_X_X_X 0x55
#define _X_X_XX_ 0x56
#define _X_X_XXX 0x57
#define _X_XX___ 0x58
#define _X_XX__X 0x59
#define _X_XX_X_ 0x5A
#define _X_XX_XX 0x5B
#define _X_XXX__ 0x5C
#define _X_XXX_X 0x5D
#define _X_XXXX_ 0x5E
#define _X_XXXXX 0x5F
#define _XX_____ 0x60
#define _XX____X 0x61
#define _XX___X_ 0x62
#define _XX___XX 0x63
#define _XX__X__ 0x64
#define _XX__X_X 0x65
#define _XX__XX_ 0x66
#define _XX__XXX 0x67
#define _XX_X___ 0x68
#define _XX_X__X 0x69
#define _XX_X_X_ 0x6A
#define _XX_X_XX 0x6B
#define _XX_XX__ 0x6C
#define _XX_XX_X 0x6D
#define _XX_XXX_ 0x6E
#define _XX_XXXX 0x6F
#define _XXX____ 0x70
#define _XXX___X 0x71
#define _XXX__X_ 0x72
#define _XXX__XX 0x73
#define _XXX_X__ 0x74
#define _XXX_X_X 0x75
#define _XXX_XX_ 0x76
#define _XXX_XXX 0x77
#define _XXXX___ 0x78
#define _XXXX__X 0x79
#define _XXXX_X_ 0x7A
#define _XXXX_XX 0x7B
#define _XXXXX__ 0x7C
#define _XXXXX_X 0x7D
#define _XXXXXX_ 0x7E
#define _XXXXXXX 0x7F
#define X_______ 0x80
#define X______X 0x81
#define X_____X_ 0x82
#define X_____XX 0x83
#define X____X__ 0x84
#define X____X_X 0x85
#define X____XX_ 0x86
#define X____XXX 0x87
#define X___X___ 0x88
#define X___X__X 0x89
#define X___X_X_ 0x8A
#define X___X_XX 0x8B
#define X___XX__ 0x8C
#define X___XX_X 0x8D
#define X___XXX_ 0x8E
#define X___XXXX 0x8F
#define X__X____ 0x90
#define X__X___X 0x91
#define X__X__X_ 0x92
#define X__X__XX 0x93
#define X__X_X__ 0x94
#define X__X_X_X 0x95
#define X__X_XX_ 0x96
#define X__X_XXX 0x97
#define X__XX___ 0x98
#define X__XX__X 0x99
#define X__XX_X_ 0x9A
#define X__XX_XX 0x9B
#define X__XXX__ 0x9C
#define X__XXX_X 0x9D
#define X__XXXX_ 0x9E
#define X__XXXXX 0x9F
#define X_X_____ 0xA0
#define X_X____X 0xA1
#define X_X___X_ 0xA2
#define X_X___XX 0xA3
#define X_X__X__ 0xA4
#define X_X__X_X 0xA5
#define X_X__XX_ 0xA6
#define X_X__XXX 0xA7
#define X_X_X___ 0xA8
#define X_X_X__X 0xA9
#define X_X_X_X_ 0xAA
#define X_X_X_XX 0xAB
#define X_X_XX__ 0xAC
#define X_X_XX_X 0xAD
#define X_X_XXX_ 0xAE
#define X_X_XXXX 0xAF
#define X_XX____ 0xB0
#define X_XX___X 0xB1
#define X_XX__X_ 0xB2
#define X_XX__XX 0xB3
#define X_XX_X__ 0xB4
#define X_XX_X_X 0xB5
#define X_XX_XX_ 0xB6
#define X_XX_XXX 0xB7
#define X_XXX___ 0xB8
#define X_XXX__X 0xB9
#define X_XXX_X_ 0xBA
#define X_XXX_XX 0xBB
#define X_XXXX__ 0xBC
#define X_XXXX_X 0xBD
#define X_XXXXX_ 0xBE
#define X_XXXXXX 0xBF
#define XX______ 0xC0
#define XX_____X 0xC1
#define XX____X_ 0xC2
#define XX____XX 0xC3
#define XX___X__ 0xC4
#define XX___X_X 0xC5
#define XX___XX_ 0xC6
#define XX___XXX 0xC7
#define XX__X___ 0xC8
#define XX__X__X 0xC9
#define XX__X_X_ 0xCA
#define XX__X_XX 0xCB
#define XX__XX__ 0xCC
#define XX__XX_X 0xCD
#define XX__XXX_ 0xCE
#define XX__XXXX 0xCF
#define XX_X____ 0xD0
#define XX_X___X 0xD1
#define XX_X__X_ 0xD2
#define XX_X__XX 0xD3
#define XX_X_X__ 0xD4
#define XX_X_X_X 0xD5
#define XX_X_XX_ 0xD6
#define XX_X_XXX 0xD7
#define XX_XX___ 0xD8
#define XX_XX__X 0xD9
#define XX_XX_X_ 0xDA
#define XX_XX_XX 0xDB
#define XX_XXX__ 0xDC
#define XX_XXX_X 0xDD
#define XX_XXXX_ 0xDE
#define XX_XXXXX 0xDF
#define XXX_____ 0xE0
#define XXX____X 0xE1
#define XXX___X_ 0xE2
#define XXX___XX 0xE3
#define XXX__X__ 0xE4
#define XXX__X_X 0xE5
#define XXX__XX_ 0xE6
#define XXX__XXX 0xE7
#define XXX_X___ 0xE8
#define XXX_X__X 0xE9
#define XXX_X_X_ 0xEA
#define XXX_X_XX 0xEB
#define XXX_XX__ 0xEC
#define XXX_XX_X 0xED
#define XXX_XXX_ 0xEE
#define XXX_XXXX 0xEF
#define XXXX____ 0xF0
#define XXXX___X 0xF1
#define XXXX__X_ 0xF2
#define XXXX__XX 0xF3
#define XXXX_X__ 0xF4
#define XXXX_X_X 0xF5
#define XXXX_XX_ 0xF6
#define XXXX_XXX 0xF7
#define XXXXX___ 0xF8
#define XXXXX__X 0xF9
#define XXXXX_X_ 0xFA
#define XXXXX_XX 0xFB
#define XXXXXX__ 0xFC
#define XXXXXX_X 0xFD
#define XXXXXXX_ 0xFE
#define XXXXXXXX 0xFF
/// @}


/// character bitmap for each encoding
const unsigned char VGA_Ascii_7x14[] =   {           // ASCII
  //  32 $20 'char32'
  //	width 7, bbx 0, bby 0, bbw 1, bbh 1
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  //  33 $21 'char33'
  //	width 7, bbx 2, bby 0, bbw 2, bbh 10
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  ________,
  ________,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  ________,
  //  34 $22 'char34'
  //	width 7, bbx 1, bby 6, bbw 5, bbh 4
  _XX_XX__,
  _XX_XX__,
  _XX_XX__,
  _XX_XX__,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  //  35 $23 'char35'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  _X__X___,
  _XX_X___,
  XXXXXX__,
  XXXXXX__,
  _X__X___,
  _X__X___,
  XXXXXX__,
  XXXXXX__,
  _X_XX___,
  _X__X___,
  ________,
  ________,
  ________,
  ________,
  //  36 $24 'char36'
  //	width 7, bbx 0, bby -1, bbw 6, bbh 12
  __XX____,
  __XX____,
  _XXXXX__,
  XX__XX__,
  XX______,
  _XXX____,
  __XXX___,
  ____XX__,
  XX__XX__,
  XXXXX___,
  __XX____,
  __XX____,
  ________,
  ________,
  //  37 $25 'char37'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XX__XX__,
  XX__XX__,
  ___XX___,
  ___XX___,
  __XX____,
  __XX____,
  _XX_____,
  _XX_____,
  XX__XX__,
  XX__XX__,
  ________,
  ________,
  ________,
  ________,
  //  38 $26 'char38'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  _XXX____,
  XX______,
  XX__X___,
  XX_XX___,
  _XXXXX__,
  XX_XX___,
  XX_XX___,
  XX_XX___,
  XX_XX___,
  _XX_XX__,
  ________,
  ________,
  ________,
  ________,
  //  39 $27 'char39'
  //	width 7, bbx 2, bby 6, bbw 2, bbh 4
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  //  40 $28 'char40'
  //	width 7, bbx 1, bby -1, bbw 4, bbh 12
  ___XX___,
  __XX____,
  __XX____,
  _XX_____,
  _XX_____,
  _XX_____,
  _XX_____,
  _XX_____,
  _XX_____,
  __XX____,
  __XX____,
  ___XX___,
  ________,
  ________,
  //  41 $29 'char41'
  //	width 7, bbx 1, bby -1, bbw 4, bbh 12
  _XX_____,
  __XX____,
  __XX____,
  ___XX___,
  ___XX___,
  ___XX___,
  ___XX___,
  ___XX___,
  ___XX___,
  __XX____,
  __XX____,
  _XX_____,
  ________,
  ________,
  //  42 $2a 'char42'
  //	width 7, bbx 0, bby 4, bbw 6, bbh 6
  ________,
  ________,
  ________,
  ________,
  __XX____,
  __XX____,
  XXXXXX__,
  __XX____,
  _XXXX___,
  _X__X___,
  ________,
  ________,
  ________,
  ________,
  //  43 $2b 'char43'
  //	width 7, bbx 0, bby 1, bbw 6, bbh 7
  ________,
  ________,
  ________,
  __XX____,
  __XX____,
  __XX____,
  XXXXXX__,
  __XX____,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  ________,
  //  44 $2c 'char44'
  //	width 7, bbx 1, bby -2, bbw 3, bbh 4
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  __XX____,
  __XX____,
  __XX____,
  _XX_____,
  ________,
  ________,
  //  45 $2d 'char45'
  //	width 7, bbx 0, bby 4, bbw 6, bbh 1
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  XXXXXX__,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  //  46 $2e 'char46'
  //	width 7, bbx 2, bby 0, bbw 2, bbh 2
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  ________,
  //  47 $2f 'char47'
  //	width 7, bbx 0, bby -1, bbw 6, bbh 12
  ____XX__,
  ____XX__,
  ___XX___,
  ___XX___,
  ___XX___,
  __XX____,
  __XX____,
  _XX_____,
  _XX_____,
  _XX_____,
  XX______,
  XX______,
  ________,
  ________,
  //  48 $30 'char48'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  _XXXX___,
  XX__XX__,
  XX__XX__,
  XX_XXX__,
  XX_XXX__,
  XXX_XX__,
  XXX_XX__,
  XX__XX__,
  XX__XX__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  //  49 $31 'char49'
  //	width 7, bbx 0, bby 0, bbw 4, bbh 10
  __XX____,
  _XXX____,
  XXXX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  ________,
  //  50 $32 'char50'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  _XXXX___,
  XX__XX__,
  XX__XX__,
  ____XX__,
  ___XX___,
  __XX____,
  _XX_____,
  XX______,
  XX______,
  XXXXXX__,
  ________,
  ________,
  ________,
  ________,
  //  51 $33 'char51'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  _XXXX___,
  XX__XX__,
  XX__XX__,
  ____XX__,
  __XXX___,
  ____XX__,
  ____XX__,
  XX__XX__,
  XX__XX__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  //  52 $34 'char52'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  ___XX___,
  __XXX___,
  __XXX___,
  _XXXX___,
  _X_XX___,
  XX_XX___,
  XX_XX___,
  XXXXXX__,
  ___XX___,
  ___XX___,
  ________,
  ________,
  ________,
  ________,
  //  53 $35 'char53'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XXXXXX__,
  XX______,
  XX______,
  XXXXX___,
  XX__XX__,
  ____XX__,
  ____XX__,
  XX__XX__,
  XX__XX__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  //  54 $36 'char54'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  __XX____,
  __XX____,
  _XX_____,
  _XX_____,
  XXXXX___,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  //  55 $37 'char55'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XXXXXX__,
  XX__XX__,
  XX__XX__,
  ___XX___,
  ___XX___,
  ___XX___,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  ________,
  //  56 $38 'char56'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  _XXXX___,
  XX__XX__,
  XX__XX__,
  _X_XX___,
  __XX____,
  _XX_X___,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  //  57 $39 'char57'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  _XXXX___,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  _XXXXX__,
  ___XX___,
  ___XX___,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  ________,
  //  58 $3a 'char58'
  //	width 7, bbx 2, bby 1, bbw 2, bbh 7
  ________,
  ________,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  ________,
  ________,
  //  59 $3b 'char59'
  //	width 7, bbx 1, bby -1, bbw 3, bbh 9
  ________,
  ________,
  ________,
  ________,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  __XX____,
  __XX____,
  __XX____,
  _XX_____,
  ________,
  //  60 $3c 'char60'
  //	width 7, bbx 0, bby 1, bbw 5, bbh 7
  ________,
  ________,
  ________,
  ___XX___,
  __XX____,
  _XX_____,
  XX______,
  _XX_____,
  __XX____,
  ___XX___,
  ________,
  ________,
  ________,
  ________,
  //  61 $3d 'char61'
  //	width 7, bbx 0, bby 2, bbw 6, bbh 5
  ________,
  ________,
  ________,
  XXXXXX__,
  ________,
  ________,
  ________,
  XXXXXX__,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  //  62 $3e 'char62'
  //	width 7, bbx 1, bby 1, bbw 5, bbh 7
  ________,
  ________,
  ________,
  _XX_____,
  __XX____,
  ___XX___,
  ____XX__,
  ___XX___,
  __XX____,
  _XX_____,
  ________,
  ________,
  ________,
  ________,
  //  63 $3f 'char63'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  _XXXX___,
  XX__XX__,
  XX__XX__,
  ____XX__,
  ___XX___,
  __XX____,
  ________,
  ________,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  ________,
  //  64 $40 'char64'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  __XXX___,
  _XX_XX__,
  XX___X__,
  XX_XXX__,
  XX_X_X__,
  XX_X_X__,
  XX_XXX__,
  XX__XX__,
  _XX_____,
  __XXX___,
  ________,
  ________,
  ________,
  ________,
  //  65 $41 'char65'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  __XX____,
  __XX____,
  _XXXX___,
  _X_XX___,
  _X__X___,
  XX__XX__,
  XXXXXX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  ________,
  ________,
  ________,
  ________,
  //  66 $42 'char66'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XXXX____,
  XX_XX___,
  XX_XX___,
  XX_XX___,
  XXXX____,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XXXXX___,
  ________,
  ________,
  ________,
  ________,
  //  67 $43 'char67'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  _XXXX___,
  XX__XX__,
  XX__XX__,
  XX______,
  XX______,
  XX______,
  XX______,
  XX__XX__,
  XX__XX__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  //  68 $44 'char68'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XXXX____,
  XX_XX___,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX_XX___,
  XXXX____,
  ________,
  ________,
  ________,
  ________,
  //  69 $45 'char69'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XXXXXX__,
  XX______,
  XX______,
  XX______,
  XXXXX___,
  XX______,
  XX______,
  XX______,
  XX______,
  XXXXXX__,
  ________,
  ________,
  ________,
  ________,
  //  70 $46 'char70'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XXXXXX__,
  XX______,
  XX______,
  XX______,
  XXXXX___,
  XX______,
  XX______,
  XX______,
  XX______,
  XX______,
  ________,
  ________,
  ________,
  ________,
  //  71 $47 'char71'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  _XXXX___,
  XX__XX__,
  XX__XX__,
  XX______,
  XX______,
  XX_XXX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  _XXX_X__,
  ________,
  ________,
  ________,
  ________,
  //  72 $48 'char72'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XXXXXX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  ________,
  ________,
  ________,
  ________,
  //  73 $49 'char73'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XXXXXX__,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  XXXXXX__,
  ________,
  ________,
  ________,
  ________,
  //  74 $4a 'char74'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  _XXXXX__,
  ____XX__,
  ____XX__,
  ____XX__,
  ____XX__,
  ____XX__,
  ____XX__,
  XX__XX__,
  XX__XX__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  //  75 $4b 'char75'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XX__XX__,
  XX__XX__,
  XX_XX___,
  XX_XX___,
  XXXX____,
  XX_XX___,
  XX_XX___,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  ________,
  ________,
  ________,
  ________,
  //  76 $4c 'char76'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XX______,
  XX______,
  XX______,
  XX______,
  XX______,
  XX______,
  XX______,
  XX______,
  XX______,
  XXXXXX__,
  ________,
  ________,
  ________,
  ________,
  //  77 $4d 'char77'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XX__XX__,
  XX__XX__,
  XXXXXX__,
  XXXXXX__,
  XX_X_X__,
  XX_X_X__,
  XX_X_X__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  ________,
  ________,
  ________,
  ________,
  //  78 $4e 'char78'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XX__XX__,
  XX__XX__,
  XXX_XX__,
  XXX_XX__,
  XXX_XX__,
  XX_XXX__,
  XX_XXX__,
  XX_XXX__,
  XX__XX__,
  XX__XX__,
  ________,
  ________,
  ________,
  ________,
  //  79 $4f 'char79'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  _XXXX___,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  //  80 $50 'char80'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XXXXX___,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XXXXX___,
  XX______,
  XX______,
  XX______,
  XX______,
  ________,
  ________,
  ________,
  ________,
  //  81 $51 'char81'
  //	width 7, bbx 0, bby -2, bbw 6, bbh 12
  _XXXX___,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX_XX___,
  _XXX____,
  ___XXX__,
  ____XX__,
  ________,
  ________,
  //  82 $52 'char82'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XXXXX___,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XXXXX___,
  XX_XX___,
  XX_XX___,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  ________,
  ________,
  ________,
  ________,
  //  83 $53 'char83'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  _XXXX___,
  XX__XX__,
  XX__XX__,
  XX______,
  _XX_____,
  ___XX___,
  ____XX__,
  XX__XX__,
  XX__XX__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  //  84 $54 'char84'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XXXXXX__,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  ________,
  //  85 $55 'char85'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  //  86 $56 'char86'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  _X__X___,
  _X__X___,
  _XXXX___,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  ________,
  //  87 $57 'char87'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX_X_X__,
  XX_X_X__,
  XX_X_X__,
  XX_X_X__,
  XX_X_X__,
  XXXXXX__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  //  88 $58 'char88'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XX__XX__,
  XX__XX__,
  _X__X___,
  _XXXX___,
  __XX____,
  __XX____,
  _XXXX___,
  _X__X___,
  XX__XX__,
  XX__XX__,
  ________,
  ________,
  ________,
  ________,
  //  89 $59 'char89'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  _X__X___,
  _XXXX___,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  ________,
  //  90 $5a 'char90'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XXXXXX__,
  ____XX__,
  ___XX___,
  ___XX___,
  __XX____,
  __XX____,
  _XX_____,
  _XX_____,
  XX______,
  XXXXXX__,
  ________,
  ________,
  ________,
  ________,
  //  91 $5b 'char91'
  //	width 7, bbx 1, bby -1, bbw 4, bbh 12
  _XXXX___,
  _XX_____,
  _XX_____,
  _XX_____,
  _XX_____,
  _XX_____,
  _XX_____,
  _XX_____,
  _XX_____,
  _XX_____,
  _XX_____,
  _XXXX___,
  ________,
  ________,
  //  92 $5c 'char92'
  //	width 7, bbx 0, bby -1, bbw 6, bbh 12
  XX______,
  XX______,
  _XX_____,
  _XX_____,
  _XX_____,
  __XX____,
  __XX____,
  ___XX___,
  ___XX___,
  ___XX___,
  ____XX__,
  ____XX__,
  ________,
  ________,
  //  93 $5d 'char93'
  //	width 7, bbx 1, bby -1, bbw 4, bbh 12
  _XXXX___,
  ___XX___,
  ___XX___,
  ___XX___,
  ___XX___,
  ___XX___,
  ___XX___,
  ___XX___,
  ___XX___,
  ___XX___,
  ___XX___,
  _XXXX___,
  ________,
  ________,
  //  94 $5e 'char94'
  //	width 7, bbx 0, bby 4, bbw 6, bbh 6
  __XX____,
  __XX____,
  _XXXX___,
  _XXXX___,
  XX__XX__,
  XX__XX__,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  //  95 $5f 'char95'
  //	width 7, bbx 0, bby -1, bbw 6, bbh 1
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  XXXXXX__,
  ________,
  ________,
  ________,
  ________,
  ________,
  //  96 $60 'char96'
  //	width 7, bbx 1, bby 6, bbw 4, bbh 4
  _XX_____,
  _XXX____,
  __XXX___,
  ___XX___,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  //  97 $61 'char97'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 7
  ________,
  ________,
  ________,
  _XXXX___,
  XX__XX__,
  ____XX__,
  _XXXXX__,
  XX__XX__,
  XX__XX__,
  _XXXXX__,
  ________,
  ________,
  ________,
  ________,
  //  98 $62 'char98'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XX______,
  XX______,
  XX______,
  XX_XX___,
  XXX_XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XXXXX___,
  ________,
  ________,
  ________,
  ________,
  //  99 $63 'char99'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 7
  ________,
  ________,
  ________,
  _XXXX___,
  XX__XX__,
  XX__XX__,
  XX______,
  XX______,
  XX__XX__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  // 100 $64 'char100'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  ____XX__,
  ____XX__,
  ____XX__,
  _XXXXX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX_XXX__,
  _XX_XX__,
  ________,
  ________,
  ________,
  ________,
  // 101 $65 'char101'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 7
  ________,
  ________,
  ________,
  _XXXX___,
  XX__XX__,
  XX__XX__,
  XXXXXX__,
  XX______,
  XX__XX__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  // 102 $66 'char102'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  ___XXX__,
  __XX____,
  __XX____,
  XXXXXX__,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  ________,
  // 103 $67 'char103'
  //	width 7, bbx 0, bby -2, bbw 6, bbh 9
  ________,
  ________,
  ________,
  _XXXXX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  _XXXX___,
  _XX_____,
  ___XXX__,
  XX__XX__,
  _XXXX___,
  ________,
  ________,
  // 104 $68 'char104'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XX______,
  XX______,
  XX______,
  XX_XX___,
  XXX_XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  ________,
  ________,
  ________,
  ________,
  // 105 $69 'char105'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  __XX____,
  __XX____,
  ________,
  _XXX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  XXXXXX__,
  ________,
  ________,
  ________,
  ________,
  // 106 $6a 'char106'
  //	width 7, bbx 0, bby -2, bbw 5, bbh 12
  ___XX___,
  ___XX___,
  ________,
  _XXXX___,
  ___XX___,
  ___XX___,
  ___XX___,
  ___XX___,
  ___XX___,
  ___XX___,
  XX_XX___,
  _XXX____,
  ________,
  ________,
  // 107 $6b 'char107'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  XX______,
  XX______,
  XX______,
  XX__XX__,
  XX_XX___,
  XXXX____,
  XXXX____,
  XX_XX___,
  XX__XX__,
  XX__XX__,
  ________,
  ________,
  ________,
  ________,
  // 108 $6c 'char108'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  _XXX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  XXXXXX__,
  ________,
  ________,
  ________,
  ________,
  // 109 $6d 'char109'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 7
  ________,
  ________,
  ________,
  XX_XX___,
  XXXXXX__,
  XX_X_X__,
  XX_X_X__,
  XX_X_X__,
  XX_X_X__,
  XX_X_X__,
  ________,
  ________,
  ________,
  ________,
  // 110 $6e 'char110'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 7
  ________,
  ________,
  ________,
  XX_XX___,
  XXX_XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  ________,
  ________,
  ________,
  ________,
  // 111 $6f 'char111'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 7
  ________,
  ________,
  ________,
  _XXXX___,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  // 112 $70 'char112'
  //	width 7, bbx 0, bby -2, bbw 6, bbh 9
  ________,
  ________,
  ________,
  ________,
  XX_XX___,
  XXX_XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XXXXX___,
  XX______,
  XX______,
  XX______,
  ________,
  // 113 $71 'char113'
  //	width 7, bbx 0, bby -2, bbw 6, bbh 9
  ________,
  ________,
  ________,
  ________,
  _XXXXX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX_XXX__,
  _XX_XX__,
  ____XX__,
  ____XX__,
  ____XX__,
  ________,
  // 114 $72 'char114'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 7
  ________,
  ________,
  ________,
  XX_XX___,
  XXX_XX__,
  XX__XX__,
  XX______,
  XX______,
  XX______,
  XX______,
  ________,
  ________,
  ________,
  ________,
  // 115 $73 'char115'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 7
  ________,
  ________,
  ________,
  _XXXX___,
  XX__XX__,
  XX______,
  _XXXX___,
  ____XX__,
  XX__XX__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  // 116 $74 'char116'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 10
  ___X____,
  __XX____,
  __XX____,
  XXXXXX__,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  ___XXX__,
  ________,
  ________,
  ________,
  ________,
  // 117 $75 'char117'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 7
  ________,
  ________,
  ________,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  XX_XXX__,
  _XX_XX__,
  ________,
  ________,
  ________,
  ________,
  // 118 $76 'char118'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 7
  ________,
  ________,
  ________,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  _X__X___,
  _XXXX___,
  __XX____,
  __XX____,
  ________,
  ________,
  ________,
  ________,
  // 119 $77 'char119'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 7
  ________,
  ________,
  ________,
  XX__XX__,
  XX__XX__,
  XX_X_X__,
  XX_X_X__,
  XX_X_X__,
  XX_X_X__,
  _XXXX___,
  ________,
  ________,
  ________,
  ________,
  // 120 $78 'char120'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 7
  ________,
  ________,
  ________,
  XX__XX__,
  XX__XX__,
  _XXXX___,
  __XX____,
  _XXXX___,
  XX__XX__,
  XX__XX__,
  ________,
  ________,
  ________,
  ________,
  // 121 $79 'char121'
  //	width 7, bbx 0, bby -2, bbw 6, bbh 9
  ________,
  ________,
  ________,
  XX__XX__,
  XX__XX__,
  XX__XX__,
  _X__X___,
  _XXXX___,
  __XX____,
  __XX____,
  _XX_____,
  _XX_____,
  ________,
  ________,
  // 122 $7a 'char122'
  //	width 7, bbx 0, bby 0, bbw 6, bbh 7
  ________,
  ________,
  ________,
  XXXXXX__,
  ____XX__,
  ___XX___,
  __XX____,
  _XX_____,
  XX______,
  XXXXXX__,
  ________,
  ________,
  ________,
  ________,
  // 123 $7b 'char123'
  //	width 7, bbx 0, bby -1, bbw 6, bbh 12
  ___XXX__,
  __XX____,
  __XX____,
  __XX____,
  ___X____,
  XXX_____,
  XXX_____,
  ___X____,
  __XX____,
  __XX____,
  __XX____,
  ___XXX__,
  ________,
  ________,
  // 124 $7c 'char124'
  //	width 7, bbx 2, bby -1, bbw 2, bbh 12
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  __XX____,
  ________,
  ________,
  // 125 $7d 'char125'
  //	width 7, bbx 0, bby -1, bbw 6, bbh 12
  XXX_____,
  __XX____,
  __XX____,
  __XX____,
  __X_____,
  ___XXX__,
  ___XXX__,
  __X_____,
  __XX____,
  __XX____,
  __XX____,
  XXX_____,
  ________,
  ________,
  // 126 $7e 'char126'
  //	width 7, bbx 0, bby 3, bbw 6, bbh 4
  _XX__X__,
  XXXX_X__,
  X_XXXX__,
  X__XX___,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  // 160 $a0 'char160'
  //	width 7, bbx 0, bby 0, bbw 1, bbh 1
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
  ________,
};

const unsigned char orp_Ascii_6x12[] =              // ASCII
{
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, //    32 ' '
	0x00,0x00,0x00,0x20,0x20,0x20,0x20,0x20,0x00,0x20,0x00,0x00, //    33 '!'
	0x00,0x00,0x50,0x50,0x50,0x00,0x00,0x00,0x00,0x00,0x00,0x00, //    34 '"'
	0x00,0x00,0x00,0x00,0x50,0xF8,0x50,0xF8,0x50,0x00,0x00,0x00, //    35 '#'
	0x00,0x00,0x00,0x20,0x78,0xA0,0x70,0x28,0xF0,0x20,0x00,0x00, //    36 '$'
	0x00,0x00,0x00,0x00,0x00,0x90,0x20,0x40,0x90,0x00,0x00,0x00, //    37 '%'
	0x00,0x00,0x00,0x40,0xA0,0xA0,0x40,0xA8,0x90,0x68,0x00,0x00, //    38 '&'
	0x00,0x00,0x20,0x20,0x20,0x00,0x00,0x00,0x00,0x00,0x00,0x00, //    39 '''
	0x00,0x00,0x10,0x20,0x40,0x40,0x40,0x40,0x40,0x20,0x10,0x00, //    40 '('
	0x00,0x00,0x40,0x20,0x10,0x10,0x10,0x10,0x10,0x20,0x40,0x00, //    41 ')'
	0x00,0x00,0x00,0x20,0xA8,0x70,0x70,0xA8,0x20,0x00,0x00,0x00, //    42 '*'
	0x00,0x00,0x00,0x00,0x20,0x20,0xF8,0x20,0x20,0x00,0x00,0x00, //    43 '+'
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x60,0x60,0xC0,0x00, //    44 ','
	0x00,0x00,0x00,0x00,0x00,0x00,0xF8,0x00,0x00,0x00,0x00,0x00, //    45 '-'
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x60,0x60,0x00,0x00, //    46 '.'
	0x00,0x00,0x00,0x08,0x08,0x10,0x20,0x40,0x80,0x80,0x00,0x00, //    47 '/'
	0x00,0x00,0x00,0x70,0x88,0x88,0xA8,0x88,0x88,0x70,0x00,0x00, //    48 '0'
	0x00,0x00,0x00,0x20,0x60,0xA0,0x20,0x20,0x20,0xF8,0x00,0x00, //    49 '1'
	0x00,0x00,0x00,0x70,0x88,0x08,0x10,0x20,0x40,0xF8,0x00,0x00, //    50 '2'
	0x00,0x00,0x00,0xF8,0x08,0x10,0x30,0x08,0x88,0x70,0x00,0x00, //    51 '3'
	0x00,0x00,0x00,0x10,0x30,0x50,0x90,0xF8,0x10,0x38,0x00,0x00, //    52 '4'
	0x00,0x00,0x00,0xF8,0x80,0xF0,0x08,0x08,0x88,0x70,0x00,0x00, //    53 '5'
	0x00,0x00,0x00,0x70,0x80,0xF0,0x88,0xA8,0x88,0x70,0x00,0x00, //    54 '6'
	0x00,0x00,0x00,0xF8,0x08,0x10,0x10,0x20,0x20,0x20,0x00,0x00, //    55 '7'
	0x00,0x00,0x00,0x70,0x88,0x88,0x70,0x88,0x88,0x70,0x00,0x00, //    56 '8'
	0x00,0x00,0x00,0x70,0x88,0xA8,0x88,0x78,0x08,0x70,0x00,0x00, //    57 '9'
	0x00,0x00,0x00,0x00,0x00,0x60,0x60,0x00,0x60,0x60,0x00,0x00, //    58 ':'
	0x00,0x00,0x00,0x00,0x00,0x60,0x60,0x00,0x60,0x60,0xC0,0x00, //    59 ';'
	0x00,0x00,0x00,0x00,0x10,0x20,0x40,0x20,0x10,0x00,0x00,0x00, //    60 '<'
	0x00,0x00,0x00,0x00,0x00,0xF8,0x00,0xF8,0x00,0x00,0x00,0x00, //    61 '='
	0x00,0x00,0x00,0x00,0x40,0x20,0x10,0x20,0x40,0x00,0x00,0x00, //    62 '>'
	0x00,0x00,0x00,0x70,0x88,0x08,0x10,0x20,0x00,0x20,0x00,0x00, //    63 '?'
	0x00,0x00,0x00,0x70,0x88,0xB8,0xA8,0xB8,0x80,0x70,0x00,0x00, //    64 '@'
	0x00,0x00,0x00,0x20,0x50,0x88,0x88,0xF8,0x88,0x88,0x00,0x00, //    65 'A'
	0x00,0x00,0x00,0xF0,0x88,0x88,0xF0,0x88,0x88,0xF0,0x00,0x00, //    66 'B'
	0x00,0x00,0x00,0x70,0x88,0x80,0x80,0x80,0x88,0x70,0x00,0x00, //    67 'C'
	0x00,0x00,0x00,0xF0,0x88,0x88,0x88,0x88,0x88,0xF0,0x00,0x00, //    68 'D'
	0x00,0x00,0x00,0xF8,0x80,0x80,0xF0,0x80,0x80,0xF8,0x00,0x00, //    69 'E'
	0x00,0x00,0x00,0xF8,0x80,0x80,0xF0,0x80,0x80,0x80,0x00,0x00, //    70 'F'
	0x00,0x00,0x00,0x70,0x88,0x80,0x98,0x88,0x88,0x70,0x00,0x00, //    71 'G'
	0x00,0x00,0x00,0x88,0x88,0x88,0xF8,0x88,0x88,0x88,0x00,0x00, //    72 'H'
	0x00,0x00,0x00,0xF8,0x20,0x20,0x20,0x20,0x20,0xF8,0x00,0x00, //    73 'I'
	0x00,0x00,0x00,0x08,0x08,0x08,0x08,0x08,0x88,0x70,0x00,0x00, //    74 'J'
	0x00,0x00,0x00,0x88,0x90,0xA0,0xC0,0xA0,0x90,0x88,0x00,0x00, //    75 'K'
	0x00,0x00,0x00,0x80,0x80,0x80,0x80,0x80,0x80,0xF8,0x00,0x00, //    76 'L'
	0x00,0x00,0x00,0x88,0xD8,0xA8,0xA8,0x88,0x88,0x88,0x00,0x00, //    77 'M'
	0x00,0x00,0x00,0x88,0xC8,0xA8,0x98,0x88,0x88,0x88,0x00,0x00, //    78 'N'
	0x00,0x00,0x00,0x70,0x88,0x88,0x88,0x88,0x88,0x70,0x00,0x00, //    79 'O'
	0x00,0x00,0x00,0xF0,0x88,0x88,0xF0,0x80,0x80,0x80,0x00,0x00, //    80 'P'
	0x00,0x00,0x00,0x70,0x88,0x88,0x88,0x88,0xA8,0x70,0x08,0x00, //    81 'Q'
	0x00,0x00,0x00,0xF0,0x88,0x88,0xF0,0x88,0x88,0x88,0x00,0x00, //    82 'R'
	0x00,0x00,0x00,0x70,0x88,0x80,0x70,0x08,0x88,0x70,0x00,0x00, //    83 'S'
	0x00,0x00,0x00,0xF8,0x20,0x20,0x20,0x20,0x20,0x20,0x00,0x00, //    84 'T'
	0x00,0x00,0x00,0x88,0x88,0x88,0x88,0x88,0x88,0x70,0x00,0x00, //    85 'U'
	0x00,0x00,0x00,0x88,0x88,0x88,0x88,0x50,0x50,0x20,0x00,0x00, //    86 'V'
	0x00,0x00,0x00,0x88,0x88,0x88,0x88,0xA8,0xA8,0xD8,0x00,0x00, //    87 'W'
	0x00,0x00,0x00,0x88,0x88,0x50,0x20,0x50,0x88,0x88,0x00,0x00, //    88 'X'
	0x00,0x00,0x00,0x88,0x88,0x88,0x70,0x20,0x20,0x20,0x00,0x00, //    89 'Y'
	0x00,0x00,0x00,0xF8,0x08,0x10,0x20,0x40,0x80,0xF8,0x00,0x00, //    90 'Z'
	0x00,0x00,0x70,0x40,0x40,0x40,0x40,0x40,0x40,0x40,0x70,0x00, //    91 '['
	0x00,0x00,0x00,0x80,0x80,0x40,0x20,0x10,0x08,0x08,0x00,0x00, //    92 '\'
	0x00,0x00,0x70,0x10,0x10,0x10,0x10,0x10,0x10,0x10,0x70,0x00, //    93 ']'
	0x00,0x00,0x20,0x50,0x88,0x00,0x00,0x00,0x00,0x00,0x00,0x00, //    94 '^'
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xF8, //    95 '_'
	0x00,0x00,0x40,0x20,0x10,0x00,0x00,0x00,0x00,0x00,0x00,0x00, //    96 '`'
	0x00,0x00,0x00,0x00,0x00,0x78,0x88,0x88,0x98,0x68,0x00,0x00, //    97 'a'
	0x00,0x00,0x00,0x80,0x80,0xF0,0x88,0x88,0x88,0xF0,0x00,0x00, //    98 'b'
	0x00,0x00,0x00,0x00,0x00,0x70,0x88,0x80,0x80,0x78,0x00,0x00, //    99 'c'
	0x00,0x00,0x00,0x08,0x08,0x78,0x88,0x88,0x88,0x78,0x00,0x00, //   100 'd'
	0x00,0x00,0x00,0x00,0x00,0x70,0x88,0xF8,0x80,0x78,0x00,0x00, //   101 'e'
	0x00,0x00,0x00,0x18,0x20,0x70,0x20,0x20,0x20,0x20,0x00,0x00, //   102 'f'
	0x00,0x00,0x00,0x00,0x00,0x78,0x88,0x88,0x88,0x78,0x88,0x70, //   103 'g'
	0x00,0x00,0x00,0x80,0x80,0xF0,0x88,0x88,0x88,0x88,0x00,0x00, //   104 'h'
	0x00,0x00,0x00,0x20,0x00,0x60,0x20,0x20,0x20,0x30,0x00,0x00, //   105 'i'
	0x00,0x00,0x00,0x20,0x00,0x60,0x20,0x20,0x20,0x20,0x20,0xC0, //   106 'j'
	0x00,0x00,0x00,0x80,0x80,0x88,0x90,0xA0,0xD0,0x88,0x00,0x00, //   107 'k'
	0x00,0x00,0x00,0x60,0x20,0x20,0x20,0x20,0x20,0x30,0x00,0x00, //   108 'l'
	0x00,0x00,0x00,0x00,0x00,0xF0,0xA8,0xA8,0xA8,0xA8,0x00,0x00, //   109 'm'
	0x00,0x00,0x00,0x00,0x00,0xB0,0xC8,0x88,0x88,0x88,0x00,0x00, //   110 'n'
	0x00,0x00,0x00,0x00,0x00,0x70,0x88,0x88,0x88,0x70,0x00,0x00, //   111 'o'
	0x00,0x00,0x00,0x00,0x00,0xF0,0x88,0x88,0x88,0xF0,0x80,0x80, //   112 'p'
	0x00,0x00,0x00,0x00,0x00,0x78,0x88,0x88,0x88,0x78,0x08,0x08, //   113 'q'
	0x00,0x00,0x00,0x00,0x00,0xB0,0xC8,0x80,0x80,0x80,0x00,0x00, //   114 'r'
	0x00,0x00,0x00,0x00,0x00,0x78,0x80,0x70,0x08,0xF0,0x00,0x00, //   115 's'
	0x00,0x00,0x00,0x20,0x20,0x70,0x20,0x20,0x20,0x18,0x00,0x00, //   116 't'
	0x00,0x00,0x00,0x00,0x00,0x88,0x88,0x88,0x98,0x68,0x00,0x00, //   117 'u'
	0x00,0x00,0x00,0x00,0x00,0x88,0x88,0x50,0x50,0x20,0x00,0x00, //   118 'v'
	0x00,0x00,0x00,0x00,0x00,0xA8,0xA8,0xA8,0xA8,0x50,0x00,0x00, //   119 'w'
	0x00,0x00,0x00,0x00,0x00,0x88,0x50,0x20,0x50,0x88,0x00,0x00, //   120 'x'
	0x00,0x00,0x00,0x00,0x00,0x88,0x88,0x88,0x88,0x78,0x88,0x70, //   121 'y'
	0x00,0x00,0x00,0x00,0x00,0xF8,0x10,0x20,0x40,0xF8,0x00,0x00, //   122 'z'
	0x00,0x00,0x10,0x20,0x20,0x20,0xC0,0x20,0x20,0x20,0x10,0x00, //   123 '{'
	0x00,0x00,0x20,0x20,0x20,0x20,0x20,0x20,0x20,0x20,0x20,0x00, //   124 '|'
	0x00,0x00,0x40,0x20,0x20,0x20,0x18,0x20,0x20,0x20,0x40,0x00, //   125 '}'
	0x00,0x00,0x00,0x00,0x00,0x48,0xA8,0x90,0x00,0x00,0x00,0x00, //   126 '~'
};

const unsigned char VGA_Ascii_5x8[] =              // ASCII
{
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, // - -

	0x20,0x20,0x20,0x20,0x20,0x00,0x20,0x00, // -!-

	0x50,0x50,0x50,0x00,0x00,0x00,0x00,0x00, // -"-

	0x50,0x50,0xF8,0x50,0xF8,0x50,0x50,0x00, // -#-

	0x20,0x78,0xC0,0x70,0x28,0xF0,0x20,0x00, // -$-

	0xC0,0xC8,0x10,0x20,0x40,0x98,0x18,0x00, // -%-

	0x40,0xA0,0xA0,0x40,0xA8,0x90,0x68,0x00, // -&-

	0x30,0x20,0x40,0x00,0x00,0x00,0x00,0x00, // -'-

	0x10,0x20,0x40,0x40,0x40,0x20,0x10,0x00, // -(-

	0x40,0x20,0x10,0x10,0x10,0x20,0x40,0x00, // -)-

	0x20,0xA8,0x70,0x20,0x70,0xA8,0x20,0x00, // -*-

	0x20,0x20,0x20,0xF8,0x20,0x20,0x20,0x00, // -+-

	0x00,0x00,0x00,0x00,0x60,0x40,0x80,0x00, // -,-

	0x00,0x00,0x00,0xF8,0x00,0x00,0x00,0x00, // ---

	0x00,0x00,0x00,0x00,0x00,0x60,0x60,0x00, // -.-

	0x00,0x08,0x10,0x20,0x40,0x80,0x00,0x00, // -/-

	0x70,0x88,0x98,0xA8,0xC8,0x88,0x70,0x00, // -0-

	0x20,0x60,0x20,0x20,0x20,0x20,0x70,0x00, // -1-

	0x70,0x88,0x08,0x30,0x40,0x80,0xF8,0x00, // -2-

	0xF8,0x08,0x10,0x30,0x08,0x88,0x70,0x00, // -3-

	0x10,0x30,0x50,0x90,0xF8,0x10,0x10,0x00, // -4-

	0xF8,0x80,0xF0,0x08,0x08,0x88,0x70,0x00, // -5-

	0x38,0x40,0x80,0xF0,0x88,0x88,0x70,0x00, // -6-

	0xF8,0x08,0x10,0x20,0x40,0x40,0x40,0x00, // -7-

	0x70,0x88,0x88,0x70,0x88,0x88,0x70,0x00, // -8-

	0x70,0x88,0x88,0x78,0x08,0x10,0xE0,0x00, // -9-

	0x00,0x60,0x60,0x00,0x60,0x60,0x00,0x00, // -:-

	0x00,0x60,0x60,0x00,0x60,0x60,0x80,0x00, // -;-

	0x10,0x20,0x40,0x80,0x40,0x20,0x10,0x00, // -<-

	0x00,0x00,0xF8,0x00,0xF8,0x00,0x00,0x00, // -=-

	0x40,0x20,0x10,0x08,0x10,0x20,0x40,0x00, // ->-

	0x70,0x88,0x10,0x20,0x20,0x00,0x20,0x00, // -?-

	0x70,0x88,0xB8,0xA8,0xB8,0x80,0x78,0x00, // -@-

	0x20,0x50,0x88,0x88,0xF8,0x88,0x88,0x00, // -A-

	0xF0,0x88,0x88,0xF0,0x88,0x88,0xF0,0x00, // -B-

	0x70,0x88,0x80,0x80,0x80,0x88,0x70,0x00, // -C-

	0xF0,0x88,0x88,0x88,0x88,0x88,0xF0,0x00, // -D-

	0xF8,0x80,0x80,0xF0,0x80,0x80,0xF8,0x00, // -E-

	0xF8,0x80,0x80,0xF0,0x80,0x80,0x80,0x00, // -F-

	0x70,0x88,0x80,0x80,0xB8,0x88,0x78,0x00, // -G-

	0x88,0x88,0x88,0xF8,0x88,0x88,0x88,0x00, // -H-

	0x70,0x20,0x20,0x20,0x20,0x20,0x70,0x00, // -I-

	0x38,0x10,0x10,0x10,0x10,0x90,0x60,0x00, // -J-

	0x88,0x90,0xA0,0xC0,0xA0,0x90,0x88,0x00, // -K-

	0x80,0x80,0x80,0x80,0x80,0x80,0xF8,0x00, // -L-

	0x88,0xD8,0xA8,0xA8,0x88,0x88,0x88,0x00, // -M-

	0x88,0x88,0xC8,0xA8,0x98,0x88,0x88,0x00, // -N-

	0x70,0x88,0x88,0x88,0x88,0x88,0x70,0x00, // -O-

	0xF0,0x88,0x88,0xF0,0x80,0x80,0x80,0x00, // -P-

	0x70,0x88,0x88,0x88,0xA8,0x90,0x68,0x00, // -Q-

	0xF0,0x88,0x88,0xF0,0xA0,0x90,0x88,0x00, // -R-

	0x70,0x88,0x80,0x70,0x08,0x88,0x70,0x00, // -S-

	0xF8,0x20,0x20,0x20,0x20,0x20,0x20,0x00, // -T-

	0x88,0x88,0x88,0x88,0x88,0x88,0x70,0x00, // -U-

	0x88,0x88,0x88,0x88,0x88,0x50,0x20,0x00, // -V-

	0x88,0x88,0x88,0xA8,0xA8,0xD8,0x88,0x00, // -W-

	0x88,0x88,0x50,0x20,0x50,0x88,0x88,0x00, // -X-

	0x88,0x88,0x50,0x20,0x20,0x20,0x20,0x00, // -Y-

	0xF8,0x08,0x10,0x20,0x40,0x80,0xF8,0x00, // -Z-

	0xF0,0xC0,0xC0,0xC0,0xC0,0xC0,0xF0,0x00, // -[-

	0x00,0x80,0x40,0x20,0x10,0x08,0x00,0x00, // -\-

	0x78,0x18,0x18,0x18,0x18,0x18,0x78,0x00, // -]-

	0x20,0x70,0xA8,0x20,0x20,0x20,0x20,0x00, // -^-

	0x00,0x20,0x40,0xF8,0x40,0x20,0x00,0x00, // -_-

	0x20,0x10,0x08,0x00,0x00,0x00,0x00,0x00, // -`-

	0x00,0x00,0xE0,0x10,0x70,0x90,0x68,0x00, // -a-

	0x80,0x80,0xB0,0xC8,0x88,0xC8,0xB0,0x00, // -b-

	0x00,0x00,0x70,0x88,0x80,0x80,0x70,0x00, // -c-

	0x08,0x08,0x68,0x98,0x88,0x98,0x68,0x00, // -d-

	0x00,0x00,0x70,0x88,0xF0,0x80,0x70,0x00, // -e-

	0x30,0x48,0x40,0xF0,0x40,0x40,0x40,0x00, // -f-

	0x00,0x00,0x70,0x88,0x88,0x78,0x08,0xF0, // -g-

	0x80,0x80,0xB0,0xC8,0x88,0x88,0x88,0x00, // -h-

	0x20,0x00,0x00,0x20,0x20,0x20,0x20,0x00, // -i-

	0x10,0x00,0x00,0x30,0x10,0x10,0x10,0x60, // -j-

	0x80,0x80,0x90,0xA0,0xC0,0xA0,0x98,0x00, // -k-

	0x60,0x20,0x20,0x20,0x20,0x20,0x70,0x00, // -l-

	0x00,0x00,0x50,0xA8,0xA8,0xA8,0xA8,0x00, // -m-

	0x00,0x00,0xB0,0x48,0x48,0x48,0x48,0x00, // -n-

	0x00,0x00,0x70,0x88,0x88,0x88,0x70,0x00, // -o-

	0x00,0x00,0xF0,0x88,0x88,0xF0,0x80,0x80, // -p-

	0x00,0x00,0x78,0x88,0x88,0x78,0x08,0x08, // -q-

	0x00,0x00,0xB0,0x48,0x40,0x40,0x40,0x00, // -r-

	0x00,0x00,0x78,0x80,0x70,0x08,0xF0,0x00, // -s-

	0x40,0x40,0xF8,0x40,0x40,0x48,0x30,0x00, // -t-

	0x00,0x00,0x90,0x90,0x90,0x90,0x68,0x00, // -u-

	0x00,0x00,0x88,0x88,0x88,0x50,0x20,0x00, // -v-

	0x00,0x00,0xA8,0xA8,0xA8,0xA8,0x50,0x00, // -w-

	0x00,0x00,0x88,0x50,0x20,0x50,0x88,0x00, // -x-

	0x00,0x00,0x88,0x88,0x98,0x68,0x08,0xF0, // -y-

	0x00,0x00,0xF8,0x10,0x20,0x40,0xF8,0x00, // -z-

	0x20,0x40,0x40,0x80,0x40,0x40,0x20,0x00, // -{-

	0x20,0x20,0x20,0x00,0x20,0x20,0x20,0x00, // -|-

	0x20,0x10,0x10,0x08,0x10,0x10,0x20,0x00, // -}-

	0x00,0x00,0x40,0xA8,0x10,0x00,0x00,0x00, // -~-

	0xA8,0x50,0xA8,0x50,0xA8,0x50,0xA8,0x00, // --
};

 
const unsigned char VGA_Ascii_6x12[] =              // ASCII
{
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,  // - -
	0x00,0x00,0x00,0x00,

	0x00,0x10,0x10,0x10,0x10,0x10,0x00,0x00,  // -!-
	0x10,0x00,0x00,0x00,

	0x00,0x6C,0x48,0x48,0x00,0x00,0x00,0x00,  // -"-
	0x00,0x00,0x00,0x00,

	0x00,0x14,0x14,0x28,0x7C,0x28,0x7C,0x28,  // -#-
	0x50,0x50,0x00,0x00,

	0x00,0x10,0x38,0x40,0x40,0x38,0x48,0x70,  // -$-
	0x10,0x10,0x00,0x00,

	0x00,0x20,0x50,0x20,0x0C,0x70,0x08,0x14,  // -%-
	0x08,0x00,0x00,0x00,

	0x00,0x00,0x00,0x18,0x20,0x20,0x54,0x48,  // -&-
	0x34,0x00,0x00,0x00,

	0x00,0x10,0x10,0x10,0x10,0x00,0x00,0x00,  // -'-
	0x00,0x00,0x00,0x00,

	0x00,0x08,0x08,0x10,0x10,0x10,0x10,0x10,  // -(-
	0x10,0x08,0x08,0x00,

	0x00,0x20,0x20,0x10,0x10,0x10,0x10,0x10,  // -)-
	0x10,0x20,0x20,0x00,

	0x00,0x10,0x7C,0x10,0x28,0x28,0x00,0x00,  // -*-
	0x00,0x00,0x00,0x00,

	0x00,0x00,0x10,0x10,0x10,0xFC,0x10,0x10,  // -+-
	0x10,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,  // -,-
	0x10,0x30,0x20,0x00,

	0x00,0x00,0x00,0x00,0x00,0x7C,0x00,0x00,  // ---
	0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x30,  // -.-
	0x30,0x00,0x00,0x00,

	0x00,0x04,0x04,0x08,0x08,0x10,0x10,0x20,  // -/-
	0x20,0x40,0x00,0x00,

	0x00,0x38,0x44,0x44,0x44,0x44,0x44,0x44,  // -0-
	0x38,0x00,0x00,0x00,

	0x00,0x30,0x10,0x10,0x10,0x10,0x10,0x10,  // -1-
	0x7C,0x00,0x00,0x00,

	0x00,0x38,0x44,0x04,0x08,0x10,0x20,0x44,  // -2-
	0x7C,0x00,0x00,0x00,

	0x00,0x38,0x44,0x04,0x18,0x04,0x04,0x44,  // -3-
	0x38,0x00,0x00,0x00,

	0x00,0x0C,0x14,0x14,0x24,0x44,0x7C,0x04,  // -4-
	0x0C,0x00,0x00,0x00,

	0x00,0x3C,0x20,0x20,0x38,0x04,0x04,0x44,  // -5-
	0x38,0x00,0x00,0x00,

	0x00,0x1C,0x20,0x40,0x78,0x44,0x44,0x44,  // -6-
	0x38,0x00,0x00,0x00,

	0x00,0x7C,0x44,0x04,0x08,0x08,0x08,0x10,  // -7-
	0x10,0x00,0x00,0x00,

	0x00,0x38,0x44,0x44,0x38,0x44,0x44,0x44,  // -8-
	0x38,0x00,0x00,0x00,

	0x00,0x38,0x44,0x44,0x44,0x3C,0x04,0x08,  // -9-
	0x70,0x00,0x00,0x00,

	0x00,0x00,0x00,0x30,0x30,0x00,0x00,0x30,  // -:-
	0x30,0x00,0x00,0x00,

	0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x18,  // -;-
	0x30,0x20,0x00,0x00,

	0x00,0x00,0x0C,0x10,0x60,0x80,0x60,0x10,  // -<-
	0x0C,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x7C,0x00,0x7C,0x00,  // -=-
	0x00,0x00,0x00,0x00,

	0x00,0x00,0xC0,0x20,0x18,0x04,0x18,0x20,  // ->-
	0xC0,0x00,0x00,0x00,

	0x00,0x00,0x18,0x24,0x04,0x08,0x10,0x00,  // -?-
	0x30,0x00,0x00,0x00,

	0x38,0x44,0x44,0x4C,0x54,0x54,0x4C,0x40,  // -@-
	0x44,0x38,0x00,0x00,

	0x00,0x30,0x10,0x28,0x28,0x28,0x7C,0x44,  // -A-
	0xEC,0x00,0x00,0x00,

	0x00,0xF8,0x44,0x44,0x78,0x44,0x44,0x44,  // -B-
	0xF8,0x00,0x00,0x00,

	0x00,0x3C,0x44,0x40,0x40,0x40,0x40,0x44,  // -C-
	0x38,0x00,0x00,0x00,

	0x00,0xF0,0x48,0x44,0x44,0x44,0x44,0x48,  // -D-
	0xF0,0x00,0x00,0x00,

	0x00,0xFC,0x44,0x50,0x70,0x50,0x40,0x44,  // -E-
	0xFC,0x00,0x00,0x00,

	0x00,0x7C,0x20,0x28,0x38,0x28,0x20,0x20,  // -F-
	0x70,0x00,0x00,0x00,

	0x00,0x3C,0x44,0x40,0x40,0x4C,0x44,0x44,  // -G-
	0x38,0x00,0x00,0x00,

	0x00,0xEC,0x44,0x44,0x7C,0x44,0x44,0x44,  // -H-
	0xEC,0x00,0x00,0x00,

	0x00,0x7C,0x10,0x10,0x10,0x10,0x10,0x10,  // -I-
	0x7C,0x00,0x00,0x00,

	0x00,0x3C,0x08,0x08,0x08,0x48,0x48,0x48,  // -J-
	0x30,0x00,0x00,0x00,

	0x00,0xEC,0x44,0x48,0x50,0x70,0x48,0x44,  // -K-
	0xE4,0x00,0x00,0x00,

	0x00,0x70,0x20,0x20,0x20,0x20,0x24,0x24,  // -L-
	0x7C,0x00,0x00,0x00,

	0x00,0xEC,0x6C,0x6C,0x54,0x54,0x44,0x44,  // -M-
	0xEC,0x00,0x00,0x00,

	0x00,0xEC,0x64,0x64,0x54,0x54,0x54,0x4C,  // -N-
	0xEC,0x00,0x00,0x00,

	0x00,0x38,0x44,0x44,0x44,0x44,0x44,0x44,  // -O-
	0x38,0x00,0x00,0x00,

	0x00,0x78,0x24,0x24,0x24,0x38,0x20,0x20,  // -P-
	0x70,0x00,0x00,0x00,

	0x00,0x38,0x44,0x44,0x44,0x44,0x44,0x44,  // -Q-
	0x38,0x1C,0x00,0x00,

	0x00,0xF8,0x44,0x44,0x44,0x78,0x48,0x44,  // -R-
	0xE0,0x00,0x00,0x00,

	0x00,0x34,0x4C,0x40,0x38,0x04,0x04,0x64,  // -S-
	0x58,0x00,0x00,0x00,

	0x00,0xFC,0x90,0x10,0x10,0x10,0x10,0x10,  // -T-
	0x38,0x00,0x00,0x00,

	0x00,0xEC,0x44,0x44,0x44,0x44,0x44,0x44,  // -U-
	0x38,0x00,0x00,0x00,

	0x00,0xEC,0x44,0x44,0x28,0x28,0x28,0x10,  // -V-
	0x10,0x00,0x00,0x00,

	0x00,0xEC,0x44,0x44,0x54,0x54,0x54,0x54,  // -W-
	0x28,0x00,0x00,0x00,

	0x00,0xC4,0x44,0x28,0x10,0x10,0x28,0x44,  // -X-
	0xC4,0x00,0x00,0x00,

	0x00,0xEC,0x44,0x28,0x28,0x10,0x10,0x10,  // -Y-
	0x38,0x00,0x00,0x00,

	0x00,0x7C,0x44,0x08,0x10,0x10,0x20,0x44,  // -Z-
	0x7C,0x00,0x00,0x00,

	0x00,0x38,0x20,0x20,0x20,0x20,0x20,0x20,  // -[-
	0x20,0x20,0x38,0x00,

	0x00,0x40,0x20,0x20,0x20,0x10,0x10,0x08,  // -\-
	0x08,0x08,0x00,0x00,

	0x00,0x38,0x08,0x08,0x08,0x08,0x08,0x08,  // -]-
	0x08,0x08,0x38,0x00,

	0x00,0x10,0x10,0x28,0x44,0x00,0x00,0x00,  // -^-
	0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,  // -_-
	0x00,0x00,0x00,0xFC,

	0x00,0x10,0x08,0x00,0x00,0x00,0x00,0x00,  // -`-
	0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x38,0x44,0x3C,0x44,0x44,  // -a-
	0x3C,0x00,0x00,0x00,

	0x00,0xC0,0x40,0x58,0x64,0x44,0x44,0x44,  // -b-
	0xF8,0x00,0x00,0x00,

	0x00,0x00,0x00,0x3C,0x44,0x40,0x40,0x44,  // -c-
	0x38,0x00,0x00,0x00,

	0x00,0x0C,0x04,0x34,0x4C,0x44,0x44,0x44,  // -d-
	0x3C,0x00,0x00,0x00,

	0x00,0x00,0x00,0x38,0x44,0x7C,0x40,0x40,  // -e-
	0x3C,0x00,0x00,0x00,

	0x00,0x1C,0x20,0x7C,0x20,0x20,0x20,0x20,  // -f-
	0x7C,0x00,0x00,0x00,

	0x00,0x00,0x00,0x34,0x4C,0x44,0x44,0x44,  // -g-
	0x3C,0x04,0x38,0x00,

	0x00,0xC0,0x40,0x58,0x64,0x44,0x44,0x44,  // -h-
	0xEC,0x00,0x00,0x00,

	0x00,0x10,0x00,0x70,0x10,0x10,0x10,0x10,  // -i-
	0x7C,0x00,0x00,0x00,

	0x00,0x10,0x00,0x78,0x08,0x08,0x08,0x08,  // -j-
	0x08,0x08,0x70,0x00,

	0x00,0xC0,0x40,0x5C,0x48,0x70,0x50,0x48,  // -k-
	0xDC,0x00,0x00,0x00,

	0x00,0x30,0x10,0x10,0x10,0x10,0x10,0x10,  // -l-
	0x7C,0x00,0x00,0x00,

	0x00,0x00,0x00,0xE8,0x54,0x54,0x54,0x54,  // -m-
	0xFC,0x00,0x00,0x00,

	0x00,0x00,0x00,0xD8,0x64,0x44,0x44,0x44,  // -n-
	0xEC,0x00,0x00,0x00,

	0x00,0x00,0x00,0x38,0x44,0x44,0x44,0x44,  // -o-
	0x38,0x00,0x00,0x00,

	0x00,0x00,0x00,0xD8,0x64,0x44,0x44,0x44,  // -p-
	0x78,0x40,0xE0,0x00,

	0x00,0x00,0x00,0x34,0x4C,0x44,0x44,0x44,  // -q-
	0x3C,0x04,0x0C,0x00,

	0x00,0x00,0x00,0x6C,0x30,0x20,0x20,0x20,  // -r-
	0x7C,0x00,0x00,0x00,

	0x00,0x00,0x00,0x3C,0x44,0x38,0x04,0x44,  // -s-
	0x78,0x00,0x00,0x00,

	0x00,0x00,0x20,0x7C,0x20,0x20,0x20,0x20,  // -t-
	0x1C,0x00,0x00,0x00,

	0x00,0x00,0x00,0xCC,0x44,0x44,0x44,0x4C,  // -u-
	0x34,0x00,0x00,0x00,

	0x00,0x00,0x00,0xEC,0x44,0x44,0x28,0x28,  // -v-
	0x10,0x00,0x00,0x00,

	0x00,0x00,0x00,0xEC,0x44,0x54,0x54,0x54,  // -w-
	0x28,0x00,0x00,0x00,

	0x00,0x00,0x00,0xCC,0x48,0x30,0x30,0x48,  // -x-
	0xCC,0x00,0x00,0x00,

	0x00,0x00,0x00,0xEC,0x44,0x24,0x28,0x18,  // -y-
	0x10,0x10,0x78,0x00,

	0x00,0x00,0x00,0x7C,0x48,0x10,0x20,0x44,  // -z-
	0x7C,0x00,0x00,0x00,

	0x00,0x08,0x10,0x10,0x10,0x10,0x20,0x10,  // -{-
	0x10,0x10,0x08,0x00,

	0x00,0x10,0x10,0x10,0x10,0x10,0x10,0x10,  // -|-
	0x10,0x10,0x00,0x00,

	0x00,0x20,0x10,0x10,0x10,0x10,0x08,0x10,  // -}-
	0x10,0x10,0x20,0x00,

	0x00,0x00,0x00,0x00,0x00,0x24,0x58,0x00,  // -~-
	0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x24,0x58,0x00,  // --
	0x00,0x00,0x00,0x00,
};

const unsigned char VGA_Ascii_8x16[] =              // ASCII
{
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,  // - -
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,

	0x00,0x00,0x18,0x3C,0x3C,0x3C,0x18,0x18,  // -!-
	0x18,0x00,0x18,0x18,0x00,0x00,0x00,0x00,

	0x00,0x66,0x66,0x66,0x24,0x00,0x00,0x00,  // -"-
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x6C,0x6C,0xFE,0x6C,0x6C,  // -#-
	0x6C,0xFE,0x6C,0x6C,0x00,0x00,0x00,0x00,

	0x18,0x18,0x7C,0xC6,0xC2,0xC0,0x7C,0x06,  // -$-
	0x86,0xC6,0x7C,0x18,0x18,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0xC2,0xC6,0x0C,0x18,  // -%-
	0x30,0x60,0xC6,0x86,0x00,0x00,0x00,0x00,

	0x00,0x00,0x38,0x6C,0x6C,0x38,0x76,0xDC,  // -&-
	0xCC,0xCC,0xCC,0x76,0x00,0x00,0x00,0x00,

	0x00,0x30,0x30,0x30,0x60,0x00,0x00,0x00,  // -'-
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,

	0x00,0x00,0x0C,0x18,0x30,0x30,0x30,0x30,  // -(-
	0x30,0x30,0x18,0x0C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x30,0x18,0x0C,0x0C,0x0C,0x0C,  // -)-
	0x0C,0x0C,0x18,0x30,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x66,0x3C,0xFF,  // -*-
	0x3C,0x66,0x00,0x00,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x7E,  // -+-
	0x18,0x18,0x00,0x00,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,  // -,-
	0x00,0x18,0x18,0x18,0x30,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFE,  // ---
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,  // -.-
	0x00,0x00,0x18,0x18,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x02,0x06,0x0C,0x18,  // -/-
	0x30,0x60,0xC0,0x80,0x00,0x00,0x00,0x00,

	0x00,0x00,0x7C,0xC6,0xC6,0xCE,0xD6,0xD6,  // -0-
	0xE6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x18,0x38,0x78,0x18,0x18,0x18,  // -1-
	0x18,0x18,0x18,0x7E,0x00,0x00,0x00,0x00,

	0x00,0x00,0x7C,0xC6,0x06,0x0C,0x18,0x30,  // -2-
	0x60,0xC0,0xC6,0xFE,0x00,0x00,0x00,0x00,

	0x00,0x00,0x7C,0xC6,0x06,0x06,0x3C,0x06,  // -3-
	0x06,0x06,0xC6,0x7C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x0C,0x1C,0x3C,0x6C,0xCC,0xFE,  // -4-
	0x0C,0x0C,0x0C,0x1E,0x00,0x00,0x00,0x00,

	0x00,0x00,0xFE,0xC0,0xC0,0xC0,0xFC,0x0E,  // -5-
	0x06,0x06,0xC6,0x7C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x38,0x60,0xC0,0xC0,0xFC,0xC6,  // -6-
	0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00,

	0x00,0x00,0xFE,0xC6,0x06,0x06,0x0C,0x18,  // -7-
	0x30,0x30,0x30,0x30,0x00,0x00,0x00,0x00,

	0x00,0x00,0x7C,0xC6,0xC6,0xC6,0x7C,0xC6,  // -8-
	0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x7C,0xC6,0xC6,0xC6,0x7E,0x06,  // -9-
	0x06,0x06,0x0C,0x78,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x18,0x18,0x00,0x00,  // -:-
	0x00,0x18,0x18,0x00,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x18,0x18,0x00,0x00,  // -;-
	0x00,0x18,0x18,0x30,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x06,0x0C,0x18,0x30,0x60,  // -<-
	0x30,0x18,0x0C,0x06,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x00,0xFE,0x00,  // -=-
	0x00,0xFE,0x00,0x00,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x60,0x30,0x18,0x0C,0x06,  // ->-
	0x0C,0x18,0x30,0x60,0x00,0x00,0x00,0x00,

	0x00,0x00,0x7C,0xC6,0xC6,0x0C,0x18,0x18,  // -?-
	0x18,0x00,0x18,0x18,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x7C,0xC6,0xC6,0xDE,0xDE,  // -@-
	0xDE,0xDC,0xC0,0x7C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x10,0x38,0x6C,0xC6,0xC6,0xFE,  // -A-
	0xC6,0xC6,0xC6,0xC6,0x00,0x00,0x00,0x00,

	0x00,0x00,0xFC,0x66,0x66,0x66,0x7C,0x66,  // -B-
	0x66,0x66,0x66,0xFC,0x00,0x00,0x00,0x00,

	0x00,0x00,0x3C,0x66,0xC2,0xC0,0xC0,0xC0,  // -C-
	0xC0,0xC2,0x66,0x3C,0x00,0x00,0x00,0x00,

	0x00,0x00,0xF8,0x6C,0x66,0x66,0x66,0x66,  // -D-
	0x66,0x66,0x6C,0xF8,0x00,0x00,0x00,0x00,

	0x00,0x00,0xFE,0x66,0x62,0x68,0x78,0x68,  // -E-
	0x60,0x62,0x66,0xFE,0x00,0x00,0x00,0x00,

	0x00,0x00,0xFE,0x66,0x62,0x68,0x78,0x68,  // -F-
	0x60,0x60,0x60,0xF0,0x00,0x00,0x00,0x00,

	0x00,0x00,0x3C,0x66,0xC2,0xC0,0xC0,0xDE,  // -G-
	0xC6,0xC6,0x66,0x3A,0x00,0x00,0x00,0x00,

	0x00,0x00,0xC6,0xC6,0xC6,0xC6,0xFE,0xC6,  // -H-
	0xC6,0xC6,0xC6,0xC6,0x00,0x00,0x00,0x00,

	0x00,0x00,0x3C,0x18,0x18,0x18,0x18,0x18,  // -I-
	0x18,0x18,0x18,0x3C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,  // -J-
	0xCC,0xCC,0xCC,0x78,0x00,0x00,0x00,0x00,

	0x00,0x00,0xE6,0x66,0x6C,0x6C,0x78,0x78,  // -K-
	0x6C,0x66,0x66,0xE6,0x00,0x00,0x00,0x00,

	0x00,0x00,0xF0,0x60,0x60,0x60,0x60,0x60,  // -L-
	0x60,0x62,0x66,0xFE,0x00,0x00,0x00,0x00,

	0x00,0x00,0xC6,0xEE,0xFE,0xFE,0xD6,0xC6,  // -M-
	0xC6,0xC6,0xC6,0xC6,0x00,0x00,0x00,0x00,

	0x00,0x00,0xC6,0xE6,0xF6,0xFE,0xDE,0xCE,  // -N-
	0xC6,0xC6,0xC6,0xC6,0x00,0x00,0x00,0x00,

	0x00,0x00,0x38,0x6C,0xC6,0xC6,0xC6,0xC6,  // -O-
	0xC6,0xC6,0x6C,0x38,0x00,0x00,0x00,0x00,

	0x00,0x00,0xFC,0x66,0x66,0x66,0x7C,0x60,  // -P-
	0x60,0x60,0x60,0xF0,0x00,0x00,0x00,0x00,

	0x00,0x00,0x7C,0xC6,0xC6,0xC6,0xC6,0xC6,  // -Q-
	0xC6,0xD6,0xDE,0x7C,0x0C,0x0E,0x00,0x00,

	0x00,0x00,0xFC,0x66,0x66,0x66,0x7C,0x6C,  // -R-
	0x66,0x66,0x66,0xE6,0x00,0x00,0x00,0x00,

	0x00,0x00,0x7C,0xC6,0xC6,0x60,0x38,0x0C,  // -S-
	0x06,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x7E,0x7E,0x5A,0x18,0x18,0x18,  // -T-
	0x18,0x18,0x18,0x3C,0x00,0x00,0x00,0x00,

	0x00,0x00,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,  // -U-
	0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00,

	0x00,0x00,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,  // -V-
	0xC6,0x6C,0x38,0x10,0x00,0x00,0x00,0x00,

	0x00,0x00,0xC6,0xC6,0xC6,0xC6,0xC6,0xD6,  // -W-
	0xD6,0xFE,0x6C,0x6C,0x00,0x00,0x00,0x00,

	0x00,0x00,0xC6,0xC6,0x6C,0x6C,0x38,0x38,  // -X-
	0x6C,0x6C,0xC6,0xC6,0x00,0x00,0x00,0x00,

	0x00,0x00,0x66,0x66,0x66,0x66,0x3C,0x18,  // -Y-
	0x18,0x18,0x18,0x3C,0x00,0x00,0x00,0x00,

	0x00,0x00,0xFE,0xC6,0x86,0x0C,0x18,0x30,  // -Z-
	0x60,0xC2,0xC6,0xFE,0x00,0x00,0x00,0x00,

	0x00,0x00,0x3C,0x30,0x30,0x30,0x30,0x30,  // -[-
	0x30,0x30,0x30,0x3C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x80,0xC0,0xE0,0x70,0x38,  // -\-
	0x1C,0x0E,0x06,0x02,0x00,0x00,0x00,0x00,

	0x00,0x00,0x3C,0x0C,0x0C,0x0C,0x0C,0x0C,  // -]-
	0x0C,0x0C,0x0C,0x3C,0x00,0x00,0x00,0x00,

	0x10,0x38,0x6C,0xC6,0x00,0x00,0x00,0x00,  // -^-
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,  // -_-
	0x00,0x00,0x00,0x00,0x00,0xFF,0x00,0x00,

	0x30,0x30,0x18,0x00,0x00,0x00,0x00,0x00,  // -`-
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x78,0x0C,0x7C,  // -a-
	0xCC,0xCC,0xCC,0x76,0x00,0x00,0x00,0x00,

	0x00,0x00,0xE0,0x60,0x60,0x78,0x6C,0x66,  // -b-
	0x66,0x66,0x66,0xDC,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x7C,0xC6,0xC0,  // -c-
	0xC0,0xC0,0xC6,0x7C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x1C,0x0C,0x0C,0x3C,0x6C,0xCC,  // -d-
	0xCC,0xCC,0xCC,0x76,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x7C,0xC6,0xFE,  // -e-
	0xC0,0xC0,0xC6,0x7C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x38,0x6C,0x64,0x60,0xF0,0x60,  // -f-
	0x60,0x60,0x60,0xF0,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x76,0xCC,0xCC,  // -g-
	0xCC,0xCC,0xCC,0x7C,0x0C,0xCC,0x78,0x00,

	0x00,0x00,0xE0,0x60,0x60,0x6C,0x76,0x66,  // -h-
	0x66,0x66,0x66,0xE6,0x00,0x00,0x00,0x00,

	0x00,0x00,0x18,0x18,0x00,0x38,0x18,0x18,  // -i-
	0x18,0x18,0x18,0x3C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x06,0x06,0x00,0x0E,0x06,0x06,  // -j-
	0x06,0x06,0x06,0x06,0x66,0x66,0x3C,0x00,

	0x00,0x00,0xE0,0x60,0x60,0x66,0x6C,0x78,  // -k-
	0x78,0x6C,0x66,0xE6,0x00,0x00,0x00,0x00,

	0x00,0x00,0x38,0x18,0x18,0x18,0x18,0x18,  // -l-
	0x18,0x18,0x18,0x3C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0xEC,0xFE,0xD6,  // -m-
	0xD6,0xD6,0xD6,0xD6,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0xDC,0x66,0x66,  // -n-
	0x66,0x66,0x66,0x66,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x7C,0xC6,0xC6,  // -o-
	0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0xDC,0x66,0x66,  // -p-
	0x66,0x66,0x66,0x7C,0x60,0x60,0xF0,0x00,

	0x00,0x00,0x00,0x00,0x00,0x76,0xCC,0xCC,  // -q-
	0xCC,0xCC,0xCC,0x7C,0x0C,0x0C,0x1E,0x00,

	0x00,0x00,0x00,0x00,0x00,0xDC,0x76,0x62,  // -r-
	0x60,0x60,0x60,0xF0,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x7C,0xC6,0x60,  // -s-
	0x38,0x0C,0xC6,0x7C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x10,0x30,0x30,0xFC,0x30,0x30,  // -t-
	0x30,0x30,0x36,0x1C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0xCC,0xCC,0xCC,  // -u-
	0xCC,0xCC,0xCC,0x76,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0x66,0x66,0x66,  // -v-
	0x66,0x66,0x3C,0x18,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0xC6,0xC6,0xC6,  // -w-
	0xD6,0xD6,0xFE,0x6C,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0xC6,0x6C,0x38,  // -x-
	0x38,0x38,0x6C,0xC6,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x00,0xC6,0xC6,0xC6,  // -y-
	0xC6,0xC6,0xC6,0x7E,0x06,0x0C,0xF8,0x00,

	0x00,0x00,0x00,0x00,0x00,0xFE,0xCC,0x18,  // -z-
	0x30,0x60,0xC6,0xFE,0x00,0x00,0x00,0x00,

	0x00,0x00,0x0E,0x18,0x18,0x18,0x70,0x18,  // -{-
	0x18,0x18,0x18,0x0E,0x00,0x00,0x00,0x00,

	0x00,0x00,0x18,0x18,0x18,0x18,0x00,0x18,  // -|-
	0x18,0x18,0x18,0x18,0x00,0x00,0x00,0x00,

	0x00,0x00,0x70,0x18,0x18,0x18,0x0E,0x18,  // -}-
	0x18,0x18,0x18,0x70,0x00,0x00,0x00,0x00,

	0x00,0x00,0x76,0xDC,0x00,0x00,0x00,0x00,  // -~-
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,

	0x00,0x00,0x00,0x00,0x10,0x38,0x6C,0xC6,  // --
	0xC6,0xC6,0xFE,0x00,0x00,0x00,0x00,0x00,
};
#endif // HPG1 || HPG2 || SDL

#if defined SDL2 && !defined __EMSCRIPTEN__
// the window resized to W x H pixels (a window manager): the screen of sdl_scale pixels by pixel
// of the calculator, as wide (320 or more) and as high (the keyboard shown and 216 rows or more)
// as it gives; the surfaces and the texture made again, the keyboard drawn; 1 if changed
static int sdl2_resize(int W,int H){
  if (!sdl2_window || !sdl2_renderer || sdl_scale<1) return 0;
  int w=W/sdl_scale,h=H/sdl_scale;
  if (w<VIR_LCD_PIX_W) w=VIR_LCD_PIX_W;
  if (w>4096) w=4096;
  const int oldw=sdk_lcd_width,oldh=win_h();
  sdk_lcd_width=w;
  const int hid=kbd_hidden,az=kbd_azerty;
  kbd_hidden=kbd_azerty=0;
  const int minh=216+kbd_area_h(); // (the keyboard of the calculator of this width)
  kbd_hidden=hid;
  kbd_azerty=az;
  if (h<minh) h=minh;
  if (w==oldw && h==oldh) return 0;
  const int hs=sdk_hires_text && (sdl_scale==2 || sdl_scale==3)?sdl_scale:1;
  SDL_Texture * t=SDL_CreateTexture(sdl2_renderer,SDL_PIXELFORMAT_RGB888,SDL_TEXTUREACCESS_STREAMING,w*hs,h*hs);
  SDL_Surface * b=t?SDL_CreateRGBSurfaceWithFormat(0,w,h,32,SDL_PIXELFORMAT_RGB888):0;
  SDL_Surface * sc=hs>1 && b?SDL_CreateRGBSurfaceWithFormat(0,w*hs,h*hs,32,SDL_PIXELFORMAT_RGB888):b;
  if (!t || !b || !sc){ // (no memory: as before)
    if (sc && sc!=b) SDL_FreeSurface(sc);
    if (b) SDL_FreeSurface(b);
    if (t) SDL_DestroyTexture(t);
    sdk_lcd_width=oldw;
    return 0;
  }
  if (screen && screen!=buffer) SDL_FreeSurface(screen);
  if (buffer) SDL_FreeSurface(buffer);
  if (sdl2_texture) SDL_DestroyTexture(sdl2_texture);
  sdl2_texture=t;
  buffer=b;
  screen=sc;
  fb_screen=buffer->pixels;
#ifdef HIRES_TEXT
  hires_reset();
#endif
  win_h_px=h;
  sdk_lcd_height=kbd_hidden?hidden_lcd_height():shown_lcd_height();
  SDL_FillRect(buffer,NULL,0xffffff);
  build_vkeys();
  draw_g2_keyboard(buffer);
  printf("window %dx%d: screen %dx%d\n",W,H,LCD_WIDTH_PX,LCD_HEIGHT_PX);
  return 1;
}
#endif
