// -*- mode:C++ ; compile-command: "g++ -I.. -g -c Equation.cc" -*-
#ifndef _KDISPLAY_H
#define _KDISPLAY_H
#ifndef KHICAS_CONFIG_H // (native KhiCAS built by giac: config.h.khicas force-included)
#include "config.h"
#endif
#include "giacPCH.h"
extern "C" void copy_to_xcas_clipboard(const char * s);
extern "C" const char * get_xcas_clipboard();
#if defined KHICAS || defined SDL_KHICAS
#include "misc.h"

#include <exception>

#if defined TICE && !defined std
#define std ustl
#endif
#if defined FX || defined FXCG
typedef unsigned char Char;
#else
typedef char Char;
#endif

extern bool xthetat;

#ifdef NUMWORKS
extern char * freeptr;
extern const char * flash_buf;
extern "C" const char * flash_read(const char * filename);
extern "C" int flash_filebrowser(const char ** filenames,int maxrecords,const char * extension);
#endif

class autoshutdown : public std::exception{
  const char * what () const throw ()
  {
    return "autoshutdown";
  }
};

#if defined HPG1 || defined HPG2
#define mousedelta 20
#ifdef LCD_WIDTH_PX
#undef LCD_WIDTH_PX
#undef LCD_HEIGHT_PX
#endif
#if defined HPG2 && !defined TARGET_ARM // simulators: the width 320 or more (k_csdk.c, --width)
extern "C" int sdk_lcd_width;
#define LCD_WIDTH_PX sdk_lcd_width
#endif
#endif // HPG1
// a 320 pixels wide box (message, dialog) centered on a wider screen (simulators, --width): its x
#if defined HPG2 && !defined TARGET_ARM
#define LCD_X0 ((sdk_lcd_width-320)/2)
#else
#define LCD_X0 0
#endif

#ifndef LCD_WIDTH_PX
extern  const int LCD_WIDTH_PX;
extern   const int LCD_HEIGHT_PX;
#endif

extern char* fmenu_cfg;
#ifdef HP39
#define color_gris 0
#define MENUHEIGHT 8
#else
#define color_gris 46491
#define MENUHEIGHT 12
#endif
#if defined HPG2 && !defined TARGET_ARM // simulators: more rows when the virtual keyboard is hidden
#undef MENUHEIGHT
#define MENUHEIGHT (12+(sdk_lcd_height-240)/18)
#endif
#define STATUS_AREA_PX 0 // 24 // already included in os_draw_string/os_fill_rect/os_set_pixel
#define GIAC_HISTORY_MAX_TAILLE 32
#define GIAC_HISTORY_SIZE 2

#ifdef MICROPY_LIB
extern "C" {
  void py_ck_ctrl_c();
  int do_file(const char *file);
  char * micropy_init(int stack_size,int heap_size);
  int micropy_eval(const char * line);
  void  mp_deinit();
  void mp_stack_ctrl_init();
  extern int parser_errorline,parser_errorcol;
  void python_free();
  extern bool nws_freezeturtle;
}
int micropy_ck_eval(const char *line);
#endif

#include "k_csdk.h"

extern "C" {
  void process_freeze();
  int do_shutdown(); // auto-shutdown
  void console_output(const char *,int );
  const char * console_input(const char * msg1,const char * msg2,bool numeric,int ypos);
  void c_draw_rectangle(int x,int y,int w,int h,int c);
  void c_fill_rect(int x,int y,int w,int h,int c);
  void c_draw_line(int x0,int y0,int x1,int y1,int c);
  void c_draw_circle(int xc,int yc,int r,int color,bool q1,bool q2,bool q3,bool q4);
  void c_draw_filled_circle(int xc,int yc,int r,int color,bool left,bool right);
  void c_draw_polygon(int * x,int *y ,int n,int color);
  void c_draw_filled_polygon(int * x,int *y, int n,int xmin,int xmax,int ymin,int ymax,int color);
  void c_draw_arc(int xc,int yc,int rx,int ry,int color,double theta1, double theta2);
  void c_draw_filled_arc(int x,int y,int rx,int ry,int theta1_deg,int theta2_deg,int color,int xmin,int xmax,int ymin,int ymax,bool segment);
  void c_set_pixel(int x,int y,int c);
  int c_draw_string(int x,int y,int c,int bg,const char * s,bool fake);
  int c_draw_string_small(int x,int y,int c,int bg,const char * s,bool fake);
  int c_draw_string_medium(int x,int y,int c,int bg,const char * s,bool fake);
  int select_item(const char ** ptr,const char * title,bool askfor1=true);
  // C conversion to gen from atomic data type 
  unsigned long long c_double2gen(double); 
  unsigned long long c_int2gen(int);
  // linalg on double matrices
  void doubleptr2matrice(double * x,int n,giac::matrice & m);
  bool matrice2doubleptr(const giac::matrice &M,double *x); // x must have enough space
  bool r_inv(double *,int n);
  bool r_rref(double *,int n,int m);
  double r_det(double *,int);
  struct double_pair {
    double r,i;
    double_pair operator +=(const double_pair &);
    double_pair operator -=(const double_pair &);
  } ;
  typedef struct double_pair c_complex;
  bool matrice2c_complexptr(const giac::matrice &M,c_complex *x);
  void c_complexptr2matrice(c_complex * x,int n,int m,giac::matrice & M);  
  bool c_inv(c_complex *,int n);
  bool c_rref(c_complex *,int n,int m);
  c_complex c_det(c_complex *,int);
  bool c_egv(c_complex * x,int n); // eigenvectors
  bool c_eig(c_complex * x,c_complex * d,int n); // x eigenvect, d reduced mat
  bool c_proot(c_complex * x,int n); // poly root
  bool c_pcoeff(c_complex * x,int n); // root->coeffs
  bool c_fft(c_complex * x,int n,bool inverse); // FFT
  void console_freeze();
  void c_sprint_double(char * s,double d);
  extern int python_stack_size,python_heap_size;
  extern int xcas_python_eval;
  extern char * python_heap;
  int python_init(int stack_size,int heap_size);
  void turtle_freeze();
  void c_turtle_forward(double d);
  void c_turtle_left(double d);
  void c_turtle_up(int i);
  void c_turtle_goto(double x,double y);
  void c_turtle_cap(double x);
  int c_turtle_crayon(int i);
  void c_turtle_rond(int x,int y,int z);
  void c_turtle_disque(int x,int y,int z,int centered);
  void c_turtle_fill(int i);
  void c_turtle_fillcolor(double r,double g,double b,int entier);
  void c_turtle_getposition(double * x,double * y);
  void c_turtle_clear(int clrpos);
  void c_turtle_show(int visible);
  int c_turtle_getcap();
  void c_turtle_towards(double x,double y);
  int c_turtle_getcolor();
  void c_turtle_color(int);
  void c_turtle_fillcolor1(int c);
  extern int shell_x,shell_y,shell_fontw,shell_fonth; 
  
}
#ifdef NUMWORKS_SLOTBFR
extern const int lang;
#else
extern int lang;
#endif
extern short int nspirelua;
extern bool warn_nr;

