#include <assert.h>
#include "../../src/client/cl_screen.c"
client_static_t cls;
client_state_t cl;
viddef_t viddef;
void Com_Printf(const char *fmt, ...){}
void Com_DPrintf(const char *fmt, ...){}
static int width,height,nruns,row,draws;
static unsigned char cells[480][640];
static void validate(int x,int y,int w,int h) {
  if (x<17||y<19||x+w>17+width||y+h>19+height||w<=0||h<=0){
    fprintf(stderr,"bounds %dx%d on %d: %d,%d:%d,%d\n",width,height,row,x,y,w,h);abort();
  }
}
void Draw_Fill(int x,int y,int w,int h,int c) {validate(x,y,w,h);}
void Draw_GetPicSize(int *w, int *h, const char *name){*w=128;*h=128;}
void Draw_StretchPic(int x,int y,int w,int h,const char *name){validate(x,y,w,h);}
void Draw_CharScaled(int x,int y,int c,float f) {
  assert(f==1||f==2);
  int d=8*f;
  ++draws;
  validate(x,y,d,d);
  for(int i=x;i<x+d;i++)for(int j=y;j<y+d;j++){
    if(cells[j][i]) {fprintf(stderr,"overlap at %d %d row %d size %dx%d, %c over %c\n",i,j,row,width,height,c&127,cells[j][i]&127);abort();}
    cells[j][i]=c;
  }
}
int main(void){
 int dims[][2]={{288,216},{576,216},{576,432},{256,190},{512,380},{288,432}};
 int owned[BAG_SLOTS],equipped[BAG_SLOTS],count[BAG_SLOTS];
 byte guns[BAG_GUNS]={0};
 char other[BAG_OTHER+1]={0};
 for(int d=0;d<6;d++){
  width=dims[d][0];height=dims[d][1];
  for(int fill=0;fill<3;fill++)for(int pad=0;pad<2;pad++)for(int series=0;series<2;series++){
    memset(other,'1'+fill,BAG_OTHER);
    int per=series?BAG_SECOND:BAG_COUNT;
    for(int i=0;i<BAG_SLOTS;i++){owned[i]=fill?65535:0;equipped[i]=fill?i+1:0;count[i]=fill?per:0;}
    for(row=0;row<=BAG_DONE;row++){
      if(row>BAG_TOTAL&&row<BAG_WALL&&!fill)continue;
      memset(cells,0,sizeof(cells));draws=0;
      SCR_TVBags(17,19,width,height,row,series,INT_MAX,INT_MAX,owned,equipped,guns,fill?255:0,fill?7:0,other,fill==2?"Unable to equip that title during the match. Test 0123456789":"",pad,120,FIELD_CHARGE,fill?per*BAG_SLOTS:0,count);
      assert(draws);
      nruns++;
    }
  }
 }
 printf("TV collection page bounds and integer text %d layouts passed\n",nruns);
}
