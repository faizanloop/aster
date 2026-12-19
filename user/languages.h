/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include "api.h"

static inline int language(const char *file){
    const char *suffix="";
    for(;*file;file++)if(*file=='.')suffix=file+1;
    if(!strcmp(suffix,"py"))return APP_CPYTHON;
    if(!strcmp(suffix,"mpy"))return APP_PY;
    if(!strcmp(suffix,"js")||!strcmp(suffix,"mjs"))return APP_JS;
    if(!strcmp(suffix,"c"))return APP_CC;
    if(!strcmp(suffix,"cpp")||!strcmp(suffix,"cc")||!strcmp(suffix,"cxx"))return APP_CXX;
    if(!strcmp(suffix,"rs"))return APP_RS;
    if(!strcmp(suffix,"java"))return APP_JAVA;
    if(!strcmp(suffix,"jsx"))return APP_JSX;
    if(!strcmp(suffix,"ts"))return APP_TS;
    if(!strcmp(suffix,"tsx"))return APP_TSX;
    return -1;
}
static inline const char *language_name(int kind){
    switch(kind){
    case APP_PY:return "MicroPython";
    case APP_CPYTHON:return "Python";
    case APP_JS:return "JavaScript";
    case APP_CC:return "C";
    case APP_GCC:return "C (GCC)";
    case APP_CXX:return "C++";
    case APP_RS:return "Rust";
    case APP_JAVA:return "Java";
    case APP_JSX:return "React";
    case APP_TS:return "TypeScript";
    case APP_TSX:return "React TSX";
    default:return "Plain text";
    }
}