int select_interpreter(); // 0 Xcas, 1|2 Xcas python_compat(1|2), 3 MicroPython, 4 QuickJS 
const char * gettext(const char * s) ;
#ifdef HP39
int kcas_main(int isAppli, unsigned short OptionNum);
extern giac::context * contextptr; 
#endif

#ifdef BW
int get_free_memory();
int PrintMini(int x,int y,const char * s,int mode);
#endif

#ifndef NO_NAMESPACE_XCAS
namespace xcas {
#endif // ndef NO_NAMESPACE_XCAS
  void set_exam_mode(int i,const giac::context *);
  int giac_filebrowser(char * filename,const char * extension,const char * title,int storage=0);
#ifdef BW
  inline void draw_rectangle(int x,int y,int w,int h,int c){os_fill_rect(x,y,w,h,c);}
#else
  void draw_rectangle(int x,int y,int w,int h,int c);
#endif
  void draw_line(int x0,int y0,int x1,int y1,int c);
  void draw_circle(int xc,int yc,int r,int color,bool q1=true,bool q2=true,bool q3=true,bool q4=true);
  void draw_filled_circle(int xc,int yc,int r,int color,bool left=true,bool right=true);
  void draw_polygon(std::vector< std::vector<int> > & v1,int color);
  void draw_filled_polygon(std::vector< vector<int> > &L,int xmin,int xmax,int ymin,int ymax,int color);
  void draw_arc(int xc,int yc,int rx,int ry,int color,double theta1, double theta2);
  void draw_filled_arc(int x,int y,int rx,int ry,int theta1_deg,int theta2_deg,int color,int xmin,int xmax,int ymin,int ymax,bool segment);

  //syntax colored printing
  int print_color(int print_x,int print_y,const char *s,int color,bool invert,bool minimini,const giac::context * contextptr);
  bool tooltip(int x,int y,int pos,const char * editline,const giac::context * contextptr);
			   
  bool textedit(char * s,int bufsize,bool OKparse,const giac::context * contextptr,const char * filename=0);
  bool textedit(char * s,int bufsize,const giac::context * contextptr);
  // maximum "size" of symbolics displayed in an Equation (pretty print)
  extern unsigned max_prettyprint_equation;
  // matrix select
  bool eqw_select(const giac::gen & eq,int l,int c,bool select,giac::gen & value);
  void Equation_select(giac::gen & eql,bool select);
  int eqw_select_down(giac::gen & g);
  int eqw_select_up(giac::gen & g);
  giac::gen Equation_copy(const giac::gen & g);

  giac::gen Equation_compute_size(const giac::gen & g,const giac::attributs & a,int windowhsize,const giac::context * contextptr);
  giac::eqwdata Equation_total_size(const giac::gen & g);  
  // Equation_translate(giac::gen & g,int deltax,int deltay);
  void Equation_vertical_adjust(int hp,int yp,int & h,int & y);
  bool Equation_find_vector_pos(giac::const_iterateur it,giac::const_iterateur itend,int & i,int &nrows);
  bool Equation_adjust_xy(giac::gen & g,int & xleft,int & ytop,int & xright,int & ybottom,giac::gen * & gsel,giac::gen * & gselparent,int &gselpos,std::vector<int> * gotosel=0);
  // select and set value from eqwdata in eql
  bool do_select(giac::gen & eql,bool select,giac::gen & value);

  class Equation {
    int _x,_y;
  public:
    giac::gen data,undodata; // of type eqwdata or undef if empty
    giac::attributs attr;
    const giac::context * contextptr;
    int x() const { return _x;}
    int y() const { return _y;}
    Equation(int x_, int y_, const giac::gen & g,const giac::context *);
  };

  void display(Equation &eq ,int x,int y,const giac::context *);
  // replace selection in eq by tmp
  void replace_selection(Equation & eq,const giac::gen & tmp,giac::gen * gsel,const std::vector<int> * gotoptr,const giac::context *);
  int eqw_select_leftright(xcas::Equation & g,bool left,int exchange,const giac::context *);

