/* -*- mode:C++ ; compile-command: "g++-3.4 -Wall -I.. -g -c cocoa.cc" -*- */
/*  Copyright (C) 2000,2014 B. Parisse, Institut Fourier, 38402 St Martin d'Heres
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

#ifndef _GIAC_COCOA_H_
#define _GIAC_COCOA_H_
#include "first.h"
#include "gausspol.h"
#include "gen.h"
#include "solve.h"
// GIAC_64VARS is currently compatible with GROEBNER_VARS 15 only
// special code for polynomial up to 11 variables (max deg<32768) 
//#define GROEBNER_VARS 11
#define GROEBNER_VARS 15
#define GIAC_REDUCEMODULO // reduce initial input only at modular step

#ifndef NO_NAMESPACE_GIAC
namespace giac {
#endif // ndef NO_NAMESPACE_GIAC

  extern bool gbasis_crt_freeze,gbasis_recon_chain; // multimodular gbasis over Q options
  extern bool gbasis_symbolic_hash; // symbolic preprocessing with a hash table
  extern bool gbasis_random_combos; // modulo p only: reduce random combinations of the S-pairs rows
  extern bool gbasis_modular_final_check; // proba_epsilon>0: no final check over Q, check with an additional prime only
  extern bool gbasis_simult_auto; // multimodular gbasis: lower the number of simultaneous primes if memory is short
  extern double gbasis_simult_mem;
  extern bool gbasis_numa;
  extern bool gbasis_coeffs_sugar; // cofactors: pairs selected by sugar
  extern int gbasis_coeffs_sugar_slack;
  extern bool gbasis_coeffs_f4; // cofactors: F4 steps with cofactor tracking
  extern bool gbasis_coeffs_f4_sugar; // F4 steps with cofactors: pairs selected by sugar
  extern bool gbasis_band,gbasis_band_ll; // S-pairs rows reduced by bands of 4 rows (31 bits primes, 55 bits primes) // threads of a prime on the same NUMA node (Linux)
  extern bool gbasis_llprimes; // multimodular gbasis with 60 bits primes (64 bits architectures)
  extern int gbasis_llprimes_bits;
  extern bool gbasis_fast_update; // pair update: B criterion without lcm, masks for M/F
  extern bool gbasis_recon_skip; // retry a failed rational reconstruction from the coefficient that failed
  extern bool gbasis_combos_rows; // learning run of a multimodular computation: skip the blocks of rows whose random combinations reduce to 0
  extern int gbasis_recon_threads; // 1: parallel rational reconstruction of the basis elements if threads>1
  extern bool gbasis_echelon_generators; // Gaussian elimination of many initial generators
  extern double gbasis_echelon_maxcoeffs;
  extern bool gbasis_keep_shape; // multimodular: reuse the reducers matrices shape at the other primes
  bool f5(vectpoly &,const gen & order);
  bool cocoa_gbasis(vectpoly &,const gen & order);
  vecteur cocoa_in_ideal(const vectpoly & g,const vectpoly & v,const gen & ordre);
  bool cocoa_greduce(const vectpoly & r,const vectpoly & v,const gen & order,vectpoly & res);

#if !defined CAS38_DISABLED && !defined FXCG && !defined KHICAS
  // giac code for poly (fast up to 15 variables)
  struct order_t {
    short o;
    unsigned char dim;
    unsigned char lex;
  };

  bool gbasis8(const vectpoly & v,order_t & order,vectpoly & res,environment * env,bool modularalgo,bool modularcheck,int & rur,GIAC_CONTEXT,gbasis_param_t gbasis_param,vector<vectpoly> * coeffsmodptr=0);
  bool greduce8(const vectpoly & v,const vectpoly & G,order_t & order,vectpoly & res,environment * env,GIAC_CONTEXT);
#endif
  longlong memory_usage();

#ifndef NO_NAMESPACE_GIAC
} // namespace giac
#endif // NO_NAMESPACE_GIAC

#endif // _GIAC_COCOA_H
