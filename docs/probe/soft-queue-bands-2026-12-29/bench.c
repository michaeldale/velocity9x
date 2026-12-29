/* Longest processor's time for one list of triangles, 4 processors played one
 * after another: interleaved rows (d3d_soft_rows.c) against whole bands. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "d3d_soft_queue.h"
#define W 640
#define H 480
#define CORES 4
static v9x_u16 color[W*H], zbuf[W*H], tex[256*256];
static V9X_D3D_RASTER_VERTEX tri[4096][3];
static double freq;
static double now(void){LARGE_INTEGER t;QueryPerformanceCounter(&t);return ((double)t.u.HighPart*4294967296.0+(double)t.u.LowPart)/freq;}
static v9x_u32 seed;
static v9x_u32 rnd(v9x_u32 n){seed=seed*1664525ul+1013904223ul;return (seed>>8)%n;}
int main(void)
{
    static const int area[]={8,16,64,128,256,1024,4096,16384};
    LARGE_INTEGER f; int a,i,k,m,rep;
    V9X_D3D_RASTER_TARGET t; V9X_D3D_RASTER_DEPTH z; V9X_D3D_RASTER_TEXTURE x; V9X_SOFT_QUEUE_DRAW d;
    QueryPerformanceFrequency(&f); freq=((double)f.u.HighPart*4294967296.0+(double)f.u.LowPart)/1e6;
    SetPriorityClass(GetCurrentProcess(),HIGH_PRIORITY_CLASS); SetThreadAffinityMask(GetCurrentThread(),4);
    memset(&t,0,sizeof t);memset(&z,0,sizeof z);memset(&x,0,sizeof x);memset(&d,0,sizeof d);
    t.pixels=color;t.pitch=W*2;t.width=W;t.height=H;t.format=V9X_D3D_RASTER_PIXFMT_RGB565;t.clip_right=W;t.clip_bottom=H;t.write_red=t.write_green=t.write_blue=1;
    z.pixels=zbuf;z.pitch=W*2;z.compare=V9X_D3D_RASTER_CMP_ALWAYS;z.write=1;
    x.pixels=tex;x.pitch=512;x.width=x.height=256;x.format=V9X_D3D_RASTER_TEXFMT_RGB565;x.filter=V9X_D3D_RASTER_FILTER_LINEAR;x.blend=V9X_D3D_RASTER_BLEND_MODULATE;x.address=V9X_D3D_RASTER_ADDRESS_WRAP;x.alpha=V9X_D3D_RASTER_TEXALPHA_IGNORE;x.mip=V9X_D3D_RASTER_MIP_NONE;
    d.target=&t;d.depth=&z;d.texture=&x;
    printf("band_rows=%lu cores=%d, us per 1000 triangles, best of 9\n",V9X_SOFT_QUEUE_BAND_ROWS,CORES);
    printf("%7s %9s %9s %6s %9s %6s\n","pixels","one","rows","gain","bands","gain");
    for(a=0;a<8;++a){
        int n=area[a]>1000?400:4000; int leg=1; double best[3]={1e30,1e30,1e30};
        while(leg*leg<area[a]*2)++leg;
        seed=77;
        for(i=0;i<n;++i){ int px=rnd((W-leg)*16),py=rnd((H-leg)*16);
            memset(tri[i],0,sizeof tri[i]);
            for(k=0;k<3;++k){V9X_D3D_RASTER_VERTEX*v=&tri[i][k];v->x=px+(k==1?leg*16:0);v->y=py+(k==2?leg*16:0);v->z=rnd(65536);v->u=rnd(65536);v->v=rnd(65536);v->red=rnd(256);v->green=rnd(256);v->blue=rnd(256);v->q=V9X_D3D_RASTER_Q_ONE;v->fog=255;}}
        for(rep=0;rep<9;++rep)for(m=0;m<3;++m){ double worst=0; int cores=m?CORES:1;
            for(k=0;k<cores;++k){double s=now(),e;
                for(i=0;i<n;++i){ if(m<2)v9x_d3d_raster_triangle_rows(&t,&z,&x,0,0,0,0,tri[i],cores,k); else v9x_soft_queue_draw_bands(&d,tri[i],k,cores);}
                e=now()-s; if(e>worst)worst=e;}
            if(worst<best[m])best[m]=worst;}
        printf("%7d %9.1f %9.1f %5.2fx %9.1f %5.2fx\n",area[a],best[0]*1000/n,best[1]*1000/n,best[0]/best[1],best[2]*1000/n,best[0]/best[2]);
    }
    return 0;
}