  typedef short int color_t;
  typedef struct
  {
    std::string s;
    color_t color=::giac::_BLACK;
    short int newLine=0; // if 1, new line will be drawn before the text
    short int spaceAtEnd=0;
    short int lineSpacing=0;
    short int minimini=0;
    int nlines=1;
  } textElement;

#define TEXTAREATYPE_NORMAL 0
#define TEXTAREATYPE_INSTANT_RETURN 1
  class Graph2d;
  typedef struct
  {
    int x=0;
    int y=0;
    int line=0,undoline=0;
    int pos=0,undopos=0;
    int clipline,undoclipline;
    int clippos,undoclippos;
    int width=LCD_WIDTH_PX;
    int lineHeight=17;
    std::vector<textElement> elements,undoelements;
    const char* title = NULL;
    std::string filename; 
    int scrollbar=1;
    bool allowEXE=false; //whether to allow EXE to exit the screen
    bool allowF1=false; //whether to allow F1 to exit the screen
    bool OKparse=true;
    bool editable=false;
    bool changed=false;
    int python=0;
    int type=TEXTAREATYPE_NORMAL;
    int cursorx,cursory; // where the last cursor was displayed
    Graph2d * gr=0;
    void set_string_value(int n,const std::string & s); // set n-th entry value
    int add_entry(int pos); // return line position
  } textArea;

#define TEXTAREA_RETURN_EXIT 0
#define TEXTAREA_RETURN_EXE 1
#define TEXTAREA_RETURN_F1 2
  int doTextArea(textArea* text,const giac::context * contextptr); //returns 0 when user EXITs, 1 when allowEXE is true and user presses EXE, 2 when allowF1 is true and user presses F1.
  std::string merge_area(const std::vector<textElement> & v);
  void save_script(const char * filename,const std::string & s);
  void add(textArea *edptr,const std::string & s);

  extern textArea * edptr;
  std::string get_searchitem(std::string & replace);
  int check_leave(textArea * text);
  void reload_edptr(const char * filename,textArea *edptr,const giac::context *);
  typedef double float3d;
  // typedef float float3d;
  struct double3 {
    float3d x,y,z;
    double3(double x_,double y_,double z_):x(x_),y(y_),z(z_){};
    double3():x(0),y(0),z(0){};
  };

  struct int4 {
    int u,d,du,dd;
    int4(int u_,int d_,int du_,int dd_):u(u_),d(d_),du(du_),dd(dd_) {}
  };
  
  struct int4bis {
    int u,d,du,dd;
  };
  // quaternion struct for more intuitive rotations
  struct quaternion_double {
    double w,x,y,z;
    quaternion_double():w(1),x(0),y(0),z(0) {};
    quaternion_double(double theta_x,double theta_y,double theta_z);
    quaternion_double(double _w,double _x,double _y,double _z):w(_w),x(_x),y(_y),z(_z) {};
    double norm2() const { return w*w+x*x+y*y+z*z;}
  };

  quaternion_double operator * (const quaternion_double & q,const quaternion_double & q2);

  void get_axis_angle_deg(const quaternion_double & q,double &x,double &y,double & z, double &theta); // q must be a quaternion of unit norm, theta is in deg

  // Euler angle are given in degrees
  quaternion_double euler_deg_to_quaternion_double(double a,double b,double c);
  void quaternion_double_to_euler_deg(const quaternion_double & q,double & phi,double & theta, double & psi);

  struct int2 {
    int i,j;
    int2(int i_,int j_):i(i_),j(j_) {}
    int2(): i(0),j(0) {}
  };

  inline bool operator < (const int2 & a,const int2 & b){ if (a.i!=b.i) return a.i<b.i; return a.j<b.j;}
  inline bool operator == (const int2 & a,const int2 & b){ return a.i==b.i && a.j==b.j;}

  struct int2_double2 {
    int i,j;
    double arg,norm;
  };
  inline bool operator < (const int2_double2 & a,const int2_double2 & b){ if (a.arg!=b.arg) return a.arg<b.arg; return a.norm<b.norm;}

#define giac3d_default_upcolor 65535
#define giac3d_default_downcolor 12345
#define giac3d_default_downupcolor 18432 // 12297
#define giac3d_default_downdowncolor 22539

  enum {
	FL_PUSH=0,
	FL_MOVE=1,
	FL_DRAG=2,
	FL_RELEASE=3,
	FL_KEYBOARD=4,
  };
  
  giac::gen add_attributs(const giac::gen & g,int couleur_,const giac::context *) ;

