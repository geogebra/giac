// -*- mode:C++ ; compile-command: "g++-3.4 -I.. -g -c risch.cc -DHAVE_CONFIG_H -DIN_GIAC" -*-
#include "giacPCH.h"
/*
 *  Copyright (C) 2003,14 B. Parisse, Institut Fourier, 38402 St Martin d'Heres
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <http://www.gnu.org/licenses/>.
 */
using namespace std;
#include <stdexcept>
#include "vector.h"
#include <cmath>
#include <cstdlib>
#include "sym2poly.h"
#include "usual.h"
#include "intg.h"
#include "subst.h"
#include "derive.h"
#include "lin.h"
#include "vecteur.h"
#include "gausspol.h"
#include "plot.h"
#include "prog.h"
#include "modpoly.h"
#include "series.h"
#include "tex.h"
#include "ifactor.h"
#include "risch.h"
#include "misc.h"
#include "giacintl.h"

#ifndef NO_NAMESPACE_GIAC
namespace giac {
#endif // ndef NO_NAMESPACE_GIAC

  static bool in_risch(const gen & e,const identificateur & x,const vecteur & v,const gen & allowed_lnarg,gen & prim,gen & lncoeff,gen & remains_to_integrate,GIAC_CONTEXT);
  static bool risch_poly_part(const vecteur & e,int shift,const identificateur & x,const vecteur & v,const gen & allowed_lnarg,gen & prim,gen & lncoeff,gen & remains_to_integrate,GIAC_CONTEXT);
  static bool risch_desolve(const gen & f,const gen & g,const identificateur & x,const vecteur & v,gen & y,bool f_is_derivative,GIAC_CONTEXT);

  static gen ln_exp(const gen & g,GIAC_CONTEXT){
    if (g.is_symb_of_sommet(at_exp))
      return g._SYMBptr->feuille;
    return symbolic(at_ln,g);
  }

  static bool in_risch_tower(const identificateur & x,gen &g, vecteur & v,GIAC_CONTEXT){
    // ln(exp(...))-> ...
    vector<const unary_function_ptr *> vu;
    vu.push_back(at_ln); 
    vector <gen_op_context> vv;
    vv.push_back(ln_exp);
    g=ratnormal(subst(g,vu,vv,true,contextptr));
    v=rlvarx(g,x);
    if (v.size()>2){
      gen vs=tsimplify(v,contextptr);
      if (vs.type==_VECT && vs._VECTptr->size()==v.size()){
	vecteur vold,vnew;
	const vecteur & vsv=*vs._VECTptr;
	for (unsigned i=0;i<v.size();++i){
	  if (v[i]!=vsv[i]){
	    vold.push_back(v[i]);
	    vnew.push_back(vsv[i]);
	  }
	}
	if (!vold.empty()){
	  gen g2=subst(g,vold,vnew,false,contextptr);
	  g2=ratnormal(subst(g2,vu,vv,true,contextptr));
	  vecteur v2=rlvarx(g2,x);
	  if (v2.size()<v.size()){
	    bool ok2=true;
	    for (unsigned i=0;i<v2.size();++i){
	      if (v2[i]!=x && !v2[i].is_symb_of_sommet(at_exp) && !v2[i].is_symb_of_sommet(at_ln)){
		ok2=false;
		break;
	      }
	    }
	    if (ok2){
	      g=g2;
	      v=v2;
	    }
	  }
	}
      }
    }
    const_iterateur it=v.begin(),itend=v.end();
    for (;it!=itend;++it){
      if (*it==x)
	continue;
      if (!it->is_symb_of_sommet(at_exp) && (!it->is_symb_of_sommet(at_ln)) )
	return false;
    }
    reverse(v.begin(),v.end()); // most complex var at the beginning
    return true;
  }

  // returns true & the tower of extension if g is elementary 
  // false otherwise
  static bool risch_tower(const identificateur & x,gen &g, vecteur & v,GIAC_CONTEXT){
    g=pow2expln(g,x,contextptr);
    gen g0=g;
    vecteur v0;
    // find the simplest tower extension
    g=tsimplify(g,contextptr);
    bool b0=in_risch_tower(x,g0,v0,contextptr);
    bool b=in_risch_tower(x,g,v,contextptr);
    if (!b0)
      return b;
    if (!b)
      return b0;
    if (v0.size()<v.size()){
      g=g0;
      v=v0;
    }
    return true;
  }

  // Rewrite x-dependent subexpressions (e.g. exp(-x) vs exp(x)) into existing tower variables
  static void align_with_tower(gen & expr,const identificateur & x,const vecteur & tower,GIAC_CONTEXT){
    vecteur xv=lvarx(expr,x);
    bool has_extra=false;
    for (unsigned i=0;i<xv.size();++i){
      if (!equalposcomp(tower,xv[i])){
	has_extra=true;
	break;
      }
    }
    if (!has_extra)
      return;
    vecteur dYl(tower);
    lvar(expr,dYl);
    vecteur tmpv(tower);
    tmpv.push_back(expr);
    gen tmps=tsimplify(tmpv,contextptr);
    if (tmps.type==_VECT && tmps._VECTptr->size()==tmpv.size()){
      gen expr2=tmps._VECTptr->back();
      vecteur dYl2(tower);
      lvar(expr2,dYl2);
      if (dYl2.size()<dYl.size())
	expr=expr2;
    }
  }

  // Compute the derivative of a poly or fraction
  // The derivative wrt to x_i (i-th index) is the i-th element of v
  // The last element of v should normally be 1 (derivative of x)
  static fraction diff(const polynome & f,const vecteur & v){
    int s=int(v.size());
    if (f.dim<s)
      return fraction(gensizeerr(gettext("Risch diff dimension")));
    fraction res(zero);
    std::vector< monomial<gen> >::const_iterator it=f.coord.begin(),itend=f.coord.end();
    for (;it!=itend;++it){
      index_t i= it->index.iref();
      fraction tmp(zero);
      for (int n=0;n<s;++n){
	if (i[n]){
	  --i[n];
	  if (v[n].type==_FRAC)
	    tmp=tmp+gen(polynome(monomial<gen>(i[n]+1,i)))*(*v[n]._FRACptr);
	  else
	    tmp=tmp+fraction(gen(polynome(monomial<gen>(i[n]+1,i)))*v[n]);
	  ++i[n];
	}
      }
      res=res+it->value*tmp;
    }
    return res;
  }

  
  static polynome rothstein_trager_resultant(const polynome & num,const polynome & den,const vecteur & vl,polynome & p1,GIAC_CONTEXT){
    int s=num.dim;
    fraction denprime=diff(den,vl);
    if (is_undef(denprime.num)){
      return gen2poly(denprime.num,s);
    }
    p1=num*gen2poly(denprime.den,s);
    p1=p1.untrunc1();
    polynome p2(monomial<gen>(plus_one,1,s+1));
    p2=p2*gen2poly(denprime.num,s).untrunc1();
    p1=p1-p2;
    p2=den.untrunc1();
    // exchange var 1 (parameter t) and 2 (top tower variable)
    vector<int> i=transposition(0,1,s+1);
    p1.reorder(i);
    // Change sign of p1 if first coeff is negative
    if (!p1.coord.empty() && is_positive(-p1.coord.front().value,context0)) // ok
      p1=-p1;
    p2.reorder(i);
    polynome pres=Tresultant<gen>(p1,p2),pcontent(s);
    p1.reorder(i);
    return pres.trunc1(); // pres top var is the parameter t
  }

  /*
  fraction diff(const fraction & f,const vecteur & v){
    if (f.num.type!=_POLY){
      if (f.den.type!=_POLY)
	return zero;
      return -diff(*f.den._POLYptr,v)*fraction(f.num,f.den*f.den);
    }
    polynome & num = *f.num._POLYptr;
    if (f.den.type!=_POLY)
      return diff(*f.num._POLYptr,v)/f.num;
    polynome & den = *f.den._POLYptr;
    return diff(num,v)*f.den-diff(den,v)*fraction(f.num,f.den*f.den);
  }
  */

