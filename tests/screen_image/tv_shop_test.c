/* Run the real shop and bag decoders and drawing code at the TV's output
 * resolution. The optional trace feeds the visual test renderer. */
#include "../../src/client/cl_screen.c"
#include <assert.h>

client_static_t cls;
client_state_t cl;
viddef_t viddef;
static cvar_t hud;
static FILE *trace;
static int errors, count, players, slot, page, x0, sy0, x1, sy1;
static unsigned char busy[480][640];
static int checked;
/* Inspect the highlighted item only, so a price or icon elsewhere in
 * the panel cannot satisfy the selected-row checks. */
static struct {
    int x, y, right, bottom, icons, icon_left, text_right, length, prev_y;
    char text[128], picture[MAX_QPATH];
} selected;

static void fail(const char *why, int x, int y, int w, int h)
{
    if (++errors <= 24)
        fprintf(stderr, "%dp slot=%d page=%d %s at (%d,%d) %dx%d\n",
            players, slot, page, why, x, y, w, h);
}

void Draw_SetUIOpacity(float a) {}
void Draw_GetPicSize(int *w, int *h, const char *name) { *w = *h = 32; }
void Draw_Fill(int x, int y, int w, int h, int c)
{
    if (x < x0 || x+w > x1 || y < sy0 || y+h > sy1) fail("fill outside viewport",x,y,w,h);
    if (c == PP_UI_FOCUS && page < 0 && page != -7)
    {
        selected.x = x; selected.y = y;
        selected.right = x+w; selected.bottom = y+h;
    }
    if (trace) fprintf(trace,"F %d %d %d %d %d\n",x,y,w,h,c);
}
void Draw_StretchPic(int x, int y, int w, int h, const char *name)
{
    if (x < x0 || x+w > x1 || y < sy0 || y+h > sy1) fail("art outside viewport",x,y,w,h);
    if (players > 1 && selected.right && x >= selected.x && x+w <= selected.right &&
        y >= selected.y && y+h <= selected.bottom)
    {
        selected.icons++;
        selected.icon_left = x;
        Q_strlcpy(selected.picture,name,sizeof(selected.picture));
        if (x + w < selected.right - 14 || w < 20 || h < 20)
            fail("small or misaligned selected portrait",x,y,w,h);
    }
    if (trace) fprintf(trace,"P %d %d %d %d %s\n",x,y,w,h,name);
}
void Draw_PicScaled(int x, int y, const char *name, float s) { Draw_StretchPic(x,y,32*s,32*s,name); }
void Draw_CharScaled(int x, int y, int c, float s)
{
    int d = (int)(8*s);
    if (selected.right && y >= selected.y && y+d <= selected.bottom)
    {
        selected.text_right = Q_max(selected.text_right, x+d);
        if (selected.length && selected.prev_y != y && selected.length < (int)sizeof(selected.text)-1)
            selected.text[selected.length++] = ' ';
        selected.prev_y = y;
        if (selected.length < (int)sizeof(selected.text)-1)
            selected.text[selected.length++] = c & 127;
    }
    if ((c & 127)==32) return;
    if (s<1 || s!=(int)s) fail("non-native font",x,y,d,d);
    if (x < Q_max(32,x0) || y < Q_max(24,sy0) || x+d > Q_min(x1,608) || y+d > Q_min(sy1,456))
        fail("text outside TV safe area",x,y,d,d);
    int collision = 0;
    for (int j=Q_max(0,y); j<Q_min(y+d,480); j++)
        for (int i=Q_max(0,x); i<Q_min(x+d,640); i++)
        {
            if (busy[j][i]) collision=1;
            busy[j][i]=1;
        }
    if (collision) fail("overlapping character cells",x,y,d,d);
    if (trace) fprintf(trace,"C %d %d %d %d %d\n",x,y,d,d,c & 255);
    count++;
}
void DrawStringScaled(int x,int y,const char *s,float k)
{ for (; *s; x+=(int)(8*k),s++) Draw_CharScaled(x,y,*s,k); }
void DrawAltStringScaled(int x,int y,const char *s,float k)
{ for (; *s; x+=(int)(8*k),s++) Draw_CharScaled(x,y,*s ^ 128,k); }
void Com_DPrintf(const char *fmt, ...) {}
void Com_Printf(const char *fmt, ...) {}
qboolean Key_UsingGamepad(void) { return true; }
qboolean Key_IsGameBirdPad(int pad) { return false; }
char *keybindings[K_LAST];
char *Key_KeynumToString(int k) { return "E"; }
char *Key_KeynumToString_Joy(int k, int pad) { return "A"; }
ss_local_player_t *SS_GetSlot(int i) { return NULL; }
const char *SS_PadBindingOverride(const ss_local_player_t *s,int key) { return NULL; }

/* Match QM_SendScores and QM_SendLayout. The server sends the last seven
 * weapons, all twelve refill rows and up to twelve scores in one packet. */