  class Graph2d{
  public:
    double window_xmin,window_xmax,window_ymin,window_ymax,window_zmin,window_zmax,
      x_scale,y_scale,z_scale,x_tick,y_tick,z_tick;
    //double theta_x,theta_y,theta_z;
    quaternion_double q;
    double transform[16],invtransform[16];
    // only 12 used, last line [0,0,0,1], usual matrices, not transposed
    int display_mode,show_axes,show_edges,show_names,labelsize,lcdz,default_upcolor,default_downcolor,default_downupcolor,default_downdowncolor;
    short int precision,diffusionz,diffusionz_limit;
    bool is3d,doprecise,hide2nd,interval,solid3d,must_redraw;
    int tracemode;
    // bit0=(x,y), bit1=tangent(x',y'), m=pente (ou singulier),
    // bit2=normal(-y',x'), bit3=osculateur, R_courbure
    double Ai,Aj,Bi,Bj,Ci,Cj,Di,Dj,Ei,Ej,Fi,Fj,Gi,Gj,Hi,Hj; // visualization cube coordinates
    std::vector< std::vector< std::vector<float3d> > > surfacev;
    std::vector<double3> plan_pointv; // point in plan 
    std::vector<double3> plan_abcv; // plan equation z=a*x+b*y+c
    std::vector<bool> plan_filled;
    std::vector<double3> sphere_centerv;
    std::vector<double> sphere_radiusv;
    giac::vecteur sphere_quadraticv; // matrix of the transformed quad. form
    std::vector<bool> sphere_isclipped;
    std::vector< std::vector<double3> > polyedrev;
    std::vector<double3> polyedre_abcv;
    std::vector<double> polyedre_xyminmax;
    std::vector<bool> polyedre_faceisclipped,polyedre_filled;
    std::vector<double3> linev; // 2 double3 per object
    std::vector<short> linetypev;
    std::vector<const char *> lines; // legende
    std::vector< std::vector<double3> > curvev;
    std::vector<double3> pointv; 
    std::vector<const char *> points; // legende
    std::vector<int4> hyp_color,plan_color,sphere_color,polyedre_color,line_color,curve_color,point_color;
    giac::gen g; // concatenation of plot_instructions, trace_instructions...
    const giac::context * contextptr;
    /* geometry data */
    double current_i,current_j;
    int mode=0; // 0 pointer, 1 1-arg, 2 2-args, etc.
    // plot_tmp=function_tmp(args_tmp) or function_final(args_tmp)
    // depends whether args.tmp.size()==mode
    giac::gen function_tmp,function_final,args_push; 
    giac::vecteur args_tmp; // WARNING should only contain numeric value
    unsigned args_tmp_push_size;
    std::vector<std::string> args_help;
    std::string title,x_axis_name,x_axis_unit,y_axis_name,y_axis_unit,z_axis_name,z_axis_unit,fcnfield,fcnvars;
    int npixels; // max # of pixels distance for click
    giac::vecteur plot_instructions,symbolic_instructions,animation_instructions,trace_instructions;
    double animation_dt; // rate for animated plot
    bool paused;
    double animation_last; // clock value at last display
    int animation_instructions_pos;
    int rotanim_type,rotanim_danim,rotanim_nstep;
    double rotanim_rx,rotanim_ry,rotanim_rz,rotanim_tstep;
    int couleur; // used for new point creation in geometry
    bool approx; // exact or approx click mouse?
    std::vector<int> selected; // all items selected in plot_instructions
    giac::gen drag_original_value,drag_name;
    int hp_pos; // Position in hp for modification
    xcas::textArea * hp; // null pointer if normal graph (not geometry)
    giac::gen title_tmp,plot_tmp;
    std::string modestr;
    double push_depth,current_depth;
    int push_i,push_j,cursor_point_type; // position of mouse push/drag
    bool pushed=false,moving=false,moving_frame=false,in_area=true;
    bool moving_param; double param_orig,param_value,param_min,param_max,param_step;
    int nparams;
    int tracemode_n; double tracemode_i; string tracemode_add; giac::vecteur tracemode_disp; double tracemode_mark;
    /* end geometry data */
    giac::vecteur param(double d) const;
    void adjust_cursor_point_type();
    void autoname_plus_plus();
    void do_handle(const giac::gen & g);
    void redraw() { must_redraw=true; }
    void geometry_round(double x,double y,double z,double eps,giac::gen & tmp,const giac::context *) ;
    giac::gen geometry_round(double x,double y,double z,double eps,giac::gen & original,int & pos,bool selectfirstlevel=false,bool setscroller=false);
    giac::vecteur selection2vecteur(const std::vector<int> & v);
    void set_mode(const giac::gen & f_tmp,const giac::gen & f_final,int m,const std::string & help);
    void invert_tracemode();
    void tracemode_set(int operation=0); // operation==1 if user is setting the value of t on a parametric curve, operation==2 for root, operation==3 for extremum, operation==4 mark current position, operation=5 for area
    void add_entry(int pos);
    double find_eps() const;
    void find_xyz(double i,double j,double k,double & x,double & y,double & z) const;
    void set_gen_value(int n,const giac::gen & g,bool exec=true); // set n-th entry value
    int geo_handle(int event,int key);
    int ui();
    int ui_(); // ui() without the catch of the errors (exceptions: wasm)
    void curve_infos();
    void init_tracemode();
    giac::vecteur selected_names(bool allobjects,bool withdef) const;
    void find_title_plot(giac::gen & title_tmp,giac::gen & plot_tmp);
    void draw_decorations(const giac::gen & title_tmp);
    bool find_dxdy(double & dx, double & dy) const;
    void find_xy(double i,double j,double & x,double & y) const ;    
    void round_xy(double & x, double & y) const;
    void eval(int start=0); // eval symbolic_instructions to plot_instructions
    void update_g(); // geometry: plot_instructions, trace/animation -> g
    giac::vecteur get_current_animation() const;
    bool findij(const giac::gen & e0,double x_scale,double y_scale,double & i0,double & j0,const giac::context * ) const;
    void xyz2ij(const double3 & d,int &i,int &j) const; // d not transformed
    void xyz2ij(const double3 & d,double &i,double &j) const; // d not transformed
    void xyz2ij(const double3 & d,double &i,double &j,double3 & d3) const; // d not transformed, d3 is
    void XYZ2ij(const double3 & d,int &i,int &j) const; // d is transformed
    void addpolyg(vector<int2> & polyg,double x,double y,double z,int2 & IJmin) const ;
    void adddepth(vector<int2> & polyg,const double3 &A,const double3 &B,int2 & IJmin) const;
    void update_scales();
    void update();
    void update_rotation(); // update grot
    void zoomx(double d,bool round=false,bool doupdate=true);
    void zoomy(double d,bool round=false,bool doupdate=true);
    void zoomz(double d,bool round=false,bool doupdate=true);
    void zoom(double d,bool doupdate=true);
    void left(double d);
    void right(double d);
    void up(double d);
    void down(double d);
    void z_up(double d);
    void z_down(double d);
    void autoscale(bool fullview=false,bool doupdate=true);
    void orthonormalize(bool doupdate=true);
    void draw();
    // the size of the drawing (2D): the screen, or view_w x view_h (the thumbnail of the history,
    // drawn at its size: displaygraph_)
    int view_w=0,view_h=0;
    int pix_w() const { return view_w?view_w:LCD_WIDTH_PX; }
#ifdef HPG2
    // (the status bar's 18 px are in LCD_HEIGHT_PX: the drawing below them, not under the screen,
    // the keyboard of the simulators)
    int pix_h() const { return view_h?view_h:LCD_HEIGHT_PX-18; }
#else
    int pix_h() const { return view_h?view_h:LCD_HEIGHT_PX-STATUS_AREA_PX; }
#endif
    bool glsurface(int w,int h,int lcdz,const giac::context*,int upcolor,int downcolor,int downupcolor,int downdowncolor) ;
    Graph2d(const giac::gen & g_,const giac::context * );
  };