  // diff(n/d*exp(a*x))
  static bool diff(const polynome & n,const polynome & d,const gen & a,const vecteur & v,polynome & resn,polynome & resd){
    int s=n.dim;
    fraction nprime(diff(n,v)),dprime(diff(d,v));
    if (is_undef(nprime.num) || is_undef(dprime.num))
      return false;
    polynome nn(gen2polynome(nprime.num,s)),nd(gen2polynome(nprime.den,s));
    polynome dn(gen2polynome(dprime.num,s)),dd(gen2polynome(dprime.den,s));
    // ((n/d)*exp(a*x))'=(n'*d-d'*n)/d^2+a*n/d = (nn/nd*d-dn/dd*n)/d^2+a*n/d
    resn = nn*d*dd-dn*n*nd;
    resd = d*d*dd*nd;
    if (!is_zero(a)){
      // resn/resd + a*n/d = (resn*aden*d+resd*anum*n)/(d*resd)
      gen num,den;
      fxnd(a,num,den);
      polynome anum=gen2poly(num,resd.dim),aden=gen2poly(den,resd.dim);
      resn = resn*aden*d + resd*anum*n;
      resd = resd*d*aden;
    }
    simplify(resn,resd);
    return true;
  }


  static bool rischde_simplify(polynome & R,polynome & S, polynome & T){
    polynome lcmdeno=gcd(gcd(R,S),T);
    R=R/lcmdeno;
    S=S/lcmdeno;
    T=T/lcmdeno;
    // if gcd(R,S) does not divide T then there is no solution
    lcmdeno=gcd(R,S);
    return lcmdeno.lexsorted_degree()==0;
  }

  static bool spde_x(const polynome & S0,const polynome & R0,const polynome & T0,const vecteur & vdiff,polynome & N1,polynome & N2){ // Solve S*N+R*N'=T, R constant poly
    if (T0.coord.empty()){
      N1=T0;
      N2=gen2poly(plus_one,T0.dim);
      return true;
    }
    if (S0.coord.empty())
      return false;
    gen con=gcd(Tcontent(S0),gcd(Tcontent(R0),Tcontent(T0)));
    if (is_zero(con))
      return false;
    polynome S(S0/con),R(R0/con),T(T0/con);
    int s=T.dim;
    if (T.coord.empty()){
      N1=T;
      N2=gen2poly(plus_one,s);
      return true;
    }
    if (T.lexsorted_degree()<S.lexsorted_degree())
      return false;
    polynome quo(s),rem(s),a(s);
    T.TPseudoDivRem(S,quo,rem,a); 
    // a*T=quo*S+rem -> quo/a is the quotient T/S, 
    // it has the same high degree polynomial part as N
    // We set N=quo/a+ M, where M satisfies
    // S*M+R*M'=T-S*(quo/a)-R*(quo/a)'
    // or a*dNden*(S*M+R*M')= a*dNden*(T-S*(quo/a)-R*(quo/a)')
    // Let R*(quo/a)'=dNnum/dNden
    // newS=a*dNden*S, newR=a*dNden*R, newT=a*dNden*T-S*quo*dNden-a*dNnum
    fraction quo_a=fraction(quo,a).normal();
    // fraction dN(diff(quo,vdiff)/a-(diff(a,vdiff)*quo)/(a*a));
    fraction tmp1(diff(quo,vdiff));
    tmp1.den=gen(a)*tmp1.den;
    fraction tmp2(diff(a,vdiff));
    if (is_undef(tmp1.num) || is_undef(tmp2.num))
      return false;
    tmp2.num=tmp2.num*gen(quo);
    tmp2.den=tmp2.den*gen(a*a);
    fraction dN((tmp1-tmp2).normal());
    polynome dNnum(R*gen2poly(dN.num,s)),dNden(gen2poly(dN.den,s));
    polynome newT(T*dNden*a-quo*S*dNden-a*dNnum);
    if (!spde_x(a*dNden*S,a*dNden*R,newT,vdiff,N1,N2))
      return false;
    // M=N1/N2 hence N=quo/a+M=quo/a+N1/N2
    fraction Nres=quo_a+fraction(N1,N2);
    N1=gen2poly(Nres.num,s);
    N2=gen2poly(Nres.den,s);
    return true;
  }

  static bool SPDE(const polynome &R0,const polynome & S0,const polynome & T0,const identificateur & x,const vecteur & v,const vecteur & vdiff,const vecteur & lv,int ydeg, gen & prim,GIAC_CONTEXT){
    //if (ydeg>16) return false;
    // SPDE algorithm to reduce R to a constant polynomial wrt to Z
    // this will also reduce ydeg, initial equation is  Ry'+Sy=T
    // Principe: if degree(R)>0, find U and V s.t. RU+SV=cT and deg(V)<deg(R)
    // Then y = V/c + R*z and y'=U/c - S*z
    // hence (V/c)'+Rz'+R'z=U/c-S*z -> R z' + (R' + S) z = U/c - (V/c)'
    if (T0.coord.empty()){
      prim=zero;
      return true;
    }
    polynome R(R0),S(S0),T(T0);
    int s=int(lv.size());
    if (ydeg<0 || !rischde_simplify(R,S,T))
      return false;
    int r=R.lexsorted_degree();
    if (R.lexsorted_degree()){
      polynome U(s),V(s),c(s);
      // U,V / R*U+S*V=c*T, c cst wrt main var, degV<degR
      // R z' + (R' + S) z = U/c - (V/c)'
      Tabcuv<gen>(S,R,T,V,U,c); 
      fraction dR(diff(R,vdiff)),dV(diff(V,vdiff));
      if (is_undef(dR.num)||is_undef(dV.num))
	return false;
      dV.den=dV.den*gen(c);
      fraction tmpfrac=fraction(V,c*c)*diff(c,vdiff);
      if (is_undef(tmpfrac.num))
	return false;
      dV=dV-tmpfrac; // now dV=(V/c)'
      polynome dRnum(gen2poly(dR.num,s)),dRden(gen2poly(dR.den,s)),dVnum(gen2poly(dV.num,s)),dVden(gen2poly(dV.den,s));
      polynome newR(c*R*dRden*dVden),newS((S*dRden+dRnum)*c*dVden),newT((U*dVden-dVnum*c)*dRden);
      ydeg=ydeg-r;
      if(!SPDE(newR,newS,newT,x,v,vdiff,lv,ydeg,prim,contextptr))
	return false;
      prim=r2sym(R,lv,contextptr)*prim+r2sym(V,lv,contextptr)/r2sym(c,lv,contextptr);
      return true;
    }
    // degree(R)=0, Final resolution  
    gen Z=v.front();
    if (S.coord.empty()){ // solve R*y'=T -> polynomial part in Z with no new logs
      vecteur lv1(lv.begin()+1,lv.end());
      vecteur t=polynome2poly1(T,1);
      t=*r2sym(t,lv1,contextptr)._VECTptr;
      gen rr=r2sym(R,lv,contextptr);
      t=divvecteur(t,rr);
      gen lncoeff,remains;
      prim=zero;
      if (!risch_poly_part(t,0,x,v,plus_one,prim,lncoeff,remains,contextptr))
	return false;
      return is_zero(remains) && is_zero(lncoeff);
    }
    if (Z==x || S.lexsorted_degree()){ // S*N+R*N'=T
      polynome N1,N2;
      if (!spde_x(S,R,T,vdiff,N1,N2))
	return false;
      prim=r2sym(N1,lv,contextptr)/r2sym(N2,lv,contextptr);
      return true;
    }
    vecteur v1(v.begin()+1,v.end());
    vecteur lv1(lv.begin()+1,lv.end());
    vecteur t=polynome2poly1(T,1);
    t=*r2sym(t,lv1,contextptr)._VECTptr;
    gen rr=r2sym(R,lv,contextptr);
    t=divvecteur(t,rr);
    // for each power solve a risch de with 1 less var
    if (ydeg<signed(t.size())-1 || Z.type!=_SYMB)
      return false;
    // t=mergevecteur(vecteur(ydeg-t.size()-1),t);
    gen z=Z._SYMBptr->feuille;
    gen dz=derive(z,x,contextptr);
    if (is_undef(dz))
      return false;
    gen b=r2sym(S,lv,contextptr)/rr;
    int tdeg=int(t.size())-1;
    gen previous,sol;
    bool ok; prim=0;
    for (int k=tdeg;k>=0;--k){
      if (Z.is_symb_of_sommet(at_exp))
	ok=risch_desolve(k*dz+b,t[tdeg-k],x,v1,sol,false,contextptr);
      else {
        gen tmp=t[tdeg-k]-(k+1)*previous*dz/z;
	ok=risch_desolve(b,tmp,x,v1,sol,false,contextptr);
      }
      if (!ok)
	return false;
      prim=prim+sol*pow(Z,k);
      previous=sol;
    }
    return true;
  }

