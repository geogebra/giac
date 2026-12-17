/* C header for Khicas interface with calculator OS */
#ifndef K_CSDK_H
#define K_CSDK_H

#if defined FX || defined FXCG
#include "gint.h"
#endif

#include "k_defs.h"
// Defaults parameters do not work if included from C 
#define SDK_BLACK 0
#define SDK_WHITE 65535
// C58 is the pixel y coordinate where soft keys menus legends are written
#define C24 18
#define C18 18 
#define C10 18 
//#define C24 24
//#define C18 18 
//#define C10 18 
#define C6 6 
#define COLOR_SELECTED ((15<<11)|(15<<5)|15)
#if defined FX
#define LCD_WIDTH_PX 128
#define LCD_HEIGHT_PX 64
#elif defined FXCG
#define LCD_WIDTH_PX 384
#define LCD_HEIGHT_PX 128
#elif (defined SDL || defined HPG2) && !defined TARGET_ARM && !defined NUMWORKS && !defined NSPIRE_NEWLIB
  // simulators (PC, web): the width 320 or more (sdk_args: --width), the height 240, more when
  // the virtual keyboard is hidden or smaller (k_csdk.c)
#ifdef __cplusplus
extern "C" int sdk_lcd_width,sdk_lcd_height;
#else
extern int sdk_lcd_width,sdk_lcd_height;
#endif
#define LCD_WIDTH_PX sdk_lcd_width
#define LCD_HEIGHT_PX sdk_lcd_height
#else
#define LCD_WIDTH_PX 320
#if defined NUMWORKS || defined NSPIRE_NEWLIB
#define LCD_HEIGHT_PX 222
#else
#define LCD_HEIGHT_PX 240
#endif
#endif

#define VIR_LCD_PIX_W   320
#define VIR_LCD_PIX_H   240

#if defined HPG1 || defined HPG2 || defined SDL
typedef unsigned fb_screen_t;
#else
typedef unsigned short fb_screen_t;
#endif