  extern Graph2d * geoptr;
  
  struct Turtle {
    void draw();
#ifdef TURTLETAB
    giac::logo_turtle * turtleptr;
#else
    std::vector<giac::logo_turtle> * turtleptr;
#endif
    int turtlex,turtley; // Turtle translate
    double turtlezoom; // Zoom factor for turtle screen
    short int maillage=0; // 0 (none), 1 (square), 2 (triangle), bit3 used for printing
    short int speed=0;
  };
  
  int run(const char * s,int do_logo_graph_eqw,const giac::context * contextptr);
  int displaygraph(const giac::gen & ge, const giac::gen & gs,const giac::context * contextptr); // ge evaled, gs instruction
  int displaylogo();
  giac::gen eqw(const giac::gen & ge,bool editable,const giac::context * contextptr);
  void print(int &X,int&Y,const char * buf,int color,bool revert,bool fake,bool minimini);

  void save_session(const giac::context * ,int offon=0);
#if 1
#define MAX_FILENAME_SIZE 270
  bool QRdisp(const char * text,const char *msg);
  void doc_show(const std::string & url,const std::string & name); // the help of a command: the browser, or its QR code
  // if qr!=0 compute the link, if qr==-1 do not display qrcode but update mail link
  bool save_console_state_smem(const char * filename,bool xwaspy,int qr,const giac::context *);
  bool load_console_state_smem(const char * filename,const giac::context *);

  struct DISPBOX {
    int     left;
    int     top;
    int     right;
    int     bottom;
    unsigned char mode;
  } ;

  enum CONSOLE_RETURN_VAL {
			   CONSOLE_NEW_LINE_SET = 1,
			   CONSOLE_SUCCEEDED = 0,
			   CONSOLE_MEM_ERR = -1,
			   CONSOLE_ARG_ERR = -2,
			   CONSOLE_NO_EVENT = -3,
  };

  enum CONSOLE_CURSOR_DIRECTION{
				CURSOR_UP,
				CURSOR_DOWN,
				CURSOR_LEFT,
				CURSOR_RIGHT,
				CURSOR_SHIFT_LEFT,
				CURSOR_SHIFT_RIGHT,
				CURSOR_ALPHA_UP,
				CURSOR_ALPHA_DOWN,
  };

  enum CONSOLE_LINE_TYPE{
			 LINE_TYPE_INPUT=0,
			 LINE_TYPE_OUTPUT=1,
			 LINE_TYPE_CONT=2 // continuation row of a line drawn in 2D (Console_Disp), its text "\x01"
  };

  enum CONSOLE_CASE{
		    LOWER_CASE,
		    UPPER_CASE
  };

  enum CONSOLE_SCREEN_SPEC
    {			    
#ifdef NSPIRE_NEWLIB
     _LINE_MAX = 128,
     COL_DISP_MAX = 32,
#else
     _LINE_MAX = 48,
#ifdef NUMWORKS
     COL_DISP_MAX = 30,//32
#elif defined HPG1 || defined HPG2
     COL_DISP_MAX = 35, // 40,//32
#else // HP39
     COL_DISP_MAX = 35,//21  //!!!!!!! 21     
#endif
#endif
#ifdef HP39
     LINE_DISP_MAX = 7,      //!!!!!!!  7
#else     
     LINE_DISP_MAX = 11,
#endif
     EDIT_LINE_MAX = 2048,
     EDIT_LINE_ALLOC = 4096, // the edit line's buffer: a 3D graph's thumbnail (its text: EDIT_LINE_MAX)
  };
#if defined HPG2 && !defined TARGET_ARM // simulators: more lines when the virtual keyboard is hidden
#undef LINE_DISP_MAX
#define LINE_DISP_MAX (11+(sdk_lcd_height-240)/18) // sdk_lcd_height: 240 or more (k_csdk.c)
#undef COL_DISP_MAX // more columns on a wider screen (--width): about 9 pixels per char
#define COL_DISP_MAX (35+(sdk_lcd_width-320)/9)
#endif
  
  struct console_line {
    char *str;
    short int readonly;
    short int type;
    int start_col;
    int disp_len;
  };

  struct FMenu{
    char* name;
    char** str;
    unsigned char count;
  };

  struct location{
    int x;
    int y;
  };

#define MAX_FMENU_ITEMS 8
#ifdef HP39
#define FMENU_TITLE_LENGHT 8
#else
#define FMENU_TITLE_LENGHT 4
#endif
  
#define is_wchar(c) ((c == 0x7F) || (c == 0xF7) || (c == 0xF9) || (c == 0xE5) || (c == 0xE6) || (c == 0xE7))
#ifndef HP39
#define printf(s) Console_Output((const char *)s);
#endif