  // solve y'+f*y=g in rational fraction of v
  // returns true and y or false
  static bool risch_desolve(const gen & f,const gen & g,const identificateur & x,const vecteur & v,gen & y,bool f_is_derivative,GIAC_CONTEXT){
    if (is_zero(g)){
      y=zero;
      return true;
    }
    gen Z=v.front();
    int s=int(v.size());
    vecteur lv(lvar(v));
    vecteur v1(v.begin()+1,v.end());
    vecteur vdiff(s);
    for (int i=0;i<s;++i){
      vdiff[i]=derive(v[i],x,contextptr);
      if (is_undef(vdiff[i]))
	return false;
      align_with_tower(vdiff[i],x,v,contextptr);
    }
    lvar(vdiff,lv);
    lvar(f,lv);
    lvar(g,lv);
    vecteur lv1(lv.begin()+1,lv.end());
    int ss=int(lv.size());
    for (int i=0;i<s;++i)
      vdiff[i]=sym2r(vdiff[i],lv,contextptr);
    // identificateur Zi(" Z");
    // gen Ze(Zi);
    // gen fZ=quotesubst(f,Z,Ze);
    fraction ff(sym2r(f,lv,contextptr));
    polynome fden(gen2poly(ff.den,ss)),fnum(gen2poly(ff.num,ss)),D(gen2poly(plus_one,ss));
    polynome fdenred(fden);
    // compute denominator of y
    fraction gg(sym2r(g,lv,contextptr));
    polynome gden(gen2poly(gg.den,ss)),gnum(gen2poly(gg.num,ss));
    if (fden.coord.empty() || gden.coord.empty())
      return false;
    polynome gdenred(gden);
    if (Z.is_symb_of_sommet(at_exp)){
      // if Z is an exp, eliminate it in fden/gden and compute Z in D
      int fdenv=fden.valuation(0),fnumv=fnum.valuation(0),gdenv=gden.valuation(0),gnumv=gnum.valuation(0);
      index_t ii(ss);
      ii[0]=-fdenv;
      fdenred=fdenred.shift(ii);
      ii[0]=-gdenv;
      gdenred=gdenred.shift(ii);
      int alpha=0,beta=fnumv-fdenv,gamma=gnumv-gdenv;
      bool check_exp_val_cancel=false;
      if (gamma<0){
	alpha=gamma;
	if (beta<=0){
	  if (beta!=0)
	    alpha=giacmin(0,gamma-beta);
	  else
	    check_exp_val_cancel=true;
	}
      }
      else if (beta==0)
	check_exp_val_cancel=true;
      if (check_exp_val_cancel && !fnum.coord.empty() && !fdenred.coord.empty()){
	// possible cancellation case depends on cst coeff of f: -f0 = y_alpha'/y_alpha + alpha*z'
	vecteur vtmp(polynome2poly1(fnum,1));
	gen f0=r2sym(vtmp.back(),lv1,contextptr);
	vtmp=polynome2poly1(fdenred,1);
	f0=f0/r2sym(vtmp.back(),lv1,contextptr);
	gen dz=derive(Z._SYMBptr->feuille,x,contextptr);
	if (!is_undef(dz) && !is_zero(dz)){
	  gen lnc=ratnormal(-f0/dz,contextptr);
	  if (lnc.type==_INT_)
	    alpha=giacmin(lnc.val,alpha);
	  else if (!v1.empty()){
	    gen prim,lnc2,remains;
	    if (in_risch(-f0,x,v1,zero,prim,lnc2,remains,contextptr) && is_zero(remains)){
	      gen W=tsimplify(exp(prim,contextptr),contextptr);
	      vecteur lv2(lv);
	      lvar(W,lv2);
	      if (lv2!=lv){
		W=tsimplify(_texpand(W,contextptr),contextptr);
		lv2=lv;
		lvar(W,lv2);
	      }
	      if (lv2==lv){
		fraction Wf(sym2r(W,lv,contextptr));
		polynome Wn(gen2poly(Wf.num,ss)),Wd(gen2poly(Wf.den,ss));
		if (!Wn.coord.empty() && !Wd.coord.empty()){
		  int n=Wn.lexsorted_degree()-Wd.lexsorted_degree();
		  alpha=giacmin(n,alpha);
		}
	      }
	    }
	  }
	}
      }
      D=polynome(monomial<gen>(plus_one,-alpha,1,ss)); // Z^(-alpha)
    }
    polynome D_res(gen2poly(plus_one,ss));
    if (!fdenred.coord.empty()){
      // Equation y'+fnum/fden *y=gnum/gden
      // Find simple (mult 1) factors of fdenred, fden=f1*f1cofact
      // write fnum/(f1*f1cofact)=1/c*(N1/f1cofact+N2/f1)
      polynome tmpy(fdenred.derivative()),tmpw(fdenred);
      polynome tmpc(simplify(tmpy,tmpw));
      tmpy=tmpy-tmpw.derivative();
      polynome f1=simplify(tmpw,tmpy);
      if (f1.lexsorted_degree()){
	polynome f1c(Tlgcd(f1));
	if (!f1c.coord.empty())
	  f1=f1/f1c;
	polynome f1cofact(fden/f1);
	polynome N1(ss),N2(ss),c(ss);
	Tabcuv<gen>(f1,f1cofact,fnum,N1,N2,c);
        // c*fnum=f1*N1+f1cofact*N2
        // fnum/fden=1/c*(N2/f1+N1/f1cofact)
	// find resultant_Z(N2-t f1' , f1)
	polynome p1(ss);
	polynome pres=rothstein_trager_resultant(N2,f1,vdiff,p1,contextptr);
	// for each positive integer residue of f at f1, multiply D_res by p^residue
	factorization vden;
	gen extra_div=1;
	factor(pres,N1,vden,false,false,false,1,extra_div);
	factorization::const_iterator f_it=vden.begin(),f_itend=vden.end();
	for (;f_it!=f_itend;++f_it){
	  int deg=f_it->fact.lexsorted_degree();
	  if (deg!=1)
	    continue;
	  // extract the root
	  vecteur vtmp=polynome2poly1(f_it->fact,1);
	  gen root=-r2sym(vtmp.back()/vtmp.front(),lv1,contextptr);
          gen cg=r2sym(c,lv,contextptr);
          gen residue=ratnormal(root/cg,contextptr);
	  if (residue.type==_INT_ && residue.val>0){
	    identificateur t(" t");
	    gen tmp1=r2sym(p1,mergevecteur(vecteur(1,t),lv),contextptr);
	    tmp1=subst(tmp1,t,root,false,contextptr);
	    polynome p1subst(gen2poly(sym2r(tmp1,lv,contextptr),ss));
	    p1subst=gcd(p1subst,f1);
	    if (p1subst.lexsorted_degree())
	      D_res=D_res*pow(p1subst,residue.val);
	  }
	}
      }
    }
    polynome c(gcd(fdenred,gdenred));
    polynome D_g(gcd(gdenred,gdenred.derivative())/gcd(c,c.derivative()));
    D=D*(D_res/gcd(D_res,D_g))*D_g;
    // y'+f*y=g -> let y=Y/D, y'+f*y=Y'/D+Y*(-D'/D^2+f/D)=(D*Y'+(f*D-D'))/D^2
    // new equation is R*Y'+S*Y=T, compute R=D,S=f*D-D',T=g*D^2
    fraction dD(diff(D,vdiff));
    if (is_undef(dD.num))
      return false;
    polynome dDnum(gen2poly(dD.num,ss)),dDden(gen2poly(dD.den,ss));
    // then multiply by the lcm of denominators of S and T
    // simplify by gcd of R, S, T
    polynome lcmdeno(gden*fden/gcd(gden,fden)*dDden);
    polynome R(D*lcmdeno),S(fnum*(lcmdeno/fden)*D-dDnum*(lcmdeno/dDden)),T(D*D*gnum*(lcmdeno/gden));
    if (!rischde_simplify(R,S,T))
      return false;
    int rd=R.coord.empty()?-1:R.lexsorted_degree();
    int sd=S.coord.empty()?-1:S.lexsorted_degree();
    int td=T.coord.empty()?-1:T.lexsorted_degree();
    polynome Rr(Tfirstcoeff<gen>(R)),Ss(Tfirstcoeff<gen>(S));
    // compute max possible degree of y: it depends on Z type
    int ydeg=td-sd;
    if (ydeg==0 && !S.coord.empty() && !T.coord.empty()){ // y might be a constant
      polynome Tt(Tfirstcoeff<gen>(T));
      polynome chk=Ss*T-Tt*S;
      if (chk.coord.empty()){
        gen ratio=r2sym(fraction(Tt,Ss).normal(),lv,contextptr);
        if (is_constant_wrt(ratio,x,contextptr)){
          y=ratio/r2sym(D,lv,contextptr);
          return true;
        }
      }
    }
    gen expshift=plus_one; // multiplicative change of variable
    if (Z==x){
      ydeg=td-giacmax(rd-1,sd);
      if (rd-1==sd && !Rr.coord.empty() && !Ss.coord.empty()){ // test whether -S_s/R_r is a positive integer
	gen n=-Ss.coord.front().value/Rr.coord.front().value;
	if (n.type==_INT_ && n.val>ydeg && (Ss+n*Rr).coord.empty())
	  ydeg=giacmax(ydeg,n.val);
      }
    }
    else {
      if (Z.type!=_SYMB)
	return false;
      gen z=Z._SYMBptr->feuille;
      if (Z.is_symb_of_sommet(at_exp)){
	ydeg=td-giacmax(rd,sd);
	if (rd==sd && !Rr.coord.empty() && !Ss.coord.empty()){ // test whether -S_s/R_r = y_n'/y_n + n*z'
	  gen dz=derive(z,x,contextptr);
	  gen ratio=ratnormal(-r2sym(Ss,lv,contextptr)/r2sym(Rr,lv,contextptr),contextptr);
	  if (!is_undef(dz) && !is_zero(dz)){
	    gen ncst=ratnormal(ratio/dz,contextptr);
	    if (ncst.type==_INT_)
	      ydeg=giacmax(ncst.val,ydeg);
	    else if (!v1.empty()){
	      gen lnc,prim,remains;
	      if (in_risch(ratio,x,v1,zero,prim,lnc,remains,contextptr) && is_zero(remains)){
		gen W=tsimplify(exp(prim,contextptr),contextptr);
		vecteur lv2(lv);
		lvar(W,lv2);
		if (lv2!=lv){
		  W=tsimplify(_texpand(W,contextptr),contextptr);
		  lv2=lv;
		  lvar(W,lv2);
		}
		if (lv2==lv){
		  fraction Wf(sym2r(W,lv,contextptr));
		  polynome Wn(gen2poly(Wf.num,ss)),Wd(gen2poly(Wf.den,ss));
		  if (!Wn.coord.empty() && !Wd.coord.empty()){
		    int n=Wn.lexsorted_degree()-Wd.lexsorted_degree();
		    ydeg=giacmax(n,ydeg);
		  }
		}
	      }
	    }
	  }
	}
      }
      else {
	// Z = ln(z): when rd == sd, test whether -S_s/R_r = u'/u for u in K(v1)
	if (rd==sd && !Rr.coord.empty() && !Ss.coord.empty() && !v1.empty()){
	  gen lnc,prim,remains,tmp=ratnormal(-r2sym(Ss,lv,contextptr)/r2sym(Rr,lv,contextptr),contextptr);
	  if (in_risch(tmp,x,v1,zero,prim,lnc,remains,contextptr) && is_zero(remains)){
	    prim=tsimplify(exp(prim,contextptr),contextptr);
	    vecteur lv2(lv);
	    lvar(prim,lv2);
	    if (lv2==lv){ // the exp is in K(v1), change variables Y = prim * Y_tilde
	      expshift=prim;
	      fraction expshiftf(sym2r(prim,lv,contextptr));
	      polynome expnum(gen2poly(expshiftf.num,ss)),expden(gen2poly(expshiftf.den,ss));
	      polynome Rold(R);
	      R=Rold*Rr*expnum;
	      S=(S*Rr-Rold*Ss)*expnum;
	      T=T*Rr*expden;
	      if (!rischde_simplify(R,S,T))
		return false;
	      rd=R.coord.empty()?-1:R.lexsorted_degree();
	      sd=S.coord.empty()?-1:S.lexsorted_degree();
	      td=T.coord.empty()?-1:T.lexsorted_degree();
	      Rr=Tfirstcoeff<gen>(R);
	      Ss=Tfirstcoeff<gen>(S);
	    }
	  }
	}
	// Bronstein Thm 6.2.1: if rd > sd, deg(Y) <= td - rd + 1;
	// if rd == sd + 1, also check constant-leading-coeff cancellation n = -S_s / (R_r * Z')
	if (rd>sd)
	  ydeg=td-rd+1;
	else
	  ydeg=td-sd;
	if (rd==sd+1 && !Rr.coord.empty() && !Ss.coord.empty()){
	  gen dZ=derive(Z,x,contextptr);
	  if (!is_undef(dZ) && !is_zero(dZ)){
	    gen ncst=ratnormal(-r2sym(Ss,lv,contextptr)/(r2sym(Rr,lv,contextptr)*dZ),contextptr);
	    if (ncst.type==_INT_ && ncst.val>ydeg)
	      ydeg=ncst.val;
	  }
	}
      }
    }
    bool ok=SPDE(R,S,T,x,v,vdiff,lv,ydeg,y,contextptr);
    y=ratnormal(y*expshift/r2sym(D,lv,contextptr),contextptr);
    return ok;
  }

