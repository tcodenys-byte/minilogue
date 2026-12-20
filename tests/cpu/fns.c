#include <stdint.h>
#include <math.h>
typedef uint32_t u32; typedef int32_t s32;
#define N __attribute__((noinline))
N u32 f_add(u32 a,u32 b){return a+b*3-(a>>3);}
N u32 f_div(u32 a,u32 b){return b?a/b:0;}
N s32 f_sdiv(s32 a,s32 b){return b?a/b:0;}
N u32 f_mul64(u32 a,u32 b){uint64_t p=(uint64_t)a*b;return (u32)(p>>32)^(u32)p;}
N s32 f_smul64(s32 a,s32 b){int64_t p=(int64_t)a*b;return (s32)(p>>31);}
N u32 f_bits(u32 a,u32 b){return ((a>>5)&0x3FF)|((b&0xFF)<<20)|(__builtin_clz(a|1)<<12);}
N u32 f_rev(u32 a,u32 b){return __builtin_bswap32(a)+__builtin_bswap16((uint16_t)b);}
N s32 f_cmp(s32 a,s32 b){s32 r=0;if(a<b)r|=1;if((u32)a<(u32)b)r|=2;if(a==b)r|=4;if(a>=b)r|=8;return a>b?r:-r;}
N u32 f_loop(u32 a,u32 b){u32 s=0;for(u32 i=0;i<(b&63);i++){s=s*31+(a^i);s^=s>>7;}return s;}
N u32 f_shift(u32 a,u32 b){return (a<<(b&31))^(a>>((b>>5)&31))^(u32)((s32)a>>(b&15));}
N u32 f_sat(u32 a,u32 b){s32 x=(s32)a>>8; if(x>32767)x=32767; if(x<-32768)x=-32768; return (u32)x + (b>255?255:b);}
N u32 f_switch(u32 a,u32 b){switch(a&15){case 0:return b;case 1:return b+1;case 2:return b*2;case 3:return b^7;case 4:return b>>1;case 5:return ~b;case 6:return b*b;case 7:return a-b;case 8:return 99;case 9:return b|a;case 10:return b&a;default:return 1234;}}
N u32 f_bytes(u32 a,u32 b){uint8_t buf[16];for(int i=0;i<16;i++)buf[i]=(uint8_t)(a*(i+1)+b);int16_t h=(int16_t)(buf[3]<<8|buf[4]);int8_t c=(int8_t)buf[7];return (u32)(h+c)+buf[15];}
N float g_arith(float a,float b){return a*b+a/(b+3.5f)-b*0.25f;}
N float g_fma(float a,float b){return fmaf(a,b,1.5f)-sqrtf(fabsf(a)+1.f);}
N float g_cvt(float a,float b){s32 i=(s32)(a*100.f);u32 u=(u32)fabsf(b*1000.f);return (float)i*0.5f+(float)u;}
N float g_cmp(float a,float b){return a<b?a-b:(a>b?b*2.f:3.f);}
N float g_poly(float a,float b){float x=a*0.1f,s=0;for(int i=0;i<8;i++){s=s*x+b+i;}return s;}
N float g_neg(float a,float b){return -a*b - (a-b)*(-2.f) + (a>0?1.f:-1.f);}
N float g_minmax(float a,float b){float m=a<b?a:b;float M=a>b?a:b;return M-m+(float)(s32)(a*3.7f)/7.f;}
N float g_tbl(float a,float b){static const float t[9]={0,.1f,.3f,.2f,.9f,-.4f,.5f,.7f,1.f};float x=fabsf(a)*0.1f;x-= (int)x;float idx=x*8;int i=(int)idx;float f=idx-i;return t[i]+(t[i+1]-t[i])*f+b;}