  int Console_DelStr(char *str, int end_pos, int n);
  int Console_InsStr(char *dest, const char *src, int disp_pos);
  int Console_GetActualPos(const char *str, int disp_pos);
  int Console_GetDispLen(const char *str);
  int Console_MoveCursor(int direction);
  int Console_Input(const char *str);
  int Console_Output(const char *str);
  void Console_Clear_EditLine();
  int Console_NewLine(int pre_line_type, int pre_line_readonly);
  // a new history line from the edit line, of type type, followed by its continuation rows
  // when it is drawn in 2D (inputs, results); Console_NewLine's return value
  int console_newline2d(int type);
  void console_relayout(); // the history laid out again (mi_hist2d changed, a session loaded)
  // the result line becomes thumbnail th (mi_thumb_capture) with the command cmd as its text
  void console_output_thumb(const char * cmd,const char * th);
  // the text of history line s (a thumbnail: its command), malloc'ed
  char * console_line_text(const char * s);
  extern bool mi_graph_thumb_req; // a thumbnail of the graph for the history (check_do_graph)
  extern char * mi_graph_thumb;
  int Console_Backspace(const giac::context *);
  int Console_GetKey(const giac::context *);
  int Console_Init(const giac::context *);
  void Console_Free();
  int Console_Disp(int redraw_mode,const giac::context*ptr);
  int Console_FMenu(int key,const giac::context *);
  extern char menu_f1[8],menu_f2[8],menu_f3[8],menu_f4[8],menu_f5[8],menu_f6[8];
  const char * console_menu(int key,char* cfg,int active_app);
  void Console_FMenu_Init(const giac::context *);
  const char * Console_Draw_FMenu(int key, struct FMenu* menu,char * cfg_,int active_app);
  char *Console_Make_Entry(const char* str);
  char *Console_GetLine(const giac::context *);
  char* Console_GetEditLine();
  void dConsolePut(const char *);
  void dConsolePutChar(const char );
#ifndef BW
  void dConsoleRedraw(void);
#endif
  extern int dconsole_mode;
  extern int console_changed; // 1 if something new in history
  extern char session_filename[MAX_FILENAME_SIZE+1];
  const char * input_matrix(bool list,const giac::context *);
  void warn_python(int python,bool autochange=false);
  // void draw_menu(int editor); // 0 console, 1 editor
  int get_set_session_setting(int value);
  void menu_setup(const giac::context *);
  int console_main(const giac::context *,const char * sessionname="session");
#endif
  int periodic_table(const char * & name,const char * & symbol,char * protons,char * nucleons,char * mass,char * electroneg);

  struct tableur {
    giac::matrice m,clip,undo;
    giac::gen var;
    int nrows,ncols;
    int cur_row,cur_col,disp_row_begin,disp_col_begin;
    int sel_row_begin,sel_col_begin;
    std::string cmdline,filename;
    int cmd_pos,cmd_row,cmd_col; // row/col of current cmdline, -1 if not active
    bool changed,recompute,matrix_fill_cells,movedown,keytooltip;
  } ;
  extern tableur * sheetptr;
  void fix_sheet(tableur & t,const giac::context *);
  std::string print_tableur(const tableur & t,const giac::context *);

  int check_do_graph(giac::gen & ge,const giac::gen & gs,int do_logo_graph_eqw,const giac::context *);
  int get_filename(char * filename,const char * extension);
  int find_color(const char * s,const giac::context *);
  void geosave(textArea * text,const giac::context *);
  int newgeo(const giac::context *);
  void cleargeo();
  int geoloop(Graph2d * geoptr);
  bool geoparse(textArea *text,const giac::context *);

#ifndef NO_NAMESPACE_XCAS
#if defined HPG1 || defined HPG2
  int wizard_command(std::string & cmd,const giac::context * contextptr); // the assistant (Tab, Help, Math menu): 1 if cmd made
  bool wizard_available(); // (not in the assistant already)
#endif
} // namespace xcas
#endif // ndef NO_NAMESPACE_XCAS

#ifdef BW
void dConsoleRedraw(void);
#endif

giac::gen sheet(const giac::context *); // in kadd.cc