  static pf<gen> hermite_reduce(const pf<gen> & p_cst,const gen & a,const vecteur & v_derivatives,const vecteur & lv,gen & prim,GIAC_CONTEXT){
    pf<gen> p(p_cst);
    if (p.mult<=0){
      prim=gensizeerr(gettext("risch.cc/hermite_reduce"));
      return p;
    }
    if (p.mult==1)
      return p_cst;
    gen expax=exp(r2sym(a,lv,contextptr)*lv.front(),contextptr);
    fraction pprime=diff(p.fact,v_derivatives);
    if (is_undef(pprime.num)){
      prim=pprime.num;
      return p;
    }
    int s=int(lv.size());
    polynome fprime=gen2poly(pprime.num,s),fprimeden=gen2poly(pprime.den,s);
    polynome d(s),u(s),v(s),C(s);
    polynome resnum(s),resden(plus_one,s),numtemp(s),dentemp(s);
    Tegcdpsr(fprime,p.fact,v,u,d); // f*u+f'.num*v=d
    polynome usave(u),vsave(v),pdensave(s);
    // reduce p.den to the cofactor
    p.den=p.den/pow(p.fact,p.mult);
    // now we are integrating p.num/(p.den*f^p.mult)
    while (p.mult>1){
      pdensave=p.den;
      Tegcdtoabcuv(fprime,p.fact,p.num,v,u,d,C); // f*u+f'.num*v=C*p.num
      v=v*fprimeden; // f*u+f'*v=C*p.num
      // p.num/(p.den*f^p.mult)=(f*u+f'*v)/(C*p.den*f^p.mult)
      p.mult--;
      // int(f'/f^(p.mult+1) * v/(C*p.den)*exp(a*x) ) 
      // = 1/p.mult*[-1/f^(p.mult)*v/(C*p.den)*exp(a*x) 
      //   + int(1/f^(p.mult)*(v/C*p.den*exp(a*x))')] 
      // update non integrated term
      if (!diff(v,C*p.den,a,v_derivatives,numtemp,dentemp)){
	prim=gensizeerr(gettext("risch.cc/hermite_reduce"));
	return p;
      }
      dentemp=dentemp*p.mult;
      Tfracadd<gen>(numtemp,dentemp,u,C*p.den,p.num,p.den);
      simplify(p.num,p.den);
      // update integrated term
      pdensave=-C*pdensave;
      TsimplifybyTlgcd(pdensave,v);
      pdensave=pdensave*pow(p.fact,p.mult)*p.mult;
      Tfracadd<gen>(resnum,resden,v,pdensave,numtemp,dentemp);
      resnum=numtemp;
      resden=dentemp;
      // finished?
      if (p.mult==1)
	break;
      // restore Bezout coeffs
      u=usave;
      v=vsave;
    }
    prim=prim+r2sym(resnum,lv,contextptr)/r2sym(resden,lv,contextptr)*expax;
    // restore the factor in p.den
    p.den=p.den*p.fact;
    return pf<gen>(p);
  }