#ifdef __cplusplus
extern "C" {
#endif
#if defined HPG1 || defined HPG2 || defined SDL
  extern int prime_shift;
  extern int prime_alpha;
  int clear_events();
  void wait_no_key_pressed();
  void os_fill_rect_nock(int x,int y,int w,int h,int c);
  
#else
  inline int clear_events(){}
#endif
  extern int sdk_ctrl_c; // works only on HPG1 for now  
#include "stdio.h"

  // string drawing
  // fb_screen must be initialized
  // screen synchronization might be required
  int vGL_putString(int x0, int y0, const char *s, int fg, int bg, int fontSize);
  void vGL_putChar(int x0, int y0, char ch, int fg, int bg, int fontSize);
  void vGL_reverseArea(unsigned int x0, unsigned int y0, unsigned int x1, unsigned int y1) ;
  void vGL_clearArea(unsigned int x0, unsigned int y0, unsigned int x1, unsigned int y1) ;
  void vGL_setArea(unsigned int x0, unsigned int y0, unsigned int x1, unsigned int y1, unsigned int color) ;
  int vGL_GetPoint(unsigned int x, unsigned int y);
  void vGL_SetPoint(unsigned int x, unsigned int y, int c);
  
  void vGL_ConsLocate(int x, int y);
  void vGL_ConsOut(char *s, int rev);
  
#ifdef NSPIRE_NEWLIB
  inline int min(int a,int b){ return a<b?a:b;}
  inline int max(int a,int b){ return a<b?b:a;}
#endif
#if !defined FX && !defined FXCG
#if (defined SDL || defined HPG2) && !defined TARGET_ARM
#define C58 (sdk_lcd_height-26) // 214, more when the virtual keyboard is hidden (menus)
#else
#define C58 214
#endif
#define COLOR_WHITE SDK_WHITE
#define TEXT_COLOR_WHITE SDK_WHITE
#define COLOR_BLACK SDK_BLACK
#define COLOR_ORANGE ((31<<11)|(7<<5)|31)
#define COLOR_CYAN ((63<<5)|31)
#define COLOR_YELLOW ((63<<5)|31)
#define COLOR_GREEN (63<<5)
#define TEXT_COLOR_GREEN (63<<5)
#define COLOR_MAGENTA ((31<<11)|31)
#define COLOR_RED (31<<11)
#define TEXT_COLOR_RED (31<<11)
#define COLOR_BLUE 31
#define TEXT_COLOR_BLACK 0
#define TEXT_COLOR_PURPLE ((15<<11)| 24)
#define TEXT_COLOR_BLUE 3
#define COLOR_BROWN ((15<<11)|(15<<5))
#ifdef BW
#define COLOR_KEYWORD ((1<<15)|(1<<14))
#else
#define COLOR_KEYWORD 51712
#endif
#define TEXT_MODE_NORMAL 0
#define TEXT_MODE_INVERT 1
#define MINI_REV 4
#define false 0
#define true 1
#endif // not FX and not FXCG

/* ================
   =    SDL       =
   ================ */
#ifdef SDL
#include <time.h>
#if defined SDL2 // SDL2 (native or Emscripten -sUSE_SDL=2): the SDL 1.2 names used by k_csdk.c
#include <SDL.h>
  typedef SDL_Keycode SDLKey;
#define SDL_GetKeyState(numkeys) ((Uint8 *)SDL_GetKeyboardState(numkeys)) // indexed by scancodes
#define SDLK_LMETA SDLK_LGUI
#define SDLK_KP0 SDLK_KP_0
#define SDLK_KP1 SDLK_KP_1
#define SDLK_KP2 SDLK_KP_2
#define SDLK_KP3 SDLK_KP_3
#define SDLK_KP4 SDLK_KP_4
#define SDLK_KP5 SDLK_KP_5
#define SDLK_KP6 SDLK_KP_6
#define SDLK_KP7 SDLK_KP_7
#define SDLK_KP8 SDLK_KP_8
#define SDLK_KP9 SDLK_KP_9
#define SDLK_LAST SDL_NUM_SCANCODES
#elif defined __EMSCRIPTEN__ 
#include <SDL.h>
  Uint8 * SDL_GetKeyboardState(int * numkeys);
#define SDL_GetKeyState(numkeys) ((Uint8 *)SDL_GetKeyboardState(numkeys))
#else
#include <SDL/SDL.h>
#include <SDL/SDL_keysym.h>
#endif
#define G2_ALPHA 0xFD20  // Orange RGB565
#define G2_SHIFT 0x31  // Bleu 
  typedef struct {
    short int x, y, w, h; // Rectangle de la touche (relatif au clavier)
    int keycode;  // Code de la touche envoyé à la SDL
    const char * main;  // Label principal (ex: "sin") - imprimé sur la touche
    const char * shift; // Label Shift (ex: "asin") - imprimé au-dessus à gauche
    const char * alpha; // Label Alpha (ex: "D") - imprimé au-dessus à droite
    unsigned short bg;    // Couleurs
    int code[3]; // keycode==VK_DIRECT: code returned by getkey (normal, shift, alpha), 0=same as normal
} vkey;
  // special values of vkey.keycode
#define VK_DIRECT (-1) // getkey returns code[0..2] (no prime_translate)
#define VK_PNG (-2)    // the QR key: sdk_qr_key, or a screen capture (shift, or no sdk_qr_key)
#define VK_PASTE (-3)  // paste system clipboard
#define VK_COPY (-4)   // copy current selection to system clipboard
#define VK_LAYOUT (-5) // virtual keyboard layout menu
#define VK_PHOTO (-6)  // a photo of a printed statement, its formulas recognized (web: ocr/ocr.html)
#define VK_UNDOPNG (-7)  // handwriting row: Undo, shift: PNG (a screen capture)
#define VK_ESCPHOTO (-8) // handwriting row: Esc, shift: Photo
#define VK_QRSHARE (-9)  // handwriting row: QR, shift: Share (the link of the session)
  // virtual keyboard layouts (host and wasm targets)
  enum { KBD_HPPRIME=0, KBD_NUMWORKS=1, KBD_CASIO=2, KBD_TI84=3, KBD_TI83=4, KBD_GRAPH90=5, KBD_NLAYOUTS=6 };
  int sdk_keyboard_layout(void); // current layout
  void sdk_set_keyboard_layout(int layout); // change, redraw and save layout
  // hide/show the virtual keyboard (only the PNG/Paste/Copy/Kbd row remains): LCD_HEIGHT_PX
  // changes (240 or more), the app should redraw its screen (getkey returns KEY_CTRL_NOP)
  int sdk_keyboard_hidden(void);
  // language of the SDK menus: if set, returns 1 for French (KhiCAS: lang), otherwise LANG=fr...
  extern int (*sdk_lang_handler)(void);
  void sdk_set_keyboard_hidden(int hidden);
  // the alphabetic keyboard (AZERTY) in place of the calculator's (when shown); the web app: the
  // Kbd key shows in turn the calculator's keyboard, none (handwriting), the alphabetic one
  void sdk_set_keyboard_azerty(int on);
  int sdk_keyboard_azerty(void);
  // handwriting band below the screen when the virtual keyboard is hidden (host and web): a
  // character written with the finger or the mouse is sent as keys (sqrt: KEY_CHAR_ROOT, pi:
  // KEY_CHAR_PI, integral: "integrate(", sigma: "sum(" char by char); on hides the keyboard
  int sdk_handwriting(void);
  void sdk_set_handwriting(int on);
  // sdk_hw_text_keys set by the app: a text (integrate(, sum() comes as one key, KEY_HW_TEXT,
  // its text: sdk_hw_text() (a DEL should remove it, when another candidate replaces it)
#define KEY_HW_TEXT 31130
  extern int sdk_hw_text_keys;
  const char * sdk_hw_text(void);
  const char * sdk_keyboard_layout_name(int layout);
  // System clipboard (host: SDL2 or xclip/xsel/wl-clipboard/pbcopy/clip.exe, wasm: browser clipboard)
  // Strings are UTF-8, sdk_clipboard_get returns a static buffer (or 0)
  int sdk_clipboard_set(const char * s); // 1 on success
  const char * sdk_clipboard_get(void);
  // Copy key (also Ctrl+C): if a handler is set, its result (current selection) is copied
  // to the system clipboard, otherwise getkey returns KEY_CTRL_CLIP
  // and the app should call sdk_clipboard_set itself
  extern const char * (*sdk_copy_handler)(void);
  // Paste key (also Ctrl+V): if a handler is set and returns 1, the text was inserted by the app,
  // if it returns a key code >1 (e.g. KEY_CTRL_PASTE after storing the text in the app clipboard)
  // getkey returns this key, if it returns 0 or there is no handler
  // getkey will return the ASCII chars of the clipboard one by one ('\n' for new lines)
  extern int (*sdk_paste_handler)(const char * s);
  // a text of several lines sent by the page (window.khicasInject, e.g. a verbatim of the PDF
  // beside the calculator: a program): if a handler is set and returns a key code >1 (KhiCAS:
  // the text in its clipboard, KEY_PASTE_PRGM: in the program editor), getkey returns this key,
  // otherwise it is typed like a paste
#define KEY_PASTE_PRGM 31131
  extern int (*sdk_program_handler)(const char * s);
  // the QR key of the virtual keyboard: getkey returns sdk_qr_key if it is set (KhiCAS,
  // KEY_SESSION_QR: the QR code of the session), otherwise (or shift QR) a screen capture (PNG)
#define KEY_SESSION_QR 31133
#define KEY_SESSION_SHARE 31134 // shift QR: the link of the session shared (sdk_share_url)
  extern int sdk_qr_key;
// the Photo key outside a browser: the program's action (0: a message)
extern void (*sdk_photo_handler)(void);
// the native app: the Photo key returns sdk_photo_key to the app (KhiCAS: KEY_PHOTO_OCR), which
// lists the images with sdk_ocr_images (the most recent first, their number) and reads the
// formulas of one with sdk_ocr_file (the JSON of ocr/src/k_ocr_api.cc's ocr_run)
#define KEY_PHOTO_OCR 31135
extern int sdk_photo_key;
extern int (*sdk_ocr_images)(const char ** names,int max);
// the folders ("../" first, with a /), images and PDF of folder dir (*canon: its full path), their number
extern int (*sdk_ocr_dir)(const char * dir,const char ** canon,const char ** names,int max);
extern const char * (*sdk_ocr_file)(const char * filename);
// the image read (gray, turned as read), the formulas of a zone of it (its pixels), the image
// turned a quarter counterclockwise
extern const unsigned char * (*sdk_ocr_image)(int * w,int * h);
extern const char * (*sdk_ocr_rect)(int x0,int y0,int x1,int y1);
extern void (*sdk_ocr_turn)(void);
// a PDF of the current folder (the native app: pdfmath/native/khicas_pdf.cc): its number of pages
// (0: unreadable, sdk_pdf_error the reason), page p described (its glyphs, lines and formulas),
// the formula in a rectangle of page p
extern int (*sdk_pdf_open)(const char * filename);
extern const char * (*sdk_pdf_error)(void);
extern const char * (*sdk_pdf_page)(int p);
extern const char * (*sdk_pdf_rect)(int p,double x0,double y0,double x1,double y1);
// the file chooser of the system (the native app): the path of the file chosen, "" if cancelled,
// 0 if there is none (the list of the current folder instead)
extern const char * (*sdk_file_dialog)(const char * title);
extern int sdk_file_pending; // (web) a file opened by the page: sdk_file_dialog gives its name (KEY_PHOTO_OCR)
// fn(arg) in a thread of its own (the native app: AC/ON a break request, shift AC/ON cancels it);
// 0 done, 1 cancelled, 2 cancelled by closing the window (the calculator, the web: fn(arg), 0)
int sdk_run_worker(void (*fn)(void *),void * arg);
// the session link shared: the share menu of the phone (web), or the clipboard; 1 if done
int sdk_share_url(const char * title,const char * url);
// url opened in the browser (a tab on the web, the PC's browser); 0 if it cannot be (the calculator)
int sdk_open_url(const char * url,const char * label);
  int sdk_paste_pending(void); // number of chars waiting to be returned by getkey
  void sdk_paste_clear(void);
#endif
  
#if defined HPG1 && !defined HPG2
  // There are 2 ways to handle event
  // with sdk_init/sdk_end and read prime_keydown,prime_pushx,prime_pushy,prime_mousex,prime_mousey,prime_event : no queue, might miss some events, mouse event are translated to special keys, porting softs using getkey() should be easy
  // or (only HPG1 currently) like SDL: init with SDL_Init(0); poll with SDL_PollEvent, end with SDL_Quit()
  // Note that init/quit or end couple call creates a thread that handles BestaOS events and destroys it

  typedef enum {
    SDL_NOEVENT = 0,
    SDL_KEYDOWN,
    SDL_KEYUP,
    SDL_MOUSEMOTION,
    SDL_MOUSEBUTTONDOWN,
    SDL_MOUSEBUTTONUP,
    SDL_QUIT
  } SDL_EventType;
  
  typedef struct {
    unsigned char type;
    struct {
      int x, y;
      unsigned char button;
    } button;
    struct {
      int x, y;
    } motion;
    struct {
      int sym;
    } key;
  } SDL_Event;
  int SDL_PollEvent(SDL_Event *event);
  int SDL_Init(unsigned flags);
  void SDL_Quit(void) ;
#endif

#if defined HPG2 || defined FXCG
  void rgbSetColor(unsigned c);
  void rgbSetBkColor(unsigned c);
  void PrintfXY(int x, int y, const char *format, ...) ;
  void Printf(const char *format, ...) ;
#endif
  
#if defined HPG1 || defined HPG2 || defined SDL
#if !defined HPG1 || defined HPG2 // (the G1: OSSleep(short) of its SDK, muteki/threading.h; giacPCH.h declares it for giac)
  void OSSleep(int ms);
#endif
  void SysPowerOff(void);  
  int wait_key_released(int T); // also wait for mouse released
  int menu_getkey(int allow_suspend,const char * menu,const char * menushift,const char * menualpha,int menubg); // getkey with 3 menus
  extern void (*offon_handler)(const void *);
  extern const void * offon_param;
  extern void (*autosave_handler)(const void *); // the session saved without a dialog (the web app hidden or closed)
  extern const void * autosave_param;
#define HPG1_FILEBUFFER 512*1024 // (the G1: the largest file read, a session, a script)
  unsigned getbrightness();
  short setbrightness(short level);
#define COLOR_ORANGE ((31<<11)|(7<<5)|31)
#define COLOR_CYAN ((63<<5)|31)
#define COLOR_GREEN (63<<5)
#define COLOR_MAGENTA ((31<<11)|31)
#define COLOR_RED (31<<11)
#define COLOR_BLUE 31
#define COLOR_PURPLE ((15<<11)| 24)
#define COLOR_BROWN ((15<<11)|(15<<5))
  int event_manager(void * p);
  // native window (host): the size of a pixel of the calculator in pixels of the window, before
  // sdk_init (default 2), or the options -s N, --scale N, --scale=N of the command line
  void sdk_set_scale(int s);
  // simulators: the width of the screen (320 or more, before sdk_init), or the options -w N,
  // --width N, --width=N; from 640, the virtual keyboard in 2 blocks side by side (the keys at
  // the left, the numeric keys at the right): a smaller keyboard, a taller screen
  void sdk_set_width(int w);
  // simulators: the height of the screen with the virtual keyboard shown (216 or more, before
  // sdk_init), or the options -h N, --height N, --height=N: the window, this height and the
  // keyboard (the screen takes the rest of the window with another keyboard, or hidden)
  void sdk_set_height(int h);
  void sdk_args(int argc,char ** argv);
  int sdk_init();
  int get_fb(); // get framebuffer address in fb_screen
  extern unsigned * fb_screen;
  int sdk_end();
  extern void * ev_threadptr;

  // event_manager must be created in a thread like this
  // extern thread_t * ev_threadptr;
  // ev_threadptr=OSCreateThread(event_manager,0 /* pointer passed to event_manager*/,0 /* system default stack size*/,0 /* run immediatly*/);
  extern volatile unsigned prime_keydown,prime_pushx,prime_pushy,prime_mousex,prime_mousey,prime_event,prime_pushcount;
  extern int prime_statusarea;
#endif

#ifdef TICE
#include "dbg.h"
#define max_heap_size 60
  void sdk_init(void);
  void sdk_end(void);
  void clear_screen(void);
#elif NSPIRE_NEWLIB
  void sdk_init(void);
  void sdk_end(void);
#elif SDL
  int sdk_init(void);
  int sdk_end(void);  
#elif !defined HPG1 && !defined HPG2
  inline void sdk_init(void){}
  inline void sdk_end(void){}
#endif

  extern short exam_mode,nspire_exam_mode;
  // nspire_exam_mode==0 normal mode
  // ==1 led are blinking
  // ==2 OS exam mode is on but led are not blinking
  // Set the Nspire in normal exam mode at home, transfer ndless and khicas
  // activate khicas: will detect led blinking (mode ==1)
  // prepare exam mode with Khicas menu item (clear led, mode==2),
  // in that mode menu menu will not leave KhiCAS anymore but
  // will clean data and do a hardware reset (launch again exam mode and leds)
  extern unsigned exam_start;
  extern int exam_duration;
  int ext_main();
  int waitforvblank();
  int back_key_pressed() ;
  // next 3 functions may be void if not inside a window class hierarchy
  void os_show_graph(); // show graph inside Python shell (Numworks), not used
  void os_hide_graph(); // hide graph, not used anymore
  void os_redraw(); // force redraw of window class hierarchy
#ifdef NUMWORKS
#define max_heap_size 96
  void raisememerr();
  extern unsigned _heap_size;
  extern void * _heap_ptr;
  extern void * _heap_base;
  int inexammode();
  int extapp_restorebackup(int mode);
  void numworks_set_pixel(int x,int y,int c);
  int numworks_get_pixel(int x,int y);
  void numworks_fill_rect(int x,int y,int w,int h,int c);
#ifdef __cplusplus
  int numworks_draw_string(int x,int y,int c,int bg,const char * s,int fake=false);
  int numworks_draw_string_small(int x,int y,int c,int bg,const char * s,int fake=0);
#else
  int numworks_draw_string(int x,int y,int c,int bg,const char * s,int fake);
  int numworks_draw_string_small(int x,int y,int c,int bg,const char * s,int fake);
#endif
  void numworks_show_graph();
  void numworks_hide_graph();
  void numworks_redraw();
  void numworks_wait_1ms(int ms);
  // access to Numworks OS, defined in port.cpp (or modkandinsky.cpp)
#if !defined SDL_KHICAS 
  inline void os_fill_rect(int x,int y,int w,int h,int c){
    numworks_fill_rect(x,y,w,h,c);
  }
  inline int os_draw_string(int x,int y,int c,int bg,const char * s,int fake){
    return numworks_draw_string(x,y,c,bg,s,fake);
  }
  inline int os_draw_string_small(int x,int y,int c,int bg,const char * s,int fake){
    return numworks_draw_string_small(x,y,c,bg,s,fake);
  }
#if 1 // ndef __MINGW_H
  inline int os_get_pixel(int x,int y){
    return numworks_get_pixel(x,y);
  }
  inline void os_set_pixel(int x,int y,int c){
    numworks_set_pixel(x,y,c);
  }
  inline void os_show_graph(){ return numworks_show_graph(); }
  inline void os_hide_graph(){ return numworks_hide_graph(); }
  inline void os_redraw(){ return numworks_redraw(); }
#endif
#endif
  inline void os_wait_1ms(int ms) { numworks_wait_1ms(ms); }
  int getkey_raw(int allow_suspend); // Numworks scan code
#if defined NUMWORKS_SLOTB || defined NUMWORKS_SLOTAB || defined SDL_KHICAS
  void sync_screen();
#else
  inline void sync_screen(){}
#endif
#endif // NUMWORKS

  void os_wait_1ms(int ms);
  int os_set_angle_unit(int mode);
  int os_get_angle_unit();
  double millis(); //extern int time_shift;
  void get_time(int *h,int *m);
  void set_time(int h,int m);
  
  int file_exists(const char * filename);
  int erase_file(const char * filename);
  const char * read_file_size(const char * filename,unsigned * sizeptr);
  const char * read_file(const char * filename);
#ifdef __cplusplus
  int write_file(const char * filename,const char * s,int len=0);
#else
  int write_file(const char * filename,const char * s,int len);
#endif
#define MAX_NUMBER_OF_FILENAMES 255
  int os_file_browser(const char ** filenames,int maxrecords,const char * extension,int storage);
  void sync_screen();
  void os_set_pixel(int x,int y,int c);
  void os_fill_rect(int x,int y,int w,int h,int c);
  inline void drawRectangle(int x,int y,int w,int h,int c){
    if (w>=0 && h>=0)
      os_fill_rect(x,y,w,h,c);
  }
  int os_get_pixel(int x,int y);
  // reads the w*h pixels (rgb 565) of a screen rectangle row by row, coordinates as os_get_pixel
#if defined NUMWORKS && !defined SDL_KHICAS
  void numworks_get_rect(int x,int y,int w,int h,unsigned short * pixels); // main.cc
  static inline void os_get_rect(int x,int y,int w,int h,unsigned short * pixels){
    numworks_get_rect(x,y,w,h,pixels);
  }
#else
  static inline void os_get_rect(int x,int y,int w,int h,unsigned short * pixels){
    for (int j=0;j<h;++j){
      for (int i=0;i<w;++i)
        *pixels++=os_get_pixel(x+i,y+j);
    }
  }
#endif
  /* returns new x position */
#ifdef __cplusplus
  int os_draw_string(int x,int y,int c,int bg,const char * s,int fake=0);
#else
  int os_draw_string(int x,int y,int c,int bg,const char * s,int fake);
#endif
  inline int os_draw_string_(int x,int y,const char * s){ return os_draw_string(x,y,SDK_BLACK,SDK_WHITE,s,0);}
#ifdef __cplusplus
  int os_draw_string_small(int x,int y,int c,int bg,const char * s,int fake=0);
#else
  int os_draw_string_small(int x,int y,int c,int bg,const char * s,int fake);
#endif
  inline int os_draw_string_small_(int x,int y,const char * s){ return os_draw_string_small(x,y,SDK_BLACK,SDK_WHITE,s,0);}
  
#ifdef __cplusplus
#if defined NUMWORKS // && !defined __MINGW_H
  inline int os_draw_string_medium(int x,int y,int c,int bg,const char * s,int fake=0){ return os_draw_string(x,y,c,bg,s,fake);}
#else
  int os_draw_string_medium(int x,int y,int c,int bg,const char * s,int fake=0);
#endif
#else
#if defined NUMWORKS // && !defined __MINGW_H
  inline int os_draw_string_medium(int x,int y,int c,int bg,const char * s,int fake){ return os_draw_string(x,y,c,bg,s,fake);}
#else
  int os_draw_string_medium(int x,int y,int c,int bg,const char * s,int fake);
#endif
#endif
  inline int os_draw_string_medium_(int x,int y,const char * s){ return os_draw_string_medium(x,y,SDK_BLACK,SDK_WHITE,s,0);}

  inline void Printmini(int x,int y,const char * s,int i){
    // dbg_printf("Printmini %i %i %s %i\n",x,y,s,i);
#if defined FX || defined FXCG
    os_draw_string_small(x,y,i?0xffff:0,i?0:0xffff,s,false);
#else
    os_draw_string_small(x,y,SDK_BLACK,i?COLOR_SELECTED:SDK_WHITE,s,false);
#endif
  }

  inline void Printxy(int x,int y,const char * s,int i){ os_draw_string_medium(x,y,0,i?COLOR_SELECTED:0xffff,s,false);}
  inline void PrintXY(int x,int y,const char * s,int i){ Printxy(3*x,3*y,s,i);}
  
  void GetKey(int * key);
  int getkey(int allow_suspend); // transformed
  inline void ck_getkey(int *key){ GetKey(key);}
  void enable_back_interrupt();
  inline void set_abort(){  enable_back_interrupt(); }
  void disable_back_interrupt();
  inline void clear_abort(){  disable_back_interrupt(); }
  int isalphaactive();
  int alphawasactive(int * key);
  void lock_alpha();
  void reset_kbd();
  int handle_f5();
  void statuslinemsg(const char * msg);
#ifdef __cplusplus
  void statusline(int mode=0);
#else
  void statusline(int mode);
#endif
  void statusflags(void);
#if defined NUMWORKS // && !defined __MINGW_H
  inline int iskeydown(int key){ return getkey(key | 0x80000000); }
#else
  int iskeydown(int key);
#endif
  
#if defined NSPIRE || defined NSPIRE_NEWLIB
  extern int nspire_shift,nspire_ctrl;
  double loopsleep(int ms);
#include <libndls.h>
  Gc * get_gc();
  int c_rgb565to888(int c);
  int nspire_scan(int * adaptive_cursor_state);

#define max_heap_size 60
  extern int nspireemu;
  extern char nspire_filebuf[NSPIRE_FILEBUFFER];
  extern int on_key_enabled;
  void get_hms(int *h,int *m,int *s);
  void reset_gc();  
#endif

  extern int (*khicas_shutdown)(); // function called after 2 hours of idle
  extern short int shutdown_state;
  inline void Bdisp_PutDisp_DD(void){ sync_screen(); }
  inline void sprint_int(char * c,int i){ sprintf(c,"%d",i);}
  inline void sprint_double(char * c,double d){ sprintf(c,"%.4g",d);}
  int GetSetupSetting(int k);
  inline int Setup_GetEntry(int k){ return GetSetupSetting(k); }
  void SetQuitHandler( void (*f)(void));
#define RTC_GetTicks millis
#ifndef TICE
    inline void clear_screen(void){os_fill_rect(0,0,LCD_WIDTH_PX,LCD_HEIGHT_PX,SDK_WHITE);}
#endif
  inline void Bdisp_AllClr_VRAM(void){ clear_screen(); }
  
inline int do_getkey(){
  os_wait_1ms(50);
  return getkey(0);
}

inline void dtext(int x,int y,int fg,const char * s){
  os_draw_string_medium(x,y,fg,SDK_WHITE,s,false);
}

inline void dclear(int c){
  os_fill_rect(0,0,LCD_WIDTH_PX,LCD_HEIGHT_PX,c);
}

inline void dupdate(){
  sync_screen();
}
#define C_WHITE SDK_WHITE
#define C_BLACK SDK_BLACK
#define C_RED (31<<11)
#define C_BLUE 31
#ifndef HPG1
#define KEY_EXIT KEY_CTRL_EXIT
#define KEY_MENU KEY_CTRL_MENU
#define KEY_OPTN KEY_CTRL_OPTN
#define KEY_EXE KEY_CTRL_EXE
#define KEY_LEFT KEY_CTRL_LEFT
#define KEY_RIGHT KEY_CTRL_RIGHT
#define KEY_UP KEY_CTRL_UP
#define KEY_DOWN KEY_CTRL_DOWN
#define KEY_DEL KEY_CTRL_DEL
#define KEY_STORE KEY_CHAR_STORE
#define KEY_PLUS KEY_CHAR_PLUS
#define KEY_MINUS KEY_CHAR_MINUS
#define KEY_DIV KEY_CHAR_DIV
#define KEY_1 KEY_CHAR_1
#define KEY_9 KEY_CHAR_9
#endif
  
#ifdef __cplusplus
}
#endif
#endif // K_CSDK_H