// ---------------------------------------------------------------- the 2D editor and history
// (mathinput*.cc): the input line edited in 2D (MathPrint style), the history drawn in 2D
#define GEN_PRINT_BUFSIZE 1024 // the 2D editor's buffers
extern const giac::context * mi_contextptr; // the console's context (mathinput_eval.cc)
// s edited in place in the 2D editor (at least GEN_PRINT_BUFSIZE char), eval: its value; ge (a
// matrix, a list or a result) edited, sel: selected; true if accepted
bool mi_eqws(char * s,bool eval);
bool mi_eqw_matrix(giac::gen & ge,bool sel=false);
bool mi_eqw_new(giac::gen & ge,const char * text,int caret); // a new matrix: text with empty cells
bool mi_eqw_result(giac::gen & ge); // a result too large for the history: its first part selected
// the editor opened on an empty line with a key, or with a command (its template); s: the result
bool mi_edit_key(char * s,int cap,int key);
bool mi_edit(char * s,int cap,bool sel); // s edited (sel: all selected); true if accepted
bool mi_edit_at_key(char * s,int cap,int caret,int key); // the caret at caret, key (0: none) typed first
bool mi_edit_text(char * s,int cap,const char * text);
bool mi_python_mode(); // the console runs Python or JS: no 2D
extern int mi_shutdown; // the application was closed in the 2D editor: KEY_SHUTDOWN next
#ifndef KEY_SESSION_QR
#define KEY_SESSION_QR 31133 // k_csdk.h: the QR key of the virtual keyboard (HPG1: never sent)
#endif
#if defined HPG1 || defined HPG2
extern int mi_console_edit; // the 2D editor of the edit line of the console: Tab without help leaves it
extern int mi_pending_wizard; // set by the 2D editor: the console opens the assistant, the expression in its fields
bool mi_help_exists(const char * w); // kdisplay.cc: a help for the name w
#endif
#if defined HPG2
extern "C" int sdk_open_url(const char * url,const char * label); // k_csdk.c: the browser, 0 if none
extern "C" void displaymenu(const char * menu,int menubg); // k_csdk.c: the legends of F1..F6
extern "C" int sdk_run_worker(void (*fn)(void *),void * arg); // k_csdk.c: fn(arg) in a thread (native app, calculator), 1 if cancelled
#endif
#if defined HPG2 && !defined TARGET_ARM
#ifndef KEY_PASTE_PRGM
#define KEY_PASTE_PRGM 31131 // k_csdk.h: a program sent by the page of the web simulator
#endif
#define KEY_PASTE_CMDS 31132 // khicas_program_handler (kdisplay.cc): commands sent by the page, one per line
#ifndef KEY_PHOTO_OCR
#define KEY_PHOTO_OCR 31135 // k_csdk.h: the Photo key of the native app (console_photo_ocr)
#endif
extern "C" int (*sdk_ocr_images)(const char ** names,int max); // k_csdk.c
extern "C" int (*sdk_ocr_dir)(const char * dir,const char ** canon,const char ** names,int max); // k_csdk.c
extern "C" const char * (*sdk_ocr_file)(const char * filename);
extern "C" const unsigned char * (*sdk_ocr_image)(int * w,int * h);
extern "C" const char * (*sdk_ocr_rect)(int x0,int y0,int x1,int y1);
extern "C" void (*sdk_ocr_turn)(void);
// a PDF (the native app: pdfmath/native/khicas_pdf.cc): its number of pages (0: unreadable, the
// reason), page p described (glyphs, lines, formulas), the formula in a rectangle of page p
extern "C" int (*sdk_pdf_open)(const char * filename);
extern "C" const char * (*sdk_pdf_error)(void);
extern "C" const char * (*sdk_pdf_page)(int p);
extern "C" const char * (*sdk_pdf_rect)(int p,double x0,double y0,double x1,double y1);
extern "C" const char * (*sdk_file_dialog)(const char * title); // the file chooser of the system: "" cancelled, 0 none
extern "C" int sdk_file_pending; // (web) a file opened by the page (KEY_PHOTO_OCR): sdk_file_dialog gives its name
#ifndef KEY_SESSION_SHARE
#define KEY_SESSION_SHARE 31134 // k_csdk.h: shift QR, the link of the session shared
#endif
extern "C" int sdk_share_url(const char * title,const char * url); // k_csdk.c
extern bool session_share; // save: the link of the session shared (not its QR code)
extern int mi_pending_key; // several lines sent by the page while the 2D editor was open: for the console
#endif
extern bool mi_hist2d; // the history in 2D or as text (Config menu)
bool mi_symbol_glyph(const char * name,int x,int y,int adv,bool small); // mathinput_glue.cc: a greek letter, pi, oo drawn
void mi_release(); // mathinput.cc: the layout's work arrays freed (taken again when needed)
// rows of rowh pixels that history line s takes in 2D (at most maxrows); its drawing
int mi_hist_rows(const char * s,bool output,int rowh,int maxrows);
bool mi_hist_draw(const char * s,bool output,int top,int height,int ymin,int ymax,int scroll);
int mi_hist_hscroll(const char * s,bool output);
bool mi_hist_shows(const char * s,int rowh,int maxrows); // result s drawn in 2D in the history
bool mi_hist_row1(const char * s,bool output,int rowh); // history line s drawn in 2D on its row
// graph thumbnails in the history
bool mi_thumb_size(const char * s,int * w,int * h);
const char * mi_thumb_text(const char * s,int * len);
char * mi_thumb_capture();
char * mi_thumb_capture_rect(int w,int h); // a w x h graph at the top left, a pixel for a pixel
int mi_thumb_w(); // the size of the thumbnail of a 2D graph
int mi_thumb_h();
void mi_thumb_draw(const char * s,int x0,int y0,int ymin,int ymax);
/* ************************************************************
**************************************************************
***********************************************************  */


#ifndef NO_NAMESPACE_XCAS
namespace giac {
#endif // ndef NO_NAMESPACE_XCAS
  // back: number of char that should be deleted,
  // exec=0 or MENU_RETURN_SELECTION, KEY_CHAR_ANS or KEY_CTRL_EXE
  std::string help_insert(const char * cmdline,int & back,int exec,const giac::context *,bool warn=true);
  void copy_clipboard(const std::string & s,bool status);
  int chartab();

#define TEXT_MODE_NORMAL 0
#define TEXT_MODE_INVERT 1
#define MENUITEM_NORMAL 0
#define MENUITEM_CHECKBOX 1
#define MENUITEM_SEPARATOR 2
#define MENUITEM_VALUE_NONE 0
#define MENUITEM_VALUE_CHECKED 1
  struct MenuItem {
    char* text; // text to be shown on screen. mandatory, must be a valid pointer to a string.
    int token:20; // for syntax help on keywords not in the catalog
    int type:4=MENUITEM_NORMAL; // type of the menu item. use MENUITEM_* to set this
    int value:4=MENUITEM_VALUE_NONE; // value of the menu item. For example, if type is MENUITEM_CHECKBOX and the checkbox is checked, the value of this var will be MENUITEM_VALUE_CHECKED
    int isselected:4=0; // for file browsers and other multi-select screens, this will show an arrow before the item
    short int isfolder=0; // for file browsers, this will signal the item is a folder
    signed char color=::giac::_BLACK; // color of the menu item (use TEXT_COLOR_* to define)
    // The following two settings require the menu type to be set to MENUTYPE_MULTISELECT
#if 0
    signed char icon=-1; //for file browsers, to show a file icon. -1 shows no icon (default)
#endif
    MenuItem():token(0),type(MENUITEM_NORMAL),value(MENUITEM_VALUE_NONE),isselected(0),isfolder(0),color(::giac::_BLACK) {}
  } ;