  // int(exp(a*x)*coeff,x) where coeff is a rational fraction wrt x
  // polynomial part: recursive call of int
  // remaining part: reduce to square free denom by int by part
  // partial fraction decomp -> Ei
  // Ei with imaginary arguments -> Ei(i*t)=i*(-pi/2)+i*Si(x)+Ci(x)
  static bool integrate_ei(const gen & a,const gen & coeff,const identificateur & x,gen & prim,gen & remains_to_integrate,GIAC_CONTEXT){
    gen expax=exp(a*x,contextptr),ima,rea=re(a,contextptr);
    bool imaneg=false;
    if (is_zero(rea)){
      ima=im(a,contextptr);
      imaneg=is_positive(-ima,contextptr);
    }
    vecteur l(1,x);
    lvar(coeff,l);
    lvar(a,l);
    int s=int(l.size());
    vecteur l1(l.begin()+1,l.end());
    gen r=e2r(coeff,l,contextptr),ar=e2r(a,l,contextptr);
    // cout << "Int " << r << '\n';
    gen r_num,r_den;
    fxnd(r,r_num,r_den);
    if (r_num.type==_EXT)
      return false;
    polynome den(gen2poly(r_den,s)),num(gen2poly(r_num,s));
    if (den.coord.empty())
      return false;
    polynome p_content(lgcd(den));
    // Square-free factorization
    factorization vden(sqff(den/p_content)); 
    vector< pf<gen> > pfdecomp;
    polynome ipnum(s),ipden(s);
    gen ipshift;
    partfrac(num,den,vden,pfdecomp,ipnum,ipden);
    // int( ipnum/ipden*exp(a*x),x)
    int save=calc_mode(contextptr);
    calc_mode(0,contextptr);
    prim += _integrate(gen(makevecteur(expax*r2sym(ipnum,l,contextptr)/r2sym(ipden,l,contextptr),x),_SEQ__VECT),contextptr);
    calc_mode(save,contextptr);
    if (is_undef(prim)) return false;
    // Hermite reduction 
    vector< pf<gen> >::iterator it=pfdecomp.begin();
    vector< pf<gen> >::const_iterator itend=pfdecomp.end();
    for (;it!=itend;++it){
      pf<gen> tmp(*it);
      if (it->mult>1){
	vecteur vl(1,1);
	tmp=hermite_reduce(*it,ar,vl,l,prim,contextptr);
	if (is_undef(prim))
	  return false;
      }
      if (is_zero(tmp.num))
	continue;
      // ei part for it->num/it->den
      vecteur itnum=polynome2poly1(tmp.num,1);
      vecteur itden=derivative(polynome2poly1(tmp.den,1));
      factorization vden;
      gen extra_div=1;
      factor(tmp.fact,p_content,vden,false,true,true,1,extra_div); // complex+sqrt ok
      factorization::const_iterator f_it=vden.begin(),f_itend=vden.end();
      gen add_prim;
      bool ok=true;
      for (;f_it!=f_itend;++f_it){
	int deg=f_it->fact.lexsorted_degree();
	if (!deg)
	  continue;
	if (deg!=1){
	  ok=false;
	  remains_to_integrate=remains_to_integrate+expax*r2sym(tmp.num,l,contextptr)/r2sym(tmp.den,l,contextptr);
	  break;
	}
	// extract the root
	vecteur vtmp=polynome2poly1(f_it->fact,1);
	gen root=-vtmp.back()/vtmp.front();
	gen rootn=horner(itnum,root);
	gen rootd=horner(itden,root);
	root = r2sym(root,l1,contextptr);
	if (is_zero(im(root,contextptr)) && is_zero(rea)){
	  add_prim += (cos(ima*root,contextptr)+cst_i*sin(ima*root,contextptr))*(r2sym(rootn/rootd,l1,contextptr)*(symbolic(at_Ci,(imaneg?(-ima):ima)*(x-root))+(imaneg?(-cst_i):cst_i)*symbolic(at_Si,(imaneg?(-ima):ima)*(x-root))));
	}
	else
	  add_prim += r2sym(rootn/rootd,l1,contextptr)*exp(a*root,contextptr)*symbolic(at_Ei,a*(x-root));
      }
      if (ok)
	prim += add_prim;
    }
    return true;
  }

  // e is assumed to be a (generallized) poly wrt the top var of v
  // shift is 0 for a poly or the max Laurent exponent for a generallized poly
  static bool risch_poly_part(const vecteur & e,int shift,const identificateur & x,const vecteur & v,const gen & allowed_lnarg,gen & prim,gen & lncoeff,gen & remains_to_integrate,GIAC_CONTEXT){
    if (v.size()==1){ // the shift must be 1 for integration of a polynomial
      vecteur tmp=e;
      reverse(tmp.begin(),tmp.end());
      tmp=integrate(tmp,1);
      if (is_undef(tmp))
	return false;
      reverse(tmp.begin(),tmp.end());
      tmp.push_back(zero);
      prim=prim+symb_horner(tmp,x);
      return true;
    } 
    int s=int(e.size()); // degree is s-1
    vecteur v1(v.begin()+1,v.end());
    gen X=v.front();
    if (X.is_symb_of_sommet(at_ln)){
      gen dX=ratnormal(derive(X,x,contextptr),contextptr); // diff of log
      if (is_undef(dX))
	return false;
      align_with_tower(dX,x,v1,contextptr);
      // log extension
      vecteur eprim(s+1);
      gen lnc,remains;
      for (int j=s-1;j>0;--j){
	// eprim[s-j] ' =  e[s-1-j] - (j+1) eprim[s-j-1] * dX
	if (!in_risch(e[s-1-j]-(j+1)*eprim[s-1-j]*dX,x,v1,X._SYMBptr->feuille,eprim[s-j],lnc,remains,contextptr)){
	  remains_to_integrate=remains_to_integrate+symb_horner(e,X);
	  return false;
	}
	eprim[s-1-j]=eprim[s-1-j]+rdiv(lnc,j+1,contextptr);
      }
      gen prim_add;
      bool ok=in_risch(e[s-1]-eprim[s-1]*dX,x,v1,allowed_lnarg,prim_add,lnc,remains,contextptr);
      if (!is_zero(allowed_lnarg))
	lncoeff=lnc;
      prim=prim+prim_add+symb_horner(eprim,X);
      remains_to_integrate=remains_to_integrate+remains;
      return ok;
    }
    // exp extension: we have to solve a Risch diff equation for each power
    gen prim_add,remains;
    // exp extension
    vecteur eprim(s);
    if (!X.is_symb_of_sommet(at_exp))
      return false;
    gen dY=derive(X._SYMBptr->feuille,x,contextptr);
    if (is_undef(dY))
      return false;
    align_with_tower(dY,x,v1,contextptr);
    for (int j=s-1;j>=0;--j){
      if (j+shift==0){
	bool ok=in_risch(e[s-1-j],x,v1,allowed_lnarg,prim_add,lncoeff,remains,contextptr);
	prim=prim+prim_add;
	remains_to_integrate=remains_to_integrate+remains;
	if (!ok &&!is_zero(allowed_lnarg))
	  return ok;      
      }
      else {
	if (!risch_desolve((j+shift)*dY,e[s-1-j],x,v1,eprim[s-1-j],true,contextptr)) {
	  gen coeff=e[s-1-j],pui=j+shift;
	  gen a,b,c,d;
	  if (is_zero(allowed_lnarg)&&is_linear_wrt(X._SYMBptr->feuille,x,a,b,contextptr) && lvarx(coeff,x)==vecteur(1,x) && integrate_ei(pui*a,coeff,x,c,d,contextptr)){
	    // add to prim int(exp(pui*(a*x+b))*coeff) 
	    // expressed with Ei
	    prim += exp(pui*b,contextptr)*c;
	    remains_to_integrate += exp(pui*b,contextptr)*d;
	    continue;
	  }
	  remains_to_integrate=remains_to_integrate+coeff*pow(X,pui,contextptr);
	  eprim[s-1-j]=0;
	  if (!is_zero(allowed_lnarg))
	    return false;
	}
      }
    }
    prim=prim+symb_horner(eprim,X)*pow(X,shift);
    return true;
  }

