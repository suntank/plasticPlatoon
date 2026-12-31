#include "../../src/client/cl_splitscreen.c"
#include <assert.h>
client_static_t cls;
client_state_t cl;
viddef_t viddef;
qboolean japanese_confirm;
char *keybindings[K_LAST];
qboolean IN_NumpadIsOn(void) {return false;}
float Cvar_VariableValue(const char *name){return 1;}
int draws;
ss_viewport_t outer,box;
byte letters[480][640];
static int trials;
void begin(void){memset(letters,0,sizeof(letters));draws=0;trials++;}
void Draw_Fill(int x,int y,int w,int h,int c){
    assert(x>=outer.x && y>=outer.y && w>0 && h>0 && x+w<=outer.x+outer.w && y+h<=outer.y+outer.h);
}
void Draw_CharScaled(int x,int y,int num,float scale){
    assert(scale==1||scale==2); int w=8*scale;
    assert(x>=box.x && y>=box.y && x+w<=box.x+box.w && y+w<=box.y+box.h);
    for(int a=y;a<y+w;a++)for(int b=x;b<x+w;b++)assert(!letters[a][b]++);
    draws++;
}
void Com_Printf(const char *fmt, ...) {}
void Com_Error(int code, const char *fmt, ...) { abort(); }
char *Key_KeynumToString(int key) { return "Key"; }
qboolean Key_IsGameBirdPad(int pad) { return true; }
char *Key_KeynumToString_Joy(int key, int pad) { return "North"; }
int main(void){
    setenv("GAMEBIRD_TV_MODE","1",1);
    viddef.width=640;viddef.height=480;
    cl.frame.valid=true;
    cl.frame.playerstate.stats[STAT_LAYOUTS]=2|LAYOUT_COLLECTION|LAYOUT_DEATHMATCH|LAYOUT_LOCAL_SHOP;
    ss_state.slots[0].active=1;
    SS_SetDetectedGamepadCount(4);
    for(int count=2;count<=4;count++){
        ss_viewport_t v[4];
        SS_CalcViewports(count,640,480,v);
        for(int seat=0;seat<count;seat++){
            outer=v[seat];box=SCR_GameBirdHUDViewport(outer);
            assert(box.w==288||box.w==576);
            ss_local_player_t *slot=&ss_state.slots[seat];
            slot->active=1;slot->device_index=seat+2;slot->local_index=seat;
            snprintf(slot->profile.name,sizeof(slot->profile.name),"ABCDEFGHIJKLMNO");
            slot->frame = cl.frame; slot->connection_state = ca_active; slot->snapshot_valid=true;
            assert(SS_SessionActionCount(slot)==5);
            for(int i=0;i<5;i++){
                slot->menu_cursor=i;
                begin();SS_DrawTVSessionMenu(&box,slot);assert(draws>20);
            }
            for(int i=0;i<3;i++) for(int j=0;j< (i==2?40:i?13:11);j++){
                slot->profile_menu.page=i;
                slot->profile_menu.character=j;
                slot->profile_menu.row=j;
                slot->profile_menu.mapping=j;
                begin();M_SplitProfile_Draw(slot,box.x,box.y,box.w,box.h);assert(draws>30);
            }
            for(int i=0;i<25;i++){
                cl.inventory[i]=1000+i;
                strcpy(cl.configstrings[CS_ITEMS+i],"Special deployable grenade");
                cl.frame.playerstate.stats[STAT_SELECTED_ITEM]=i;
                begin();SS_DrawViewportInventory(0,&outer,1);assert(draws>20);
            }
        }
    }
    printf("OK: %d pause, options, button map, name grid and inventory screens over two/three/four players. Safe bounds. Integral font pixels. No overlapping glyphs.\n",trials);
}
