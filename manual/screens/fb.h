#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
static uint16_t fb[240*240];
static void fb_push(int x,int y,int w,int h,const uint16_t*p){ for(int j=0;j<h;j++)for(int i=0;i<w;i++){int X=x+i,Y=y+j; if(X>=0&&X<240&&Y>=0&&Y<240) fb[Y*240+X]=p[j*w+i];}}
static void fb_save(const std::string&name){ FILE*f=fopen(name.c_str(),"wb"); fprintf(f,"P6 240 240 255\n"); for(int i=0;i<240*240;i++){uint16_t c=fb[i]; unsigned char r=((c>>11)&31)*255/31,g=((c>>5)&63)*255/63,b=(c&31)*255/31; fputc(r,f);fputc(g,f);fputc(b,f);} fclose(f);}