  // Inner Risch algorithm call, v is the tower extension
  // allowed_lnarg is zero if all ln are allowed or the arg
  // of the allowed ln if only 1 ln is allowed
  // lncoeff will contain this coeff if it's the case
  // prim is the antiderivative
  // returns false if only 1 ln allowed and no elementary integral found 
  static bool in_risch(const gen & e,const identificateur & x,const vecteur & v,const gen & allowed_lnarg,gen & prim,gen & lncoeff,gen & remains_to_integrate,GIAC_CONTEXT){
    prim=zero;
    lncoeff=zero;
    remains_to_integrate= zero;
    int vs=int(v.size());
    vecteur l(v);
    // add top non-x vars
    lvar(e,l);
    gen diffv=derive(v,x,contextptr);
    if (is_undef(diffv) || diffv.type!=_VECT)
      return false;
    vecteur vx=*diffv._VECTptr;
    for (int i=0;i<vs;++i)
      align_with_tower(vx[i],x,v,contextptr);
    lvar(vx,l);
    vecteur vl;
    int s=int(l.size());
    for (int i=0;i<vs;++i)
      vl.push_back(e2r(vx[i],l,contextptr));
    vecteur l1(l.begin()+1,l.end());
    gen r=e2r(e,l,contextptr);
    // cout << "Int " << r << '\n';
    gen r_num,r_den;
    fxnd(r,r_num,r_den);
    if (r_num.type==_EXT){
      remains_to_integrate= e;
      return false;
    }
    polynome den(gen2poly(r_den,s)),num(gen2poly(r_num,s));
    polynome p_content(lgcd(den));
    // Square-free factorization
    // FIXME: if ex[ extension, should always treat pole 0 apart
    factorization vden;
    if (den.coord.empty())
      return false;
    int zeromult=den.coord.back().index.front();
    if (zeromult){
      index_t sh(den.dim);
      sh[0]=-zeromult;
      polynome dens=den.shift(sh);
      vden=sqff(dens/p_content); 
      vden.push_back(facteur<polynome>(polynome(monomial<gen>(1,1,den.dim)),zeromult));
    }
    else
      vden=sqff(den/p_content); 
    vector< pf<gen> > pfdecomp;
    polynome ipnum(s),ipden(s);
    gen ipshift;
    partfrac(num,den,vden,pfdecomp,ipnum,ipden);
    // Hermite/ln reduction and 0 isolation for exp extensions
    gen rem_frac(zero);
    vector< pf<gen> >::iterator it=pfdecomp.begin();
    vector< pf<gen> >::const_iterator itend=pfdecomp.end();
    for (;it!=itend;++it){
      if (v.front().is_symb_of_sommet(at_exp) && it->fact.coord.size()==1){
	// generalized polynomial part, fact must be 1 [1,0,0...]
	index_t i(s);
	i.front()=-it->mult;
	vecteur tmp=polynome2poly1(it->num,1);
	tmp=*r2sym(tmp,l1,contextptr)._VECTptr;
	tmp=divvecteur(tmp,r2sym(it->den.shift(i),l,contextptr));
	gen lnc_neg;
	if (!risch_poly_part(tmp,-it->mult,x,v,is_zero(allowed_lnarg)?zero:plus_one,prim,lnc_neg,remains_to_integrate,contextptr) && !is_zero(allowed_lnarg))
	  return false;
      }
      else { // Hermite reduce it->num/it->den
	pf<gen> tmp(*it);
	if (it->mult>1){
	  tmp=hermite_reduce(*it,0,vl,l,prim,contextptr);
	  if (is_undef(prim))
	    return false;
	}
	if (is_zero(tmp.num))
	  continue;
	if (!is_zero(allowed_lnarg)){ // if at most 1 log allowed
	  if (is_one(allowed_lnarg))
	    return false;
	  rem_frac=rem_frac+r2sym(tmp.num,l,contextptr)/r2sym(tmp.den,l,contextptr);
	  continue;
	}
	// Logarithmic part: compute resultant of num - t * den
	polynome p1(s);
	polynome pres=rothstein_trager_resultant(tmp.num,tmp.den,vl,p1,contextptr);
	// Factorization, should return 1st order factor independent of
	// the tower variables
	factorization vden;
	gen extra_div=1;
	factor(pres,p_content,vden,false,withsqrt(contextptr),true,1,extra_div);
	factorization::const_iterator f_it=vden.begin(),f_itend=vden.end();
	gen add_prim,add_ipshift;
	bool ok=true;
	for (;f_it!=f_itend;++f_it){
	  int deg=f_it->fact.lexsorted_degree();
	  if (!deg)
	    continue;
	  vecteur roots;
	  if (deg==1){
	    vecteur vtmp=polynome2poly1(f_it->fact,1);
	    roots.push_back(-r2sym(vtmp.back()/vtmp.front(),l1,contextptr));
	  }
	  else if (deg==2 && withsqrt(contextptr)){
	    vecteur vtmp=polynome2poly1(f_it->fact,1);
	    if (vtmp.size()!=3){
	      ok=false;
	      remains_to_integrate=remains_to_integrate+r2sym(tmp.num,l,contextptr)/r2sym(tmp.den,l,contextptr);
	      break;
	    }
	    gen A=r2sym(vtmp[0],l1,contextptr);
	    gen B=r2sym(vtmp[1],l1,contextptr);
	    gen C=r2sym(vtmp[2],l1,contextptr);
	    gen delta=ratnormal(B*B-4*A*C,contextptr);
	    if (is_zero(delta))
	      roots.push_back(ratnormal(-B/(2*A),contextptr));
	    else {
	      gen sdelta=sqrt(delta,contextptr);
	      roots.push_back(ratnormal((-B+sdelta)/(2*A),contextptr));
	      roots.push_back(ratnormal((-B-sdelta)/(2*A),contextptr));
	    }
	  }
	  else {
	    ok=false;
	    remains_to_integrate=remains_to_integrate+r2sym(tmp.num,l,contextptr)/r2sym(tmp.den,l,contextptr);
	    break;
	  }
	  for (unsigned ri=0;ri<roots.size();++ri){
	    gen root=roots[ri];
	    if (is_undef(root) || !is_zero(derive(root,x,contextptr))){
	      ok=false;
	      remains_to_integrate=remains_to_integrate+r2sym(tmp.num,l,contextptr)/r2sym(tmp.den,l,contextptr);
	      break;
	    }
	    identificateur t(" t");
	    gen tmp1=r2sym(p1,mergevecteur(vecteur(1,t),l),contextptr);
	    tmp1=subst(tmp1,t,root,false,contextptr);
	    gen tmparg=_gcd(makevecteur(recursive_normal(tmp1,contextptr),recursive_normal(r2sym(it->fact,l,contextptr),contextptr)),contextptr);
	    if (deg==2 && (is_undef(tmparg) || is_zero(derive(tmparg,x,contextptr)))){
	      ok=false;
	      remains_to_integrate=remains_to_integrate+r2sym(tmp.num,l,contextptr)/r2sym(tmp.den,l,contextptr);
	      break;
	    }
	    add_prim=add_prim+root*ln(tmparg,contextptr);
	    // If tmparg is of maximal degree, this will change the integral
	    // part of the fraction by root*_quo(tmparg',tmparg,X)
	    add_ipshift=add_ipshift-root*_quo(makevecteur(derive(tmparg,x,contextptr),tmparg,recursive_normal(v.front(),contextptr)),contextptr);
	    if (is_undef(add_ipshift))
	      return false;
	  }
	  if (!ok)
	    break;
	}
	if (ok){
	  prim=prim+add_prim;
	  ipshift=ipshift+add_ipshift;
	}
      } // end else case (non 0 pole, ie Hermite reduction)
    } // end for (all denominateurs)
    gen poly_allowed_lnarg(allowed_lnarg);
    gen du_poly_sub(zero);
    bool lnc_found=false;
    if (!is_zero(allowed_lnarg) && !is_one(allowed_lnarg)){
      gen du=derive(allowed_lnarg,x,contextptr);
      if (is_undef(du))
	return false;
      gen du_over_u=ratnormal(du/allowed_lnarg,contextptr);
      gen du_poly(zero),du_proper(zero);
      if (!is_zero(du_over_u)){
	vecteur l_u(l);
	lvar(du_over_u,l_u);
	gen dur=e2r(du_over_u,l_u,contextptr);
	gen dun,dud;
	fxnd(dur,dun,dud);
	int su=int(l_u.size());
	polynome p_dun(gen2poly(dun,su)),p_dud(gen2poly(dud,su));
	if (p_dud.coord.empty())
	  return false;
	if (p_dud.lexsorted_degree()==0)
	  du_poly=du_over_u;
	else {
	  polynome q_u(su),r_u(su),a_u(su);
	  p_dun.TPseudoDivRem(p_dud,q_u,r_u,a_u);
	  du_poly=r2sym(q_u,l_u,contextptr)/r2sym(a_u,l_u,contextptr);
	  du_proper=r2sym(r_u,l_u,contextptr)/(r2sym(a_u,l_u,contextptr)*r2sym(p_dud,l_u,contextptr));
	}
      }
      if (!is_zero(rem_frac)){
	if (is_zero(du_proper))
	  return false;
	lncoeff=ratnormal(rem_frac/du_proper,contextptr);
	if (is_undef(lncoeff) || !is_zero(derive(lncoeff,x,contextptr)))
	  return false;
	du_poly_sub=lncoeff*du_poly;
	poly_allowed_lnarg=plus_one;
	lnc_found=true;
      }
      else if (!is_zero(du_proper) || is_zero(du_over_u)){
	poly_allowed_lnarg=plus_one;
      }
    }
    // ipnum/ipden = the polynomial part -> integrate it
    vecteur tmp;
    if (!is_zero(du_poly_sub)){
      vecteur l_ip(l);
      lvar(du_poly_sub,l_ip);
      vecteur l_ip1(l_ip.begin()+1,l_ip.end());
      gen ip_r=e2r(r2sym(ipnum,l,contextptr)/r2sym(ipden,l,contextptr)+ipshift-du_poly_sub,l_ip,contextptr);
      gen ip_n,ip_d;
      fxnd(ip_r,ip_n,ip_d);
      int sip=int(l_ip.size());
      polynome pn(gen2poly(ip_n,sip)),pd(gen2poly(ip_d,sip));
      simplify(pn,pd);
      if (pd.coord.empty() || pd.lexsorted_degree()>0)
	return false;
      tmp=polynome2poly1(pn,1);
      tmp=*r2sym(tmp,l_ip1,contextptr)._VECTptr;
      tmp=divvecteur(tmp,r2sym(pd,l_ip,contextptr));
      if (tmp.empty())
	tmp=vecteur(1,zero);
    }
    else {
      simplify(ipnum,ipden);
      tmp=polynome2poly1(ipnum,1);
      tmp=*r2sym(tmp,l1,contextptr)._VECTptr;
      tmp=divvecteur(tmp,r2sym(ipden,l,contextptr));
      if (tmp.empty())
	tmp=vecteur(1,ipshift);
      else
	tmp.back() += ipshift;
    }
    if (lnc_found){
      gen lnc_poly;
      if (!risch_poly_part(tmp,0,x,v,plus_one,prim,lnc_poly,remains_to_integrate,contextptr) || !is_zero(remains_to_integrate) || !is_zero(lnc_poly))
	return false;
    }
    else {
      if (!risch_poly_part(tmp,0,x,v,poly_allowed_lnarg,prim,lncoeff,remains_to_integrate,contextptr) && !is_zero(allowed_lnarg))
	return false;
      if (!is_zero(allowed_lnarg) && !is_zero(remains_to_integrate))
	return false;
    }
    return true;
  }