  typedef struct
  {
    unsigned short data[0x12*0x18];
  } MenuItemIcon;

#define MENUTYPE_NORMAL 0
#define MENUTYPE_MULTISELECT 1
#define MENUTYPE_INSTANT_RETURN 2 // this type of menu insantly returns even if user hasn't selected an option (allows for e.g. redrawing the GUI behind it). if user hasn't exited or selected an option, menu will return MENU_RETURN_INSTANT
#define MENUTYPE_NO_KEY_HANDLING 3 //this type of menu doesn't handle any keys, only draws.
#define MENUTYPE_FKEYS 4 // returns GetKey value of a Fkey when one is pressed
#define MENUTYPE_NO_NUMBER 5
  typedef struct {
    char* statusText = NULL; // text to be shown on the status bar, may be empty
    char* title = NULL; // title to be shown on the first line if not null
    char* subtitle = NULL;
    int titleColor=::giac::_BLUE; //color of the title
    char* nodatamsg; // message to show when there are no menu items to display
    int startX=1; //X where to start drawing the menu. NOTE this is not absolute pixel coordinates but rather character coordinates
    int startY=0; //Y where to start drawing the menu. NOTE this is not absolute pixel coordinates but rather character coordinates
#if defined HPG2 && !defined TARGET_ARM
    int width=(LCD_WIDTH_PX-20)/10; // 30 chars on 320 pixels, more on a wider screen (simulators, --width)
#else
    int width=30; // NOTE this is not absolute pixel coordinates but rather character coordinates
#endif
#ifdef HP39
    int height=8;
#else
    int height=12; // NOTE this is not absolute pixel coordinates but rather character coordinates
#endif
    int scrollbar=1; // 1 to show scrollbar, 0 to not show it.
    int scrollout=0; // whether the scrollbar goes out of the menu area (1) or it overlaps some of the menu area (0)
    int numitems; // number of items in menu
    int type=MENUTYPE_NORMAL; // set to MENUTYPE_* .
    int selection=1; // currently selected item. starts counting at 1
    int scroll=0; // current scrolling position
    int fkeypage=0; // for MULTISELECT menu if it should allow file selecting and show the fkey label
    int numselitems=0; // number of selected items
    int returnOnInfiniteScrolling=0; //whether the menu should return when user reaches the last item and presses the down key (or the first item and presses the up key)
    int darken=0; // for dark theme on homeGUI menus
    int miniMiniTitle=0; // if true, title will be drawn in minimini. for calendar week view
    int pBaRtR=0; //preserve Background And Return To Redraw. Rarely used
    MenuItem* items; // items in menu
  } Menu;

#define MENU_RETURN_EXIT 0
#define MENU_RETURN_SELECTION 1
#define MENU_RETURN_INSTANT 2
#define MENU_RETURN_SCROLLING 3 //for returnOnInfiniteScrolling

  typedef struct {
    const char* name;
    const char* insert;
    const char* desc;
    const char * example;
    const char * example2;
    unsigned int category;
  } catalogFunc;

  void aide2catalogFunc(const giac::aide & a,catalogFunc & c);

  giac::gen select_var(const giac::context * contextptr);
  const char * keytostring(int key,int keyflag,bool py,const giac::context * contextptr);
  void insert(std::string & s,int pos,const char * add);
  
  int showCatalog(char* insertText,int preselect,int menupos=0,const giac::context * contextptr=0);
  int doMenu(Menu* menu, MenuItemIcon* icontable=NULL);
  void reset_alpha();
  // category=0 for CATALOG, 1 for OPTN
  // returns 0 on exit, 1 on success
  int doCatalogMenu(char* insertText, const char* title, int category,const giac::context * contextptr);
#ifdef NUMWORKS_SLOTB
#define shortcuts_fr_string shortcuts_en_string
#else
  extern const char shortcuts_fr_string[];
#endif
  extern const char shortcuts_en_string[];
  extern const char apropos_fr_string[];
  extern const char apropos_en_string[];
  void init_locale();

  gen _efface_logo(const gen & g,GIAC_CONTEXT);
  gen turtle_state(const giac::context * contextptr);
  int inputline(const char * msg1,const char * msg2,std::string & s,bool numeric,int ypos,const giac::context *contextptr);
  extern logo_turtle * turtleptr;
  bool inputdouble(const char * msg1,double & d,const giac::context *contextptr);
#ifndef BW
  bool do_confirm(const char * s);
  int confirm(const char * msg1,const char * msg2,bool acexit=false,int y=40);
  bool confirm_overwrite();
  void invalid_varname();
#endif

#ifndef NO_NAMESPACE_XCAS
} // namespace giac
#endif // ndef NO_NAMESPACE_XCAS

#ifndef BW
#ifdef HP39
#define COLOR_CYAN   90
#define COLOR_RED    68
#define COLOR_GREEN  68
#define COLOR_WHITE  255
#define COLOR_BLACK  0
#else
#define COLOR_BLACK ::giac::_BLACK
#define COLOR_RED ::giac::_RED
#define COLOR_GREEN ::giac::_GREEN
#define COLOR_CYAN ::giac::_CYAN
#define COLOR_WHITE ::giac::_WHITE
#endif
#define COLOR_BLUE ::giac::_BLUE
#define COLOR_YELLOW ::giac::_YELLOW
#define COLOR_MAGENTA ::giac::_MAGENTA
#define COLOR_YELLOWDARK 64934
#define COLOR_BROWN 65000
#define TEXT_COLOR_BLACK ::giac::_BLACK
#define TEXT_COLOR_RED ::giac::_RED
#define TEXT_COLOR_GREEN ::giac::_GREEN
#define TEXT_COLOR_CYAN ::giac::_CYAN
#define TEXT_COLOR_BLUE ::giac::_BLUE
#define TEXT_COLOR_YELLOW ::giac::_YELLOW
#define TEXT_COLOR_WHITE ::giac::_WHITE
#define TEXT_COLOR_MAGENTA ::giac::_MAGENTA
#endif

#endif // _KDISPLAY_H
#endif