static void server_page(char *layout, size_t size, int which)
{
    static const char *const weapons[] = {
        "Shotgun", "Super Shotgun", "Grenade Launcher", "Rocket Launcher",
        "Sniper Rifle", "Flame Thrower", "Thunderhead"
    };
    static const char *const refills[] = {
        "Health", "Armor", "Light", "Heavy", "Shells", "Sniper", "40mm",
        "Grenades", "Mines", "Rockets", "Napalm", "Mortar"
    };
    if (which <= -11)
    {
        static const char *const upgrades[] = {
            "Reinforced Body", "Reinforced Vest", "Bandolier", "Demolition Pouch", "Heavy Ordnance Pack"
        };
        Q_strlcpy(layout, "quartermaster qmup 00000 xv 16 yv 32 string2 \"0 Sprues\" "
            "yv 44 string \"Earned 0 combat + 0 found\" ",size);
        for (int i=0; i<ARRLEN(upgrades); i++)
        {
            int focus = i == -11-which;
            Q_strlcat(layout,va("yv %d %s \"%c %-20s %3s>%-3s %4d *\" ",
                78 + 13*i, focus ? "string2" : "string", focus ? '>' : ' ', upgrades[i], "0", "I", 100),size);
        }
        Q_strlcat(layout,"yv 155 string \"Capacity    100 -> 125\" yv 167 string \"+25 health on purchase\" "
            "yv 192 string \"  Close\" yv 206 string \"* Need more Sprues\" qmweapons qmlocker qmkit ",size);
        return;
    }
    if (which==-7)
    {
        Q_strlcpy(layout, "quartermaster qmscores xv 16 yv 15 string2 \"SCORES   8/16 READY   5520 Sprues\" "
            "yv 34 string \" #  PLAYER             SCORE  STATUS\" ",size);
        for(int i=0;i<12;++i)
            Q_strlcat(layout,va("yv %d %s \"%3d %-15s %7d   %s\" ",
                49+12*i, i==10?"string2":"string", i+1, i==10?"Quartermaster99":"Boot Camp",
                588-60*i,i<8?"READY":"SHOP"),size);
        Q_strlcat(layout,"yv 197 string \"UP/DOWN   PAGE 1 OF 2\" yv 216 string2 \"A/RT SELECT   UNREADY\" qmdm ",size);
        return;
    }
    int weapon = which==-8, ready = which==-10;
    Q_strlcpy(layout,weapon ? "quartermaster qmweap weapon_thunderhead xv 16 " :
        "quartermaster qmres xv 16 ",size);
    Q_strlcat(layout,"yv 16 string2 \"MISSION COMPLETE / QUARTERMASTER\" yv 32 string2 \"219 Sprues\" ",size);
    Q_strlcat(layout,weapon ? "yv 61 string2 \"WEAPONS 6-12/12\" " :
        "yv 61 string2 \"Upgrades [RESUPPLY] Weapons\" ",size);
    int rows=weapon ? ARRLEN(weapons) : ARRLEN(refills);
    for(int i=0;i<rows;++i)
    {
        int focus=!ready && i==rows-1;
        char marker=focus?'>':' ';
        Q_strlcat(layout,va("yv %d %s ",78+i*10,focus?"string2":"string"),size);
        if(weapon) Q_strlcat(layout,va("\"%c %-26.26s %4d\" ",marker,weapons[i],125+i*10),size);
        else Q_strlcat(layout,va("\"%c %-13s %4d/%-3d +%3d %4d\" ",marker,refills[i],
            i==11?5:4,i==11?6:100,i==11?1:10,20+i),size);
    }
    if(weapon) Q_strlcat(layout,"yv 155 string \"Includes 5 Shells\" ",size);
    Q_strlcat(layout, ready ? "yv 192 string2 \"> Ready           Squad ready 1/2\" " :
        "yv 192 string \"  Ready           Squad ready 1/2\" ",size);
    Q_strlcat(layout,"yv 220 string \"LB/LT RB TABS  A/RT SELECT  START READY\" qmweapons ",size);
    if(!weapon && !ready) Q_strlcat(layout,"qmsupply mortar ",size);
    Q_strlcat(layout,"qmkit ",size);
    assert(strlen(layout)<1024);
}