  static gen risch_lin(const gen & e_orig,const identificateur & x,gen & remains_to_integrate,GIAC_CONTEXT){
    // check for fractional powers 
    vecteur chk(rlvarx(e_orig,x)),chk1,chk2;
    for (int i=0;i<chk.size();++i){
      gen base,expo;
      if (chk[i].is_symb_of_sommet(at_pow) && (expo=chk[i]._SYMBptr->feuille[1]).type==_FRAC){
	if ((base=chk[i]._SYMBptr->feuille[0]).is_symb_of_sommet(at_pow)){
	  chk1.push_back(chk[i]);
	  chk2.push_back(symb_pow(base._SYMBptr->feuille[0],expo*base._SYMBptr->feuille[1]));
	}
	else {
	  remains_to_integrate=e_orig;
	  return 0;
	}
      }
    }
    gen e=e_orig;
    if (!chk1.empty())
      e=complex_subst(e,chk1,chk2,contextptr);
    vecteur v;
    vecteur vatan=lop(e,at_atan);
    vecteur vln;
    for (int i=0;i<int(vatan.size());++i){
      gen ga=vatan[i];
      gen g=ga._SYMBptr->feuille;
      vln.push_back(ln(ratnormal(rdiv(cst_i+g,cst_i-g),contextptr),contextptr));
      vatan[i]=-2*ga*cst_i;
    }
#if 1
    // extract cst part of exponentials
    vecteur v1=lop(e,at_exp),v2=v1;
    for (unsigned i=0;i<v1.size();++i){
      gen tmp=v1[i]._SYMBptr->feuille;
      gen tmpcst(zero),tmpvar(zero);
      gen tmp_sum=tmp.is_symb_of_sommet(at_plus)?tmp:expand(tmp,contextptr);
      if (tmp_sum.is_symb_of_sommet(at_plus) && tmp_sum._SYMBptr->feuille.type==_VECT){
	const vecteur & tv=*tmp_sum._SYMBptr->feuille._VECTptr;
	for (unsigned j=0;j<tv.size();++j){
	  if (is_constant_wrt(tv[j],x,contextptr))
	    tmpcst += tv[j];
	  else
	    tmpvar += tv[j];
	}
      }
      if (!is_zero(tmpcst)){
	tmpcst=exp(tmpcst,contextptr)*exp(ratnormal(tmpvar,contextptr),contextptr);
	if (!is_inf(tmpcst) && !is_undef(tmpcst))
	  v2[i]=tmpcst;
      }
      else {
	vecteur tmpv=rlvarx(tmp,x);
	vecteur tmpw(tmpv.size());
	tmpcst=subst(tmp,tmpv,tmpw,false,contextptr);
	tmpcst=exp(tmpcst,contextptr)*exp(ratnormal(tmp-tmpcst,contextptr),contextptr);
	if (!is_inf(tmpcst) && !is_undef(tmpcst))
	  v2[i]=tmpcst;
      }
    }
    if (v1!=v2)
      e=subst(e,v1,v2,false,contextptr);
#else
    // texpand added for integrate(x *(x - (exp(x) - exp(-x)) / 2 / ((exp(1) - exp(-1)) / 2)));
    gen e2=_texpand(e,contextptr);
    if (rlvarx(e2,x).size()<rlvarx(e,x).size())
      e=e2;
#endif
    if (!risch_tower(x,e,v,contextptr)){
      remains_to_integrate=e_orig;
      return zero;
    }
    if (v.empty())
      return e*x;
    gen prim,lncoeff;
    in_risch(e,x,v,zero,prim,lncoeff,remains_to_integrate,contextptr);
    //if (v1!=v2) prim=subst(prim,v2,v1,false,contextptr);
    vector<const unary_function_ptr *> SiCi(1,at_Si);
    SiCi.push_back(at_Ci);
    if (!lop(prim,at_Si).empty()){
      prim=recursive_normal(prim,contextptr);
      if (has_i(prim)){
	prim=_exp2trig(prim,contextptr);
	prim=recursive_normal(prim,contextptr);
      }
    }
    if (!vatan.empty())
      prim=ratnormal(subst(recursive_ratnormal(prim,contextptr),vln,vatan,false,contextptr),contextptr);
    if (is_zero(prim))
      remains_to_integrate=e_orig;
    return prim;
  }

