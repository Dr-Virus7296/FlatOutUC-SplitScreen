/* Test driver for test_fnet.s: 8 cases of mode / rules / derby type / FragDerbyOnline; exit code = bit mask of failed cases (0 = ok). */
typedef unsigned u32;
int run_stub(u32 ctx);
static int ctxbuf[0x600];
static int g_on=1;
int fragnet_on(int site){ int *c=ctxbuf; (void)site; if(c[0x4b0/4]!=9||c[0x514/4]!=3||c[0x51c/4]!=3) return 0; return g_on; }
static void sys_exit(int c){ __asm__ volatile("int $0x80"::"a"(1),"b"(c)); }
void _start(void){
  int fails=0;
  static const int T[][5]={{5,3,3,1,1},{5,3,2,0,1},{9,3,3,1,1},{9,3,3,0,0},{9,3,2,1,0},{9,1,3,1,0},{2,3,3,1,0},{0,0,0,1,0}};
  for(int i=0;i<8;i++){ ctxbuf[0x4b0/4]=T[i][0]; ctxbuf[0x514/4]=T[i][1]; ctxbuf[0x51c/4]=T[i][2]; g_on=T[i][3];
    int r=run_stub((u32)(unsigned long)ctxbuf); if(r!=T[i][4]) fails+=1<<i; }
  sys_exit(fails);
}