static void draw(int n,int seat,int which,int pad)
{
    static const char *const shop[] = {
        "qmup 20000 xv 16 yv 32 string2 \"500 Sprues\" "
        "yv 78 string2 \"> Reinforced Body       II>III    100\" "
        "yv 91 string \"  Bandolier             0>I       50\" "
        "yv 104 string \"  Demolition            0>I       50\" "
        "yv 117 string \"  Field Training        0>I       50\" "
        "yv 130 string \"  Lucky Soldier         0>I       50\" "
        "yv 155 string \"Now   Max health 150\" yv 167 string \"Next  Max health 175\" "
        "yv 192 string \"  Ready    Players ready 1/2\" "
        "yv 206 string \"Select to buy +25 max HP for 100 Sprues\" qmdm ",
        "qmperks xv 16 yv 32 string2 \"1500 Sprues\" "
        "yv 132 string \"  Grappling Hook               250\" "
        "yv 141 string2 \"> Crackshot                 300 *\" "
        "yv 169 string \"33% less spread, including vehicles.\" "
        "yv 180 string \"Perks 1/2\" yv 192 string \"  Ready\" qmdm ",
        "qmcapperks xv 16 yv 32 string2 \"175 Sprues\" "
        "yv 61 string2 \"PERKS 2/3       RANK         COST\" "
        "yv 78 string \"  Crackshot      I   EQUIPPED  75\" "
        "yv 88 string \"  Field Medic    I   EQUIPPED  75\" "
        "yv 98 string \"  Salvage        -             50\" "
        "yv 108 string \"  Scavenger      -             50\" "
        "yv 118 string \"  Combat Diver   -             50\" "
        "yv 128 string2 \"> Thermal Vision II  OWNED    125\" "
        "yv 155 string \"Now   Aim to scan 384 units\" "
        "yv 167 string \"Next  Aim to scan 512 units\" qmcard 6 \"Thermal Vision\" "
        "yv 192 string \"  Ready           Squad ready 1/2\" qmweapons qmkit ",
        "qmbagtab xv 16 yv 32 string2 \"225 Sprues\" qmdm qmspawn qmrules 39 55555 ",
        "qmup 00000 xv 16 yv 192 string2 \"> Respawn\" qmdm qmspawn ",
        "qmres xv 16 yv 32 string2 \"99999 Sprues\" yv 78 string2 \"> First aid         15\" "
        "yv 192 string \"  Ready\" qmweapons qmkit ",
    };
    char layout[2048];
    players=n; slot=seat; page=which;
    int width=n>2?320:640, height=n>1?240:480;
    x0 = seat % (640/width) * width; x1=x0+width;
    sy0 = seat / (640/width) * height; sy1=sy0+height;
    memset(busy,0,sizeof(busy)); count=0;
    memset(&selected,0,sizeof(selected));
    if (page<=-7) server_page(layout,sizeof(layout),page);
    else if (page<0)
        snprintf(layout,sizeof(layout),"quartermaster %s",shop[-page-1]);
    else
    {
        char other[BAG_OTHER+1]; memset(other,'2',BAG_OTHER); other[BAG_OTHER]=0;
        snprintf(layout,sizeof(layout),
            "quartermaster qmbags %d 225 6 0 45 63 63 63 63 63 63 63 63 "
            "1 2 3 4 1 2 3 4 \"New skin unlocked\" \"%s\" \"0000000000000000\" 0 0 0 qmdm ",
            page,other);
    }
    SCR_DrawQuartermaster(layout,&cl.frame,&cl.qm_purchase,x0,sy0,width,height,pad);
    if (!count) fail("empty page",x0,sy0,width,height);
    if (n > 1 && page < 0 && page != -7)
    {
        int has_art = page != -5 && page != -6 && page != -10;
        if (selected.icons != has_art) fail("wrong inline icon count",selected.x,selected.y,0,0);
        if (selected.icons && selected.text_right >= selected.icon_left)
            fail("text enters portrait",selected.text_right,selected.y,0,0);
        if (page <= -11 && !strstr(selected.text, "0>I 100 *"))
            fail("lost tier, price or star",selected.x,selected.y,0,0);
        if (page == -11 && (strcmp(selected.picture,"pp_qm_body_1.jpg") ||
            !strstr(selected.text,"Reinforced Body")))
            fail("missing Reinforced Body name or tier I art",selected.x,selected.y,0,0);
    }
    checked++;
}

int main(int argc, char **argv)
{
    setenv("GAMEBIRD_TV_MODE","1",1);
    viddef.width=640; viddef.height=480;
    cls.state=ca_active; cls.realtime=3400;
    cl.refresh_prepped=true; scr_initialized=true;
    hud.value=1; r_hudscale=scr_gamebird_hud=&hud;
    cl.frame.playerstate.stats[STAT_LAYOUTS]=LAYOUT_QUARTERMASTER|LAYOUT_LOCAL_SHOP;
    quartermaster_intro.skipped=true;
    int cases[]={-11,1,-2,8,0,BAG_WALL,BAG_ARMORY,BAG_STYLE,-3,-4,-5,-6,
        BAG_WALL+13,BAG_ARMORY+13,BAG_DONE,BAG_TOTAL+1,-7,-8,-9,-10,-1,-12,-13,-14,-15};
    for(int n=1;n<=4;n++)
    {
        if(argc==2) trace=stdout;
        for(int i=0;i<ARRLEN(cases);i+=n) {
            if(trace) fprintf(trace,"B %d %d\n",n,i);
            for(int seat=0;seat<n;seat++) draw(n,seat,cases[(i+seat)%ARRLEN(cases)],1);
        }
        trace=NULL;
        for(int seat=0;seat<n;seat++) for(int i=0;i<ARRLEN(cases);i++)
            for(int pad=0;pad<2;pad++) draw(n,seat,cases[i],pad);
    }
    fprintf(stderr,"%d TV shop views, %d layout violations\n",checked,errors);
    return errors!=0;
}