  gen risch(const gen & e_orig,const identificateur & x,gen & remains_to_integrate,GIAC_CONTEXT){
#if 0 // def GIAC_HAS_STO_38
    remains_to_integrate=e_orig;
    return 0;
#endif
    remains_to_integrate=0;
    if (is_zero(e_orig))
      return 0;
    gen e=trig2exp(e_orig,contextptr);
    gen res,try1strem;
    res=risch_lin(e,x,try1strem,contextptr);
    bool done=false;
    if (is_zero(try1strem)){
      // *logptr(contextptr) << e << " risch-> " << res << "\n";
      done=true;
    }
    if (!done) {
      res=0;
      vecteur vexp;
      lin(e,vexp,contextptr);
      const_iterateur it=vexp.begin(),itend=vexp.end();
      gen rem,remsum;
      for (;it!=itend;){
        gen coeff=*it;
        ++it; 
        gen expo=*it; coeff=coeff*exp(expo,contextptr);
        ++it; rem=0;
        res = res+risch_lin(coeff,x,rem,contextptr);
        remsum += rem;
      }
      if (vexp.size()>2) res = res+risch_lin(remsum,x,remains_to_integrate,contextptr); else remains_to_integrate=remsum;
    }
    // change for integrate((3sin(x)-sin(3x))^(1/3));
    vector<const unary_function_ptr *> vsubstin(1,at_inv);
    vector<gen_op_context> vsubstout(1,invexptoexpneg);
    res=subst(res,vsubstin,vsubstout,true,contextptr); 
    if (is_zero(res)){ // perhaps we should derive res and subtract it from e_orig
      remains_to_integrate=e_orig;
    }
    else {
      if (!has_i(e_orig) && has_i(remains_to_integrate)){
	// ?fails for x/(2*i)/(exp(i*x)+exp(-i*x))*2*exp(i*x)+(-i)*x/(exp((-i)*x)^2+1)
	gen tmp=_exp2trig(remains_to_integrate,contextptr),r,i;
	reim(tmp,r,i,contextptr);
	if (is_zero(ratnormal(i,contextptr)))
	  remains_to_integrate=ratnormal(r,contextptr);
	else {
	  res=0;
	  remains_to_integrate=e_orig;
	}
      }
    }
    vector<const unary_function_ptr *> SiCiexp(1,at_Si);
    SiCiexp.push_back(at_Ci);
    SiCiexp.push_back(at_exp);
    if (!lop(res,SiCiexp).empty()){
      res=recursive_normal(res,contextptr);
      if (!has_i(e_orig) && has_i(res)){
	res=_exp2trig(res,contextptr);
	res=recursive_normal(res,contextptr);
	if (has_i(res))
	  res=recursive_normal(re(halftan(res,contextptr),contextptr),contextptr);
      }
    }
    return res;
  }
  
  gen _risch(const gen & g,GIAC_CONTEXT){
    if ( g.type==_STRNG && g.subtype==-1) return  g;
    if (g.type!=_VECT)
      return _risch(vecteur(1,g),contextptr);
    vecteur & v=*g._VECTptr;
    int s=int(v.size());
    if (s>2)
      return _integrate(g,contextptr);
    gen tmp;
    gen var=x__IDNT_e;
    if (s==2 && v.back().type==_IDNT)
      var=v.back();
    gen res=risch(v.front(),*var._IDNTptr,tmp,contextptr);
    if (is_zero(tmp))
      return res;
    return res+symbolic(at_integrate,makesequence(tmp,var)); 
  }
  static const char _risch_s []="risch";
  static define_unary_function_eval (__risch,&_risch,_risch_s);
  define_unary_function_ptr5( at_risch ,alias_at_risch ,&__risch,0,true);

  // integer roots of a polynomial
  vecteur iroots(const polynome & p){
    if (p.coord.empty())
      return vecteur(0);
    int s=p.dim;
    if (s<=0)
      return vecteur(0);
    polynome plgcd(lgcd(p));
    if (plgcd.coord.empty())
      return vecteur(0);
    vecteur P0(polynome2poly1(p/plgcd,1));
    int d=int(P0.size());
    polynome p0(1);
    // eval every coeff at (0,...,0), retrying with shifted points if p0 vanishes
    for (int trial=0;trial<6;++trial){
      vecteur pt(s-1);
      if (trial>0){
	for (int j=0;j<s-1;++j)
	  pt[j]=gen(trial*(j+1));
      }
      vecteur P(P0);
      for (int i=0;i<d;++i){
	if (P[i].type==_POLY)
	  P[i]=peval(*P[i]._POLYptr,pt,0);
      }
      p0=poly12polynome(P,1,1);
      if (!p0.coord.empty())
	break;
    }
    if (p0.coord.empty() || p0.lexsorted_degree()==0)
      return vecteur(0);
    polynome p1=p0.derivative();
    p1=gcd(p0,p1);
    p0=p0/p1; // p0 is now squarefree with the same roots as initial p0
    // check that all coeffs are integer, if not call normal factorizatio
    vector< monomial<gen> >::const_iterator it=p0.coord.begin(),itend=p0.coord.end();
    vecteur res;
    for (;it!=itend;++it){
#ifndef HAVE_LIBNTL // with LIBNTL, linearfind does nothing!
      if (!is_integer(it->value)){
#endif
	factorization vden;
	gen extra_div=1;
	factor(p0,p1,vden,false,false,false,1,extra_div);
	factorization::const_iterator f_it=vden.begin(),f_itend=vden.end();
	// bool ok=true;
	for (;f_it!=f_itend;++f_it){
	  int deg=f_it->fact.lexsorted_degree();
	  if (deg!=1)
	    continue;
	  // extract the root
	  vecteur vtmp=polynome2poly1(f_it->fact,1);
	  gen root=-vtmp.back()/vtmp.front();
	  if (root.type==_INT_ && is_zero(horner(P0,root)))
	    res.push_back(root);
	}
	return res;
#ifndef HAVE_LIBNTL
      }
#endif
    }
    environment * env=new environment;
    polynome temp(1);
    vectpoly v;
    int ithprime=1;
    if (!linearfind(p0,env,temp,v,ithprime)) // FIXME??
      res.clear();// int bound=
    delete env;
    d=int(v.size());
    for (int i=0;i<d;++i){
      vecteur tmpv=polynome2poly1(v[i]);
      if (tmpv.size()!=2)
	continue;
      gen g=-tmpv[1]/tmpv[0];
      if (g.type!=_INT_)
	continue;
      gen tmp=horner(P0,g);
      if (is_zero(tmp))
	res.push_back(g);
    }
    return res;
  }
#ifndef NO_NAMESPACE_GIAC
} // namespace giac
#endif // ndef NO_NAMESPACE_GIAC

