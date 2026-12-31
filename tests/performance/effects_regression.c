/* Executable regressions over the production effect/parser/routing functions.
 * SDL, audio, graphics and BSP I/O are stubbed; effect algorithms are not.
 * GPL-2.0-or-later. */
#include <assert.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/client/cl_splitscreen.c"
#include "../../src/client/cl_tempentities.c"
#include "../../src/client/header/player_muzzle_points.h"

viddef_t viddef;
client_state_t cl;
client_static_t cls;
char cl_weaponmodels[MAX_CLIENTWEAPONMODELS][MAX_QPATH];
int num_cl_weaponmodels;
centity_t *cl_entities;
int cl_numentities;
entity_state_t *cl_entity_parse_stream;
entity_state_t cl_parse_entities[MAX_PARSE_ENTITIES];
sizebuf_t net_message;
int num_power_sounds;
server_t sv;
server_static_t svs;
game_export_t *ge;
static game_export_t test_game;
static client_t test_clients[3];
static edict_t test_edicts[4];
static cvar_t zero = {.string = "0", .value = 0};
cvar_t *horplus = &zero;
static cvar_t one = {.string = "1", .value = 1};
static cvar_t three = {.string = "3", .value = 3};
static cvar_t renderer = {.string = "gl1"};
cvar_t *vid_renderer = &renderer;
cvar_t *cl_paused = &zero, *cl_r1q2_lightstyle = &zero, *cl_timedemo = &zero, *cl_footsteps = &one;
struct model_s *gun_model;
cvar_t *cl_gun = &one;
cvar_t *cl_limitsparksounds = &zero, *cl_laseralpha = &one;
cvar_t *maxclients = &three, *hand = &zero, *cl_vwep = &one;
static unsigned int random_state = 1, random_calls;
static unsigned int sound_calls, submitted_particles, submitted_entities, submitted_lights;
static vec3_t last_light_color;
static float last_light_intensity;
static char first_sound_name[MAX_QPATH];
static char last_sound_name[MAX_QPATH];
static float last_sound_offset;
static int last_sound_channel;
static char last_model_name[MAX_QPATH];
static particle_t submissions[MAX_PARTICLES];
static entity_t entity_submissions[MAX_ENTITIES];
static byte test_pvs = 0xff;
static qboolean connected_areas[4] = {true, true, true, true};
static int test_loopback_slot, transmitted_slot;
static unsigned int transmit_calls;
static byte transmitted_command[MAX_MSGLEN];
static int transmitted_length;
static qboolean load_muzzle_profile;
static const char *test_lerpmodels="1";
const char *Cvar_VariableString(const char *name) { return !strcmp(name,"r_lerpmodels") ? test_lerpmodels : ""; }

int randk(void) { ++random_calls; random_state = random_state * 1664525u + 1013904223u; return (int)(random_state & 0x7fffffffu); }
float frandk(void) { return (randk() & 32767) * (1.0f / 32767.0f); }
float crandk(void) { return (randk() & 32767) * (2.0f / 32767.0f) - 1.0f; }
void Com_Error(int code, const char *fmt, ...) { va_list args; (void)code; va_start(args,fmt); vfprintf(stderr,fmt,args); va_end(args); abort(); }
void Com_Printf(const char *fmt, ...) { (void)fmt; }
void Com_DPrintf(const char *fmt, ...) { (void)fmt; }
void V_AddParticle(vec3_t origin, unsigned int color, float alpha) { particle_t *p = &submissions[submitted_particles++]; assert(submitted_particles <= MAX_PARTICLES); VectorCopy(origin,p->origin); p->color=color; p->alpha=alpha; }
void V_AddEntity(entity_t *ent) { assert(submitted_entities < MAX_ENTITIES); entity_submissions[submitted_entities++]=*ent; }
static vec3_t last_light_origin;
void V_AddLight(vec3_t org, float intensity, float r, float g, float b) { VectorCopy(org, last_light_origin);last_light_intensity=intensity;VectorSet(last_light_color,r,g,b);++submitted_lights; }
struct model_s *R_RegisterModel(const char *name) { snprintf(last_model_name,sizeof(last_model_name),"%s",name); return (struct model_s *)(uintptr_t)1; }
struct image_s *R_RegisterSkin(const char *name) { (void)name; return (struct image_s *)(uintptr_t)1; }
struct image_s *Draw_FindPic(const char *name) { (void)name; return (struct image_s *)(uintptr_t)1; }
float CalcFov(float fov, float width, float height) { return atan(height / (width / tan(fov * M_PI / 360))) * 360 / M_PI; }
/* Material selection is covered by color_skins_test; this fixture stubs
 * graphics resources while exercising the real effect submission paths. */
struct image_s *CL_EnemyModelSkin(const char *path, int skin, int flags) { (void)path; (void)skin; (void)flags; return NULL; }
struct image_s *CL_ProjectileSkin(const char *path, int skin) { (void)path; (void)skin; return NULL; }
static struct image_s *test_zombie_skin;
struct image_s *CL_ZombieGear(const clientinfo_t *ci) { (void)ci; return test_zombie_skin; }
struct image_s *CL_ZombiePaint(const clientinfo_t *ci) { (void)ci; return NULL; }
static const clientinfo_t *gear_owner;
struct image_s *CL_PlayerOwnedModelSkin(const clientinfo_t *ci, const char *path) {
    if (!gear_owner || ci != gear_owner) return NULL;
    if (!strcmp(path,PP_PARACHUTE_MODEL)) return (struct image_s *)(uintptr_t)10;
    if (!strcmp(path,PP_MOUNT_MODEL)) return (struct image_s *)(uintptr_t)11;
    if (!strcmp(path,"models/weapons/g_chain/tris.md2")) return (struct image_s *)(uintptr_t)12;
    return NULL;
}
struct image_s *CL_HelicopterPilotSkin(int playernum) { (void)playernum; return NULL; }
static struct image_s *test_weapon_skin;
struct image_s *CL_PlayerWeaponSkin(const clientinfo_t *ci, const char *path) { (void)ci; (void)path; return test_weapon_skin; }
const clientinfo_t *CL_ColorClientinfo(int playernum) { return &cl.clientinfo[playernum]; }
const char *CL_PlayerADSPic(const clientinfo_t *ci, const char *pic) { (void)ci; return pic; }
struct image_s *CL_PlayerLinkedWeaponSkin(const clientinfo_t *owner, const clientinfo_t *source, int weapon) { (void)owner; (void)source; (void)weapon; return NULL; }
struct sfx_s *S_RegisterSound(const char *name) { snprintf(last_sound_name,sizeof(last_sound_name),"%s",name); return (struct sfx_s *)(uintptr_t)1; }
void CL_StartBriefingSubtitles(int sound_num) { (void)sound_num; }
void CL_UpdateClawHint(cl_player_tips_t *tips, const player_state_t *ps) { (void)tips; (void)ps; }
const pp_ladder_aim_t *CL_ViewLadderAim(int local_index) { (void)local_index; return NULL; }
void SCR_DrawViewportLayout(char *layout, const frame_t *frame, int playernum, int left, int top, int width, int height) { (void)layout; (void)frame; (void)playernum; (void)left; (void)top; (void)width; (void)height; }
void SCR_DrawCenterStringInRect(const char *str, int left, int top, int width, int height, float scale) { (void)str; (void)left; (void)top; (void)width; (void)height; (void)scale; }
void SCR_CheckDrawPrimaryCenterStringInRect(int left, int top, int width, int height, float scale) { (void)left; (void)top; (void)width; (void)height; (void)scale; }
void S_StartSound(vec3_t org, int entnum, int channel, struct sfx_s *sfx, float volume, float attenuation, float offset)
{
    (void)org; (void)entnum; (void)sfx; (void)volume; (void)attenuation;
    if (!sound_calls) {
        Q_strlcpy(first_sound_name, last_sound_name, sizeof(first_sound_name));
    }
    last_sound_offset = offset;
    last_sound_channel = channel;
    ++sound_calls;
}
void S_StartSoundSpaced(vec3_t org, int entnum, int channel, struct sfx_s *sfx, float volume,
    float attenuation, float offset, unsigned int spacing_ms)
{
    assert(spacing_ms == 50);
    S_StartSound(org, entnum, channel, sfx, volume, attenuation, offset);
}
int CM_PointLeafnum(vec3_t p) { return (int)p[0]; }
int CM_LeafCluster(int leaf) { return leaf; }
int CM_LeafArea(int leaf) { return leaf; }
int CM_PointContents(vec3_t p, int headnode) { (void)p; (void)headnode; return 0; }
trace_t CL_TraceSnapshot(const frame_t *frame, const entity_state_t *entities,
    int ignored_entity, int mask, vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end)
{
    trace_t trace = {.fraction = 1.0f};
    (void)frame; (void)entities; (void)ignored_entity; (void)mask;
    (void)start; (void)mins; (void)maxs;
    VectorCopy(end, trace.endpos);
    return trace;
}
byte *CM_ClusterPVS(int cluster) { (void)cluster; return &test_pvs; }
byte *CM_ClusterPHS(int cluster) { (void)cluster; return &test_pvs; }
qboolean CM_AreasConnected(int a, int b) { (void)a; return connected_areas[b]; }
static cvar_t flash_enabled = {.value = 1};
cvar_t *Cvar_Get(const char *name, const char *value, int flags)
{
    (void)value; (void)flags;
    return !strcmp(name, "cl_mflash_enabled") ? &flash_enabled : &zero;
}
int FS_FOpenFile(const char *name, fileHandle_t *f, qboolean game_only) { (void)name; (void)f; (void)game_only; return -1; }
int FS_FOpenFileTrusted(const char *name, fileHandle_t *f, qboolean game_only) { return FS_FOpenFile(name, f, game_only); }
void FS_FCloseFile(fileHandle_t f) { (void)f; }
const char *FS_GetFilenameForHandle(fileHandle_t f) { (void)f; return NULL; }
int FS_LoadFile(const char *path, void **buffer)
{
    FILE *f; long size;
    *buffer=NULL;
    if (!load_muzzle_profile || strcmp(path,"tuning/default.json")) return -1;
    f=fopen("baseq2/tuning/default.json","rb"); assert(f);
    assert(!fseek(f,0,SEEK_END)); size=ftell(f); assert(size>0);
    rewind(f); *buffer=malloc((size_t)size); assert(*buffer);
    assert(fread(*buffer,1,(size_t)size,f)==(size_t)size); fclose(f);
    return (int)size;
}
int FS_LoadFileTrusted(const char *path, void **buffer) { return FS_LoadFile(path, buffer); }
void FS_FreeFile(void *buffer) { free(buffer); }
void *Z_Realloc(void *ptr,int size) { (void)ptr; (void)size; assert(!"fixture entity buffers are preallocated"); return NULL; }
centity_t *CL_AllocEntity(int entnum) { assert(entnum>=0 && entnum<cl_numentities); return &cl_entities[entnum]; }
qboolean NET_CompareAdr(netadr_t a, netadr_t b) { return a.type==b.type && a.port==b.port && !memcmp(a.ip,b.ip,sizeof(a.ip)); }
int NET_GetLoopbackSlot(netsrc_t sock) { assert(sock==NS_CLIENT); return test_loopback_slot; }
void NET_SetLoopbackSlot(netsrc_t sock,int slot) { assert(sock==NS_CLIENT); test_loopback_slot=slot; }
void Netchan_Transmit(netchan_t *chan,int length,byte *data)
{
    assert(length==0 && data==NULL);
    ++transmit_calls; transmitted_slot=test_loopback_slot;
    transmitted_length=chan->message.cursize;
    assert(transmitted_length<=(int)sizeof(transmitted_command));
    memcpy(transmitted_command,chan->message.data,transmitted_length);
    SZ_Clear(&chan->message);
}

static void ResetOutput(void) { submitted_particles=submitted_entities=submitted_lights=0; memset(submissions,0,sizeof(submissions)); }
static void ResetEffects(void)
{
    CL_ResetEntityEffectQueue();
    memset(&cl,0,sizeof(cl)); memset(&cls,0,sizeof(cls));
    memset(&cl_effect_stats,0,sizeof(cl_effect_stats));
    zero.value=0; cl.time=1000; cls.framecount=10; cls.state=ca_active;
    cl.frame.valid=true; cl.frame.serverframe=10; cl.frame.servertime=1000;
    cl.lerpfrac=0.5f; cl_effect_render_slot=-1;
    cl_effect_only_slot=cl_effect_exclude_slot=0;
    CL_ClearEffects(); CL_ClearTEnts();
    random_state=1; random_calls=sound_calls=0; last_sound_name[0]=0; ResetOutput();
}

static void ResetRecipients(void)
{
    int i;
    memset(&sv,0,sizeof(sv)); memset(&svs,0,sizeof(svs));
    memset(&ss_state,0,sizeof(ss_state));
    memset(test_clients,0,sizeof(test_clients)); memset(test_edicts,0,sizeof(test_edicts));
    ss_state.session_active=true; ss_state.requested_players=2;
    svs.clients=test_clients; ge=&test_game;
    test_game.edicts=test_edicts; test_game.edict_size=sizeof(test_edicts[0]);
    SZ_Init(&sv.multicast,sv.multicast_buf,sizeof(sv.multicast_buf));
    for(i=0;i<3;++i) {
        test_clients[i].state=cs_spawned;
        test_clients[i].netchan.remote_address.type=i<2?NA_LOOPBACK:NA_IP;
        test_clients[i].netchan.remote_address.port=(unsigned short)BigShort(i+1);
        SZ_Init(&test_clients[i].datagram,test_clients[i].datagram_buf,sizeof(test_clients[i].datagram_buf));
        SZ_Init(&test_clients[i].netchan.message,test_clients[i].netchan.message_buf,sizeof(test_clients[i].netchan.message_buf));
        test_edicts[i+1].s.origin[0]=(float)i;
        connected_areas[i]=true;
        if(i<2) { ss_state.slots[i].active=true; ss_state.slots[i].state=SS_SLOT_ACTIVE;
            ss_state.slots[i].local_index=i; ss_state.slots[i].loopback_slot=i;
            ss_state.slots[i].playernum=i; ss_state.slots[i].connection_state=ca_active;
            ss_state.slots[i].frame=cl.frame; }
    }
    test_pvs=0xff;
}

static void SendExplosion(multicast_t mode)
{
    vec3_t origin={0,0,0};
    MSG_WriteByte(&sv.multicast,svc_temp_entity);
    MSG_WriteByte(&sv.multicast,TE_ROCKET_EXPLOSION);
    MSG_WritePos(&sv.multicast,origin);
    SV_Multicast(origin,mode);
}

static void Deliver(int slot, qboolean reliable)
{
    sizebuf_t *msg=reliable?&test_clients[slot].netchan.message:&test_clients[slot].datagram;
    MSG_BeginReading(msg);
    while(msg->readcount<msg->cursize) {
        assert(MSG_ReadByte(msg)==svc_temp_entity);
        if(slot==0) { net_message=*msg; CL_ParseTEnt(); *msg=net_message; }
        else SS_ParseSharedTempEntity(&ss_state.slots[slot],msg);
    }
    SZ_Clear(msg);
}

static void TestOccurrences(void)
{
    ResetEffects(); ResetRecipients();
    SendExplosion(MULTICAST_PVS);
    assert(test_clients[0].datagram.cursize==8 && test_clients[1].datagram.cursize==0 && test_clients[2].datagram.cursize==8);
    Deliver(0,false); Deliver(1,false);
    assert(cl_effect_stats.temp_events_parsed==1 && cl_effect_stats.particles_created==296 && sound_calls==1);
    ResetEffects(); ResetRecipients(); test_pvs=2;
    SendExplosion(MULTICAST_PVS); Deliver(0,false); Deliver(1,false);
    assert(cl_effect_stats.temp_events_parsed==1 && cl_effect_stats.particles_created==296);
    ResetEffects(); ResetRecipients();
    SendExplosion(MULTICAST_ALL); SendExplosion(MULTICAST_ALL);
    Deliver(0,false); Deliver(1,false);
    assert(cl_effect_stats.temp_events_parsed==2 && cl_effect_stats.particles_created==592);
    ++sv.framenum; ++cl.frame.serverframe; SendExplosion(MULTICAST_ALL);
    cls.framecount+=37; cl.time+=100; Deliver(1,false); Deliver(0,false);
    assert(cl_effect_stats.temp_events_parsed==3 && cl_effect_stats.particles_created==888);
    /* Session/map resets introduce no cached occurrence identity to collide. */
    ResetEffects(); ResetRecipients(); SendExplosion(MULTICAST_ALL_R);
    Deliver(0,true); Deliver(1,true); assert(cl_effect_stats.temp_events_parsed==1);
    /* Reliable delivery includes clients still loading/reconnecting, exactly
     * as the ordinary multicast send path does. Unreliable requires spawned. */
    ResetEffects(); ResetRecipients();
    test_clients[0].state=test_clients[1].state=cs_connected;
    cls.state=ca_connected;
    ss_state.slots[1].connection_state=ca_connected;
    SendExplosion(MULTICAST_ALL_R);
    assert(test_clients[0].netchan.message.cursize==8 && test_clients[1].netchan.message.cursize==0);
    Deliver(0,true); assert(cl_effect_stats.temp_events_parsed==1);
    SendExplosion(MULTICAST_ALL);
    assert(test_clients[0].datagram.cursize==0 && test_clients[1].datagram.cursize==0);
    ResetEffects(); ResetRecipients(); ss_state.slots[1].state=SS_SLOT_DROPPED;
    test_pvs=2; SendExplosion(MULTICAST_PVS); assert(test_clients[1].datagram.cursize==0);
    ResetEffects(); ResetRecipients(); test_clients[0].datagram.cursize=test_clients[0].datagram.maxsize;
    SendExplosion(MULTICAST_ALL); assert(test_clients[1].datagram.cursize==8); Deliver(1,false);
    assert(cl_effect_stats.temp_events_parsed==1);
    /* SZ_Write can reset cursize after overflow, but packet sending discards
     * the entire buffer while overflowed remains true. Never select it. */
    ResetEffects(); ResetRecipients(); test_clients[0].datagram.overflowed=true;
    SendExplosion(MULTICAST_ALL);
    assert(test_clients[0].datagram.cursize==0 && test_clients[1].datagram.cursize==8);
    Deliver(1,false); assert(cl_effect_stats.temp_events_parsed==1);
    ResetEffects(); ResetRecipients(); test_clients[0].netchan.message.overflowed=true;
    SendExplosion(MULTICAST_ALL_R);
    assert(test_clients[0].netchan.message.cursize==0 && test_clients[1].netchan.message.cursize==8);
    Deliver(1,true); assert(cl_effect_stats.temp_events_parsed==1);
    ResetEffects(); ResetRecipients(); connected_areas[0]=false;
    SendExplosion(MULTICAST_PVS); assert(test_clients[0].datagram.cursize==0 && test_clients[1].datagram.cursize==8);
    Deliver(1,false); assert(cl_effect_stats.particles_created==296);
    /* A dropped primary still owns and consumes the host connection. */
    ResetEffects(); ResetRecipients(); ss_state.slots[0].state=SS_SLOT_DROPPED;
    SendExplosion(MULTICAST_ALL); Deliver(0,false); assert(cl_effect_stats.particles_created==296);
    /* Remote and non-temp commands keep their original recipients/bytes. */
    ResetEffects(); ResetRecipients();
    MSG_WriteByte(&sv.multicast,svc_muzzleflash); MSG_WriteShort(&sv.multicast,1); MSG_WriteByte(&sv.multicast,MZ_BLASTER);
    { vec3_t org={0,0,0}; SV_Multicast(org,MULTICAST_ALL); }
    assert(test_clients[0].datagram.cursize==4 && test_clients[1].datagram.cursize==4 && test_clients[2].datagram.cursize==4);
    /* Reconnect may reorder server slots; primary demo bytes stay present. */
    ResetEffects(); ResetRecipients();
    test_clients[0].netchan.remote_address.port=(unsigned short)BigShort(2);
    test_clients[1].netchan.remote_address.port=(unsigned short)BigShort(1);
    SendExplosion(MULTICAST_ALL);
    assert(test_clients[0].datagram.cursize==0 && test_clients[1].datagram.cursize==8);
    /* Standard server-demo storage records one original multicast. */
    ResetEffects(); ResetRecipients();
    { byte recorded[32]; FILE *marker=tmpfile(); assert(marker); svs.demofile=marker;
      SZ_Init(&svs.demo_multicast,recorded,sizeof(recorded)); SendExplosion(MULTICAST_ALL);
      assert(svs.demo_multicast.cursize==8 && !memcmp(recorded,test_clients[2].datagram.data,8));
      fclose(marker); svs.demofile=NULL; }
    puts("PASS event occurrences: shared, secondary-only, identical/successive, delayed, resets, reliability, area gating, overflow fallback");
}

static cparticle_t *AddTestParticle(qboolean instant)
{
    cparticle_t *p=CL_AllocParticle(); assert(p);
    memset(p->org,0,sizeof(p->org)); memset(p->vel,0,sizeof(p->vel)); memset(p->accel,0,sizeof(p->accel));
    p->time=cl.time; p->alpha=1; p->alphavel=instant?INSTANT_PARTICLE:-1; p->color=7;
    return p;
}

static void TestParticleFrame(void)
{
    uint64_t updates; unsigned int rng;
    particle_t first[2];
    ResetEffects(); AddTestParticle(false); AddTestParticle(true);
    assert(CL_BeginSharedEffects()); CL_PrepareParticles();
    updates=cl_effect_stats.particle_updates; rng=random_calls;
    cl_effect_render_slot=1; CL_AddParticles(); assert(submitted_particles==2); memcpy(first,submissions,sizeof(first));
    ResetOutput(); cl_effect_render_slot=0; CL_AddParticles(); assert(submitted_particles==2 && !memcmp(first,submissions,sizeof(first)));
    assert(cl_effect_stats.particle_updates==updates && random_calls==rng && !CL_BeginSharedEffects());
    zero.value=1; ++cls.framecount; assert(!CL_BeginSharedEffects()); ResetOutput(); CL_AddParticles(); assert(submitted_particles==2);
    zero.value=0; ++cls.framecount; cl.time+=17; assert(CL_BeginSharedEffects()); CL_PrepareParticles();
    ResetOutput(); CL_AddParticles(); assert(submitted_particles==1 && cl_effect_stats.particles_expired==1);
    ++cls.framecount; cl.time+=2000; assert(CL_BeginSharedEffects()); CL_PrepareParticles();
    assert(cl_effect_stats.active_particles==0 && cl_effect_stats.prepared_particles==0);
    puts("PASS particles: identical instant output in both orders, read-only draw, pause/resume, irregular cadence");
}

static centity_t test_entities[4][16];

static void TestAuthoredWeaponADS(void)
{
    const char *models[] = {"v_machn", "v_blast", "v_shotg", "v_shotg2", "v_chain", "v_launch", "v_rocket", "v_rail", "v_hyperb", "v_bfg", "v_smg", "v_thunderhead"};
    const int configs[] = {PP_MODEL_ADS_RIFLE, PP_MODEL_ADS_PISTOL,
        PP_MODEL_ADS_SHOTGUN, PP_MODEL_ADS_SSHOTGUN, PP_MODEL_ADS_M60, PP_MODEL_ADS_GLAUNCHER,
        PP_MODEL_ADS_RLAUNCHER, PP_MODEL_ADS_SNIPER, PP_MODEL_ADS_FLAMETHROWER, PP_MODEL_ADS_MORTAR,
        PP_MODEL_ADS_SMG, PP_MODEL_ADS_THUNDERHEAD};
    ResetEffects();
    cl.frame.playerstate.gunindex=1;
    for (unsigned weapon=0; weapon<sizeof(models)/sizeof(*models); ++weapon) {
        pp_model_ads_config_t expected=PP_ModelADSConfig(configs[weapon]);
        pp_model_ads_config_t actual;
        snprintf(cl.configstrings[CS_MODELS+1],MAX_QPATH,
            "models/weapons/%s/tris.md2",models[weapon]);
        cl.frame.playerstate.fov=configs[weapon]==PP_MODEL_ADS_SNIPER ? 90.f/8.f : 45.f;
        assert(CL_UsesModelADS(&cl.frame.playerstate));
        assert(CL_KeepsADSCrosshair(&cl.frame.playerstate)==(configs[weapon]==PP_MODEL_ADS_MORTAR));
        assert(!CL_GetADSOverlayPicName());
        assert(!SS_GetADSOverlayPicName(&cl.frame.playerstate));
        actual=CL_GetModelADSConfig(&cl.frame.playerstate);
        assert(actual.forward==expected.forward && actual.right==expected.right && actual.up==expected.up);
        assert(actual.muzzle_forward==expected.muzzle_forward &&
            actual.muzzle_right==expected.muzzle_right && actual.muzzle_up==expected.muzzle_up);
        assert(actual.animated==expected.animated);
        assert(actual.recoil_back==expected.recoil_back);
        assert(cl.frame.playerstate.fov==(configs[weapon]==PP_MODEL_ADS_SNIPER ? 90.f/8.f : 45.f));
    }
    strcpy(cl.configstrings[CS_MODELS+1],"models/weapons/v_handgr/tris.md2");
    assert(!CL_UsesModelADS(&cl.frame.playerstate));
    assert(!strcmp(CL_GetADSOverlayPicName(),"ads_handgrenade.png"));
    assert(!strcmp(SS_GetADSOverlayPicName(&cl.frame.playerstate),"ads_handgrenade.png"));
    puts("PASS authored weapon ADS: all twelve guns select model sights/offsets in single/split views; sniper zoom and hand-grenade overlay remain");
}

static void TestPlayerMuzzleFlashes(void)
{
    const int weapons[] = {MZ_BLASTER, MZ_HYPERBLASTER, MZ_MACHINEGUN,
        MZ_CHAINGUN1, MZ_CHAINGUN2, MZ_CHAINGUN3, MZ_SHOTGUN, MZ_SHOTGUN2,
        MZ_SSHOTGUN, MZ_RAILGUN, MZ_ETF_RIFLE, MZ_ROCKET, MZ_GRENADE, MZ_BFG, MZ_SMG, MZ_SMG2,
        MZ_THUNDERHEAD};
    byte data[8];
    size_t i;
    int thirdperson;
    extern cvar_t *cl_mflash_thirdperson_up, *cl_mflash_thirdperson_crouch_down;

    load_muzzle_profile=false; CL_InitMuzzleFlashCvars();
    assert(!strcmp(CL_GetMuzzleFlashConfig(MZ_BLASTER,false)->image,"sprites/muzzleFlashSmall.png"));
    assert(!strcmp(CL_GetMuzzleFlashConfig(MZ_SHOTGUN2,false)->image,"sprites/muzzleFlashSmall.png"));
    CL_RegisterTEntModels();
    assert(!strcmp(last_model_name,"sprites/muzzleFlashSmall.png"));
    load_muzzle_profile=true; CL_InitMuzzleFlashCvars();
    assert(CL_GetMuzzleFlashConfig(MZ_HYPERBLASTER,false)->forward==20);
    assert(CL_GetMuzzleFlashConfig(MZ_HYPERBLASTER,true)->forward==27);
    assert(CL_GetMuzzleFlashConfig(MZ_SHOTGUN2,true)->forward==CL_GetMuzzleFlashConfig(MZ_SHOTGUN,true)->forward);

    cl_mflash_thirdperson_up = &zero;
    cl_mflash_thirdperson_crouch_down = &zero;
    for (i = 0; i < sizeof(weapons)/sizeof(weapons[0]); ++i) {
        for (thirdperson = 0; thirdperson < 2; ++thirdperson) {
            muzzle_flash_config_t *cfg;
            int effect = weapons[i] == MZ_SMG2 ? MZ_SMG : weapons[i];
            ResetEffects();
            cl_entities = test_entities[0]; cl_numentities = 16;
            memset(test_entities[0], 0, sizeof(test_entities[0]));
            cfg = CL_GetMuzzleFlashConfig(effect, thirdperson);
            memset(cfg, 0, sizeof(*cfg));
            cfg->enabled = true; cfg->forward = thirdperson ? 20 : 10;
            cfg->scale = 2; cfg->duration_ms = 50;
            strcpy(cfg->image, "sprites/muzzleFlashSmall.png");
            cl.playernum = thirdperson ? 0 : 1;
            SZ_Init(&net_message, data, sizeof(data));
            MSG_WriteShort(&net_message, 2); MSG_WriteByte(&net_message, weapons[i]);
            MSG_BeginReading(&net_message); CL_AddMuzzleFlash();
            assert(net_message.readcount == 3);
            if (weapons[i] == MZ_SHOTGUN) {
                assert(sound_calls == 2 && last_sound_channel == CHAN_AUTO);
                assert(!strcmp(last_sound_name, "weapons/pp_shotgun_pump.wav"));
                assert(last_sound_offset == 0.f);
            }
            if (weapons[i] == MZ_SMG) {
                assert(sound_calls == 1 && last_sound_channel == CHAN_AUTO);
                assert(strstr(last_sound_name, "weapons/smg_fire") == last_sound_name);
                assert(last_sound_offset == 0.f);
            }
            if (weapons[i] == MZ_SMG2) {
                assert(sound_calls == 2 && last_sound_channel == CHAN_AUTO);
                assert(strstr(first_sound_name, "weapons/smg_fire") == first_sound_name);
                assert(strstr(last_sound_name, "weapons/smg_fire") == last_sound_name);
                assert(strcmp(first_sound_name, last_sound_name));
                assert(last_sound_offset == .05f);
            }
            if (weapons[i] == MZ_THUNDERHEAD) {
                assert(sound_calls == 1 && last_sound_channel == CHAN_WEAPON);
                assert(!strcmp(last_sound_name, "weapons/shotgf1b.wav"));
            }
            assert(cl_explosions[0].type == (thirdperson ? ex_mflash_billboard : ex_mflash_cone_h));
            if (!thirdperson && (weapons[i]==MZ_BLASTER || weapons[i]==MZ_MACHINEGUN ||
                effect==MZ_SMG || effect==MZ_THUNDERHEAD ||
                weapons[i]==MZ_SHOTGUN || weapons[i]==MZ_SSHOTGUN || weapons[i]==MZ_ROCKET || weapons[i]==MZ_RAILGUN ||
                weapons[i]==MZ_HYPERBLASTER || weapons[i]==MZ_BFG ||
                weapons[i]==MZ_CHAINGUN1 || weapons[i]==MZ_CHAINGUN2 || weapons[i]==MZ_CHAINGUN3)) {
                /* Authored weapons share their actual model muzzle with the
                 * renderer, overriding the legacy tuning-only eye offset. */
                pp_model_ads_config_t pose=PP_ModelADSConfig(weapons[i]==MZ_BFG ? PP_MODEL_ADS_MORTAR :
                    effect==MZ_SMG ? PP_MODEL_ADS_SMG :
                    effect==MZ_THUNDERHEAD ? PP_MODEL_ADS_THUNDERHEAD :
                    weapons[i]==MZ_HYPERBLASTER ? PP_MODEL_ADS_FLAMETHROWER :
                    weapons[i]==MZ_RAILGUN ? PP_MODEL_ADS_SNIPER : weapons[i]==MZ_ROCKET ?
                    PP_MODEL_ADS_RLAUNCHER : (weapons[i]==MZ_CHAINGUN1 ||
                    weapons[i]==MZ_CHAINGUN2 || weapons[i]==MZ_CHAINGUN3) ? PP_MODEL_ADS_M60 : weapons[i]==MZ_SSHOTGUN ?
                    PP_MODEL_ADS_SSHOTGUN : weapons[i]==MZ_SHOTGUN ?
                    PP_MODEL_ADS_SHOTGUN : weapons[i]==MZ_BLASTER ?
                    PP_MODEL_ADS_PISTOL : PP_MODEL_ADS_RIFLE);
                float blend=CL_GetModelADSBlend(-1);
                assert(fabsf(cl_explosions[0].ent.origin[0] -
                    (pose.muzzle_forward+blend*pose.forward)) < .001f);
                assert(fabsf(cl_explosions[0].ent.origin[1] +
                    (pose.muzzle_right+blend*pose.right)) < .001f);
                assert(fabsf(cl_explosions[0].ent.origin[2] -
                    (pose.muzzle_up+blend*pose.up)) < .001f);
            } else {
                assert(fabsf(cl_explosions[0].ent.origin[0] - (thirdperson ? 20 : 10)) < 0.001f);
            }
            if (!thirdperson) assert(cl_explosions[1].type == ex_mflash_cone_v);
            if (weapons[i] == MZ_SMG) {
                MSG_BeginReading(&net_message); CL_AddMuzzleFlash();
                assert(sound_calls == 2 && strcmp(first_sound_name, last_sound_name));
            }
        }
    }
    puts("PASS player muzzle flashes: every weapon event spawns first- and third-person sprites");
}

static void SetupSplitMuzzleObservers(int players, int entnum)
{
    int view, history;
    ResetEffects(); ResetRecipients();
    ss_state.transport=SS_TRANSPORT_SPLITSCREEN;
    ss_state.session_active=true;
    ss_state.requested_players=players;
    memset(test_entities,0,sizeof(test_entities));
    for (history=0; history<2; ++history) {
        centity_t *ent=&test_entities[history][entnum];
        ent->serverframe=cl.frame.serverframe;
        ent->current.number=entnum; ent->current.modelindex=1;
        ent->current.origin[0]=100; ent->prev=ent->current;
    }
    for (view=0; view<players; ++view) {
        ss_local_player_t *slot=&ss_state.slots[view];
        slot->local_index=view; slot->playernum=view;
        slot->active=slot->snapshot_valid=true; slot->state=SS_SLOT_ACTIVE;
        slot->connection_state=ca_active; slot->frame=cl.frame;
        slot->frame.playerstate.fov=90;
        slot->entities=test_entities[view?1:0]; slot->entity_count=16;
    }
    cl_entities=test_entities[0]; cl_numentities=16; cl.playernum=0;
}

static void TestCompactMuzzleLight(void)
{
    const int observer_x[] = {100, 500, 900};
    float intensity[3];
    for (int i=0; i<3; ++i) {
        byte data[8];
        sizebuf_t msg;
        SetupSplitMuzzleObservers(4,1);
        viddef.width=viddef.height=240;
        ss_local_player_t *observer=&ss_state.slots[1];
        observer->frame.playerstate.pmove.origin[0]=observer_x[i]*8;
        muzzle_flash_config_t *cfg=CL_GetMuzzleFlashConfig(MZ_MACHINEGUN,true);
        cfg->enabled=true; cfg->scale=20; cfg->duration_ms=50;
        strcpy(cfg->image,"sprites/muzzleFlashSmall.png");
        SZ_Init(&msg,data,sizeof(data));
        MSG_WriteShort(&msg,1); MSG_WriteByte(&msg,MZ_MACHINEGUN);
        MSG_BeginReading(&msg); SS_ParseSharedMuzzleFlash(observer,&msg,false,false);
        cl_effect_render_slot=1; cl_entities=test_entities[1];
        CL_PrepareTEnts(); CL_AddTEnts(); CL_AddDLights();
        assert(submitted_entities==1 && sound_calls==1);
        intensity[i]=submitted_lights ? last_light_intensity : 0;
    }
    assert(intensity[0]>=100 && intensity[0]<116);
    assert(intensity[1]>0 && intensity[1]<intensity[0]);
    assert(intensity[2]==0);
    viddef.width=viddef.height=0;
}

static void TestScopedModelMuzzleFlashes(void)
{
    const int events[] = {MZ_CHAINGUN1, MZ_CHAINGUN2, MZ_CHAINGUN3, MZ_ROCKET, MZ_RAILGUN, MZ_HYPERBLASTER, MZ_BFG};
    vec3_t origin={0,0,0}, forward={1,0,0}, right={0,-1,0}, up={0,0,1}, velocity={0,0,0};
    for (unsigned event=0; event<sizeof(events)/sizeof(*events); ++event) {
        pp_model_ads_config_t pose=PP_ModelADSConfig(events[event]==MZ_BFG ? PP_MODEL_ADS_MORTAR :
            events[event]==MZ_HYPERBLASTER ? PP_MODEL_ADS_FLAMETHROWER :
            events[event]==MZ_RAILGUN ? PP_MODEL_ADS_SNIPER : events[event]==MZ_ROCKET ?
            PP_MODEL_ADS_RLAUNCHER : PP_MODEL_ADS_M60);
        for (int slot=0; slot<4; ++slot) {
            muzzle_flash_config_t *cfg;
            float blend;
            SetupSplitMuzzleObservers(4,slot+1);
            cl.frame.playerstate.fov=events[event]==MZ_RAILGUN ? 90.f/8.f : 45.f;
            /* Distinct aim amounts expose accidental one-based scope indexing. */
            for (int player=0; player<4; ++player)
                ss_state.slots[player].model_ads.progress=player/3.f;
            blend=PP_ModelADSAmount(&ss_state.slots[slot].model_ads);
            cfg=CL_GetMuzzleFlashConfig(events[event],false);
            memset(cfg,0,sizeof(*cfg));
            cfg->enabled=true; cfg->scale=2; cfg->duration_ms=50;
            strcpy(cfg->image,"sprites/muzzleFlashSmall.png");
            CL_SetEffectScope(slot,-1,false);
            flash_enabled.value=0;
            CL_SpawnMuzzleFlashSprite(origin,forward,right,up,velocity,
                events[event],false,blend>0.f,slot+1);
            assert(cl_explosions[0].type==ex_free);
            flash_enabled.value=1;
            CL_SpawnMuzzleFlashSprite(origin,forward,right,up,velocity,
                events[event],false,blend>0.f,slot+1);
            assert(cl_explosions[0].type==ex_mflash_cone_h);
            assert(fabsf(cl_explosions[0].ent.origin[0]-(pose.muzzle_forward+blend*pose.forward))<.001f);
            assert(fabsf(cl_explosions[0].ent.origin[1]+(pose.muzzle_right+blend*pose.right))<.001f);
            assert(fabsf(cl_explosions[0].ent.origin[2]-(pose.muzzle_up+blend*pose.up))<.001f);
            assert(cl.frame.playerstate.fov==(events[event]==MZ_RAILGUN ? 90.f/8.f : 45.f));
        }
    }
    puts("PASS M60/rocket/sniper/flame/mortar muzzle ADS: all seven fire events follow four independent scoped aim blends with sniper zoom intact");
}

static void TestMovingSplitViewMuzzle(void)
{
    SetupSplitMuzzleObservers(2,2);
    strcpy(cl.configstrings[CS_MODELS+1],"models/weapons/v_smg/tris.md2");
    ss_state.slots[1].frame.playerstate.gunindex=1;
    muzzle_flash_config_t *cfg=CL_GetMuzzleFlashConfig(MZ_SMG,false);
    cfg->enabled=true; cfg->duration_ms=100; cfg->scale=30; cfg->flash2_enabled=false;
    strcpy(cfg->image,"sprites/muzzleFlashSmall.png");
    SS_ParseLocalSlotMuzzleFlash(&ss_state.slots[1],2,MZ_SMG,true);
    assert(cl_explosions[0].muzzle_view_gun==1);
    CL_PrepareTEnts();

    const pp_model_ads_config_t pose=PP_ModelADSConfig(PP_MODEL_ADS_SMG);
    entity_t gun={.origin={15,24,9}, .angles={0,90,0}};
    cl.frame.playerstate.gunindex=1;
    cl_effect_render_slot=0;
    CL_AddViewTEnts(&gun);
    assert(submitted_entities==0);
    cl_effect_render_slot=1;
    CL_AddViewTEnts(&gun);
    assert(submitted_entities==2);
    for (int i=0;i<2;++i) {
        const entity_t *flash=&entity_submissions[i];
        assert(fabsf(flash->origin[0]-(15+pose.muzzle_right))<.001f);
        assert(fabsf(flash->origin[1]-(24+pose.muzzle_forward))<.001f);
        assert(fabsf(flash->origin[2]-(9+pose.muzzle_up))<.001f);
        assert((flash->flags & (RF_WEAPONMODEL|RF_DEPTHHACK))==(RF_WEAPONMODEL|RF_DEPTHHACK));
    }
    ResetOutput();
    gun.origin[0]+=10;
    gun.angles[YAW]=0;
    CL_AddViewTEnts(&gun);
    assert(submitted_entities==2);
    assert(fabsf(entity_submissions[0].origin[0]-(25+pose.muzzle_forward))<.001f);
    assert(fabsf(entity_submissions[0].origin[1]-(24-pose.muzzle_right))<.001f);
    ResetOutput();
    cl.frame.playerstate.gunindex=3;
    CL_AddViewTEnts(&gun);
    assert(submitted_entities==0);
    puts("PASS split muzzle placement: follows the owner's rendered weapon pose and FOV");
}

static void TestDualPistolViews(void)
{
    refdef_t view={0};
    for (int player=0; player<2; ++player) {
        SetupSplitMuzzleObservers(2,player+1);
        ss_local_player_t *slot=&ss_state.slots[player];
        player_state_t *ps=player ? &slot->frame.playerstate : &cl.frame.playerstate;
        strcpy(cl.configstrings[CS_MODELS+1],"models/weapons/v_blast/tris.md2");
        cl.model_draw[1]=(struct model_s *)(uintptr_t)1;
        ps->gunindex=1;
        slot->viewmodel_raise=1;
        ps->stats[STAT_DM_PERKS]=1<<PERK_DUAL_PISTOLS;
        test_weapon_skin=(struct image_s *)(uintptr_t)(7+player);
        assert(CL_DualPistols(ps) && CL_KeepsADSCrosshair(ps));
        pp_model_ads_config_t pose=CL_GetModelADSConfig(ps);
        assert(pose.right<0 && pose.right+pose.muzzle_right>3);

        entity_t gun;
        for (int offhand=0; offhand<2; ++offhand) {
            ResetOutput();
            ps->gunframe=offhand ? 5 : 11;
            slot->viewmodel_recoil=.8f;
            slot->model_ads.progress=(float)offhand;
            assert(SS_AddSlotViewWeapon(player,&view,ps,&gun));
            assert(submitted_entities==2);
            for (int i=0; i<2; ++i) {
                entity_t *e=&entity_submissions[i];
                assert(e->model==cl.model_draw[1] && e->flags&RF_WEAPONMODEL);
                assert(e->skin==test_weapon_skin && !(e->flags&RF_PP_INFECTED));
                assert(R_WeaponMirrored(e->flags,0)==i && R_WeaponMirrored(e->flags,1)!=i);
                assert(VectorCompare(e->origin,e->oldorigin));
            }
            assert(gun.origin[0]<entity_submissions[1-offhand].origin[0]);
            assert(R_WeaponMirrored(gun.flags,0)==offhand);
        }

        /* The left flash follows the left gun even on the primary viewport. */
        ResetOutput();
        cl.frame.playerstate=*ps;
        CL_SetEffectScope(player,-1,false);
        CL_PlayMuzzleFlash(1,MZ_BLASTER);
        CL_PrepareTEnts();
        cl_effect_render_slot=player;
        CL_AddViewTEnts(&gun);
        assert(submitted_entities>=2);
        for (unsigned i=0;i<submitted_entities;++i)
            assert(entity_submissions[i].flags&RF_OFFHAND);

        strcpy(cl.configstrings[CS_MODELS+1],"models/weapons/v_smg/tris.md2");
        assert(!CL_DualPistols(ps));
        strcpy(cl.configstrings[CS_MODELS+1],"models/weapons/v_blast/tris.md2");
        ps->stats[STAT_DM_PERKS]=0;
        assert(!CL_DualPistols(ps) && !CL_KeepsADSCrosshair(ps));
        ResetOutput();
        assert(SS_AddSlotViewWeapon(player,&view,ps,&gun));
        assert(submitted_entities==1 && !(gun.flags&RF_OFFHAND));
        test_weapon_skin=NULL;
    }
    puts("PASS dual pistols: per-player mirrored hands, aimed spacing, alternating kick and attached flash");
}

static void TestPrimaryViewHistory(void)
{
    SetupSplitMuzzleObservers(2,1);
    ss_local_player_t *host=&ss_state.slots[0];
    host->snapshot_valid=false; /* P1 receives frames in cl, just like solo. */
    cl.frame.valid=true;
    cl.frame.serverframe=12;
    cl.frame.playerstate.gunframe=6;
    cl.frames[11]=cl.frame;
    cl.frames[11].serverframe=11;
    cl.frames[11].playerstate.gunframe=5;
    cl.lerpfrac=0.25f;
    assert(SS_GetViewFrame(host)==&cl.frame);
    assert(SS_GetPreviousPlayerState(host)->gunframe==5);
    assert(SS_GetSlotViewLerp(host)==0.25f);
    strcpy(cl.configstrings[CS_MODELS+1],"models/weapons/v_knife/tris.md2");
    cl.model_draw[1]=(struct model_s *)(uintptr_t)1;
    cl.frame.playerstate.gunindex=cl.frames[11].playerstate.gunindex=1;
    refdef_t camera={0};
    entity_t gun;
    assert(SS_AddSlotViewWeapon(0,&camera,&cl.frame.playerstate,&gun));
    assert(gun.frame==6 && gun.oldframe==5 && gun.backlerp==0.75f);
    cl.frame.playerstate.stats[STAT_MATCH_MODE]=MATCH_ZOMBIES;
    cl.frame.playerstate.stats[STAT_OBJECTIVE_A+1]=1;
    test_weapon_skin=(struct image_s *)(uintptr_t)7;
    strcpy(cl.configstrings[CS_MODELS+1],"models/zombie/claws.md2");
    assert(SS_AddSlotViewWeapon(0,&camera,&cl.frame.playerstate,&gun));
    assert(!gun.skin && !(gun.flags & RF_PP_INFECTED));
    assert(gun.frame==6 && gun.oldframe==5 && gun.backlerp==0.75f);
    test_zombie_skin=(struct image_s *)(uintptr_t)8;
    cl.frame.playerstate.stats[STAT_DM_ULTIMATE]=ZULT_INVISIBILITY;
    cl.frame.playerstate.stats[STAT_DM_CHARGE]=-30;
    assert(SS_AddSlotViewWeapon(0,&camera,&cl.frame.playerstate,&gun));
    assert(gun.skin==test_zombie_skin && (gun.flags & RF_TRANSLUCENT));
    assert((gun.flags & RF_NOSHADOW) && gun.alpha==.11f);
    cl.frame.playerstate.stats[STAT_DM_CHARGE]=0;
    assert(SS_AddSlotViewWeapon(0,&camera,&cl.frame.playerstate,&gun));
    assert(gun.skin==test_zombie_skin && !(gun.flags & RF_TRANSLUCENT));
    strcpy(cl.configstrings[CS_MODELS+1],"models/zombie/fists.md2");
    cl.frame.playerstate.gunframe=20;
    cl.frames[11].playerstate.gunframe=19;
    assert(SS_AddSlotViewWeapon(0,&camera,&cl.frame.playerstate,&gun));
    assert(gun.frame==20 && gun.oldframe==19 && gun.backlerp==0.75f);
    cl.frame.playerstate.gunframe=6;
    cl.frames[11].playerstate.gunframe=5;
    test_zombie_skin=NULL;
    cl.frame.playerstate.stats[STAT_OBJECTIVE_A+1]=0;
    strcpy(cl.configstrings[CS_MODELS+1],"models/weapons/v_knife/tris.md2");
    assert(SS_AddSlotViewWeapon(0,&camera,&cl.frame.playerstate,&gun));
    assert(gun.skin==test_weapon_skin && !(gun.flags & RF_PP_INFECTED));
    test_weapon_skin=NULL;
    cl.frame.playerstate.stats[STAT_MATCH_MODE]=MATCH_DEATHMATCH;
    cl.frame.playerstate.pmove.origin[0]=300*8;
    assert(SS_GetPreviousPlayerState(host)==&cl.frame.playerstate);

    refdef_t view={.height=360};
    assert(R_ParticleViewportHeight(&view,720)==360);
    view.rdflags=RDF_SPLITSCREEN;
    assert(R_ParticleViewportHeight(&view,720)==720);

    ss_local_player_t *guest=&ss_state.slots[1];
    player_state_t *ps=&guest->frame.playerstate;
    ss_viewport_t viewport={.w=640,.h=180};
    guest->frame.servertime=1200;
    cl.time=1150;
    ps->pmove.origin[YAW]=80;
    guest->prediction.valid=true;
    guest->prediction.origin[YAW]=20.0f;
    guest->prediction.error[YAW]=4.0f;
    SS_ApplyPlayerView(&view,guest,ps,NULL,&viewport);
    assert(fabsf(view.vieworg[YAW]-18.0f)<0.001f);
    ps->pmove.pm_flags=PMF_NO_PREDICTION;
    SS_ApplyPlayerView(&view,guest,ps,NULL,&viewport);
    assert(fabsf(view.vieworg[YAW]-10.0f)<0.001f);
    puts("PASS split presentation: primary interpolation, guest prediction and full-window particle scale");
}

static void TestFlamethrowerAndMortarPresentation(void)
{
    const int events[]={MZ_HYPERBLASTER,MZ_BFG};
    for (int weapon=0; weapon<2; ++weapon) {
        pp_model_ads_config_t pose=PP_ModelADSConfig(weapon ? PP_MODEL_ADS_MORTAR : PP_MODEL_ADS_FLAMETHROWER);
        for (int players=1; players<=4; players+=3) {
            for (int player=0; player<players; ++player) {
                for (int aimed=0; aimed<2; ++aimed) {
                    muzzle_flash_config_t *cfg;
                    SetupSplitMuzzleObservers(players,player+1);
                    strcpy(cl.configstrings[CS_MODELS+1],weapon ? "models/weapons/v_bfg/tris.md2" : "models/weapons/v_hyperb/tris.md2");
                    ss_local_player_t *slot=&ss_state.slots[player];
                    slot->frame.playerstate.gunindex=1;
                    slot->ads_down=aimed;
                    slot->model_ads.progress=aimed;
                    cfg=CL_GetMuzzleFlashConfig(events[weapon],false);
                    memset(cfg,0,sizeof(*cfg));
                    cfg->enabled=true; cfg->scale=2; cfg->duration_ms=50;
                    strcpy(cfg->image,"sprites/muzzleFlashSmall.png");
                    SS_ParseLocalSlotMuzzleFlash(slot,player+1,events[weapon],false);
                    assert(sound_calls==1 && !strcmp(last_sound_name,weapon ? "weapons/bfg__f1y.wav" : "weapons/hyprbf1a.wav"));
                    assert(cl_dlights[0].color[0]==1.f && cl_dlights[0].color[1]==.5f && cl_dlights[0].color[2]==(weapon ? .2f : .1f));
                    assert(cl_dlights[0].radius>=(weapon ? 200.f : 150.f) && cl_dlights[0].radius<=(weapon ? 231.f : 181.f));
                    assert(cl_explosions[0].type==ex_mflash_cone_h && cl_explosions[1].type==ex_mflash_cone_v);
                    assert(fabsf(cl_explosions[0].ent.origin[0]-(pose.muzzle_forward+aimed*pose.forward))<.001f);
                    assert(fabsf(cl_explosions[0].ent.origin[1]+(pose.muzzle_right+aimed*pose.right))<.001f);
                    assert(fabsf(cl_explosions[0].ent.origin[2]-(pose.muzzle_up+aimed*pose.up))<.001f);
                    if (events[weapon]==MZ_BFG) {
                        entity_t gun={.origin={15,24,9}, .angles={-10,90,0}};
                        vec3_t forward, right, up, muzzle;
                        AngleVectors(gun.angles,forward,right,up);
                        VectorMA(gun.origin,pose.muzzle_forward,forward,muzzle);
                        VectorMA(muzzle,pose.muzzle_right,right,muzzle);
                        VectorMA(muzzle,pose.muzzle_up,up,muzzle);
                        cl.frame.playerstate.gunindex=1;
                        cl_effect_render_slot=player;
                        CL_PrepareTEnts(); CL_AddViewTEnts(&gun);
                        assert(submitted_entities==2);
                        for (int axis=0; axis<3; ++axis)
                            assert(fabsf(entity_submissions[1].origin[axis]-muzzle[axis])<.001f);
                        assert(fabsf(entity_submissions[1].angles[PITCH]+55.f)<.001f);
                    }
                }
            }
        }
    }
    ResetEffects();
    vec3_t start={0,0,0}, end={32,0,0};
    CL_FlameTrail(start,end);
    assert(cl_effect_stats.particles_created==4);
    CL_PrepareParticles();
    CL_AddParticles();
    assert(submitted_particles==4);
    puts("PASS flamethrower/mortar effects: actual single/four-player hip/ADS muzzle positions, orange lights, fire reports and flame trail remain");
}

static void TestSniperSplitZoom(void)
{
    SetupSplitMuzzleObservers(4,1);
    strcpy(cl.configstrings[CS_MODELS+1],"models/weapons/v_rail/tris.md2");
    strcpy(cl.configstrings[CS_MODELS+2],"models/weapons/v_blast/tris.md2");
    for (int released=0; released<2; ++released) {
        for (int player=0; player<4; ++player) {
            ss_local_player_t *slot=&ss_state.slots[player];
            ss_viewport_t viewport={.x=(player%2)*640,.y=(player/2)*360,.w=640,.h=360};
            player_state_t *ps=&slot->frame.playerstate;
            refdef_t view={0};
            ps->gunindex=player%2 ? 2 : 1;
            ps->fov=released ? 90.f : player%2 ? 45.f : 90.f/8.f;
            /* Slot zero starts from the main view's already calculated FOV;
             * secondary views derive theirs from their own playerstate. */
            view.fov_x=player ? 90.f : ps->fov;
            SS_ApplyPlayerView(&view,slot,ps,NULL,&viewport);
            assert(view.fov_x==ps->fov);
            assert(view.fov_y==CalcFov(ps->fov,640.f,360.f));
            assert(CL_UsesModelADS(ps));
            assert(!SS_GetADSOverlayPicName(ps));
        }
    }
    puts("PASS sniper zoom: actual four-player view setup preserves independent 8x/2x aim and release FOV with model scopes");
}

static void TestGrenadeLauncherAndHandGrenadeFlashes(void)
{
    pp_model_ads_config_t pose=PP_ModelADSConfig(PP_MODEL_ADS_GLAUNCHER);
    for (int hand=0; hand<2; ++hand) {
        for (int slot=0; slot<4; ++slot) {
            for (int aimed=0; aimed<2; ++aimed) {
                muzzle_flash_config_t *cfg;
                float blend;
                SetupSplitMuzzleObservers(4,slot+1);
                strcpy(cl.configstrings[CS_MODELS+1],"models/weapons/v_launch/tris.md2");
                strcpy(cl.configstrings[CS_MODELS+2],"models/weapons/v_handgr/tris.md2");
                for (int player=0; player<4; ++player) {
                    ss_state.slots[player].frame.playerstate.gunindex=player%2+1;
                    ss_state.slots[player].model_ads.progress=aimed ? player/3.f : 0.f;
                    ss_state.slots[player].ads_down=aimed;
                }
                ss_state.slots[slot].frame.playerstate.gunindex=hand ? 2 : 1;
                /* The primary state deliberately differs from the shooter.
                 * The actual local parser must use the shooter's model. */
                cl.frame.playerstate.gunindex=hand ? 1 : 2;
                blend=PP_ModelADSAmount(&ss_state.slots[slot].model_ads);
                cfg=CL_GetMuzzleFlashConfig(MZ_GRENADE,false);
                memset(cfg,0,sizeof(*cfg));
                cfg->enabled=true; cfg->scale=2; cfg->duration_ms=50;
                cfg->forward=10; cfg->right=4; cfg->up=-3; cfg->ads_up=-1;
                strcpy(cfg->image,"sprites/muzzleFlashSmall.png");
                SS_ParseLocalSlotMuzzleFlash(&ss_state.slots[slot],slot+1,MZ_GRENADE,true);
                assert(cl_explosions[0].type==ex_mflash_cone_h);
                if (hand) {
                    /* Shared legacy offsets and image-ADS centering. */
                    assert(fabsf(cl_explosions[0].ent.origin[0]-10.f)<.001f);
                    assert(fabsf(cl_explosions[0].ent.origin[1]-(aimed ? 0.f : -4.f))<.001f);
                    assert(fabsf(cl_explosions[0].ent.origin[2]-(aimed ? -1.f : -3.f))<.001f);
                } else {
                    assert(fabsf(cl_explosions[0].ent.origin[0]-(pose.muzzle_forward+blend*pose.forward))<.001f);
                    assert(fabsf(cl_explosions[0].ent.origin[1]+(pose.muzzle_right+blend*pose.right))<.001f);
                    assert(fabsf(cl_explosions[0].ent.origin[2]-(pose.muzzle_up+blend*pose.up))<.001f);
                }
                assert(cl.frame.playerstate.gunindex==(hand ? 1 : 2));
            }
        }
    }
    puts("PASS grenade muzzle selection: scoped launcher model ADS and unchanged hand-grenade legacy hip/ADS in all four slots");
}

static void TestSplitMuzzleScopes(void)
{
    byte data[8];
    int players, shooter, view, thirdperson;
    for (thirdperson=0; thirdperson<2; ++thirdperson) {
        muzzle_flash_config_t *cfg=CL_GetMuzzleFlashConfig(MZ_MACHINEGUN,thirdperson);
        memset(cfg,0,sizeof(*cfg));
        cfg->enabled=true; cfg->scale=20; cfg->duration_ms=50;
        strcpy(cfg->image,"sprites/muzzleFlashSmall.png");
    }
    /* Each connection receives the same shot. The shooter gets only its
     * first-person pair of crossed planes; each other camera gets exactly
     * one attached third-person billboard and its own light. */
    for (players=2; players<=4; ++players) {
        for (shooter=0; shooter<players; ++shooter) {
            SetupSplitMuzzleObservers(players,shooter+1);
            SZ_Init(&net_message,data,sizeof(data));
            MSG_WriteShort(&net_message,shooter+1); MSG_WriteByte(&net_message,MZ_MACHINEGUN);
            MSG_BeginReading(&net_message); CL_ParseMuzzleFlash(false,false);
            for (view=1; view<players; ++view) {
                ss_local_player_t *slot=&ss_state.slots[view];
                if (view==shooter) SS_ParseLocalSlotMuzzleFlash(slot,shooter+1,MZ_MACHINEGUN,true);
                else {
                    sizebuf_t msg;
                    SZ_Init(&msg,data,sizeof(data));
                    MSG_WriteShort(&msg,shooter+1); MSG_WriteByte(&msg,MZ_MACHINEGUN);
                    MSG_BeginReading(&msg); SS_ParseSharedMuzzleFlash(slot,&msg,false,true);
                }
                assert(!cl_effect_only_slot && !cl_effect_exclude_slot && !cl_effect_force_unique_dlight_keys);
            }
            assert(sound_calls==1);
            CL_PrepareTEnts();
            for (view=0; view<players; ++view) {
                ResetOutput(); cl_effect_render_slot=view;
                cl_entities=test_entities[view?1:0];
                CL_AddTEnts(); CL_AddDLights();
                assert(submitted_entities==(view==shooter?2u:1u));
                assert(submitted_lights==1);
            }
        }
        /* Monster flash sprites, lights and particles must also remain
         * with the observer whose packet spawned them. */
        SetupSplitMuzzleObservers(players,10);
        cl_mod_smoke=cl_mod_flash=NULL;
        cl_mod_smoke_sprite=(struct model_s *)(uintptr_t)1;
        cl_mod_explosion_sprite=(struct model_s *)(uintptr_t)2;
        SZ_Init(&net_message,data,sizeof(data));
        MSG_WriteShort(&net_message,10); MSG_WriteByte(&net_message,MZ2_INFANTRY_MACHINEGUN_1);
        MSG_BeginReading(&net_message); CL_ParseMuzzleFlash(true,false);
        for (view=1; view<players; ++view) {
            sizebuf_t msg;
            SZ_Init(&msg,data,sizeof(data));
            MSG_WriteShort(&msg,10); MSG_WriteByte(&msg,MZ2_INFANTRY_MACHINEGUN_1);
            MSG_BeginReading(&msg); SS_ParseSharedMuzzleFlash(&ss_state.slots[view],&msg,true,true);
        }
        assert(sound_calls==1);
        CL_PrepareTEnts(); CL_PrepareParticles();
        for (view=0; view<players; ++view) {
            ResetOutput(); cl_effect_render_slot=view;
            CL_AddTEnts(); CL_AddDLights(); CL_AddParticles();
            assert(submitted_entities==2 && submitted_lights==1 && submitted_particles==40);
            for (unsigned int i=0; i<submitted_particles; ++i)
                assert(submissions[i].color>=216 && submissions[i].color<255);
        }
    }
    memset(&ss_state,0,sizeof(ss_state));
    puts("PASS split muzzle scopes: every shooter in 2/3/4 views sees only first-person flashes; observers and monster sprites/lights/particles have one copy");
}
/* Independent reproduction of the GL alias matrix, without AngleVectors. */
static void AliasMatrixPoint(const vec3_t angles, const vec3_t point, vec3_t result)
{
    const double r=angles[ROLL]*M_PI/180, p=angles[PITCH]*M_PI/180;
    const double y=angles[YAW]*M_PI/180;
    const double x1=point[0], y1=cos(r)*point[1]+sin(r)*point[2];
    const double z1=-sin(r)*point[1]+cos(r)*point[2];
    const double x2=cos(p)*x1+sin(p)*z1, z2=-sin(p)*x1+cos(p)*z1;
    result[0]=cos(y)*x2-sin(y)*y1;result[1]=sin(y)*x2+cos(y)*y1;result[2]=z2;
}

static void TestMuzzleModelMatrix(void)
{
    static const struct { const char *filename; int event; } events[]={
        {"w_blaster.md2",MZ_BLASTER},{"w_shotgun.md2",MZ_SHOTGUN},
        {"w_sshotgun.md2",MZ_SSHOTGUN},{"w_machinegun.md2",MZ_MACHINEGUN},
        {"w_chaingun.md2",MZ_CHAINGUN1},{"w_glauncher.md2",MZ_GRENADE},
        {"w_rlauncher.md2",MZ_ROCKET},{"w_hyperblaster.md2",MZ_HYPERBLASTER},
        {"w_railgun.md2",MZ_RAILGUN},{"w_bfg.md2",MZ_BFG},{"w_smg.md2",MZ_SMG},
        {"w_thunderhead.md2",MZ_THUNDERHEAD},{"weapon.md2",MZ_MACHINEGUN}
    };
    unsigned checks=0;
    ResetEffects();ss_state.session_active=false;
    cl_entities=test_entities[0];cl_numentities=16;memset(test_entities,0,sizeof(test_entities));
    cl.frame.serverframe=8;cl.playernum=0;cl_vwep=&one;
    cl_entities[2].serverframe=8;cl_entities[2].current.number=2;
    cl_entities[2].current.modelindex=cl_entities[2].current.modelindex2=255;
    cl_entities[2].current.skinnum=1<<PP_PLAYER_SKINNUM_WEAPON_SHIFT;
    num_cl_weaponmodels=2;strcpy(cl_weaponmodels[0],"weapon.md2");
    cl.clientinfo[0].weaponmodel[0]=cl.clientinfo[0].weaponmodel[1]=(struct model_s *)(uintptr_t)1;
    VectorSet(cl_entities[2].prev.origin,10,20,30);VectorSet(cl_entities[2].current.origin,50,-10,20);
    for(int model=0;model<PP_PLAYER_MUZZLE_MODEL_COUNT;++model) {
        const pp_player_muzzle_model_t *m=&pp_player_muzzle_models[model];
        int event=-1;
        for(unsigned e=0;e<sizeof(events)/sizeof(*events);++e)
            if(!strcmp(m->filename,events[e].filename)) event=events[e].event;
        assert(event>=0);strcpy(cl_weaponmodels[1],m->filename);
        cl_entities[2].current.skinnum=!strcmp(m->filename,"weapon.md2")?0:1<<PP_PLAYER_SKINNUM_WEAPON_SHIFT;
        for(int frame=0;frame<m->num_frames;++frame) for(int rotation=0;rotation<3;++rotation) {
            vec3_t position,local,expected,angles,f,r,u;
            int oldframe=frame?frame-1:0;
            cl.lerpfrac=.37f;cl_entities[2].current.frame=frame;cl_entities[2].prev.frame=oldframe;
            VectorSet(cl_entities[2].prev.angles,-30+30*rotation,350,25-25*rotation);
            VectorSet(cl_entities[2].current.angles,-25+30*rotation,10,20-25*rotation);
            for(int mode=0;mode<2;++mode) {
                float frame_lerp=mode?1:cl.lerpfrac;
                test_lerpmodels=mode?"0":"1";
                for(int axis=0;axis<3;++axis) {
                    local[axis]=m->points[oldframe][axis]*(1-frame_lerp)+m->points[frame][axis]*frame_lerp;
                    angles[axis]=cl_entities[2].prev.angles[axis]+cl.lerpfrac*(cl_entities[2].current.angles[axis]-cl_entities[2].prev.angles[axis]);
                }
                angles[YAW]=350+20*cl.lerpfrac; /* shortest wrap, independently specified */
                AliasMatrixPoint(angles,local,expected);
                assert(CL_GetThirdPersonMuzzle(2,event,position,f,r,u));
                for(int axis=0;axis<3;++axis) {
                    expected[axis]+=cl_entities[2].prev.origin[axis]+cl.lerpfrac*(cl_entities[2].current.origin[axis]-cl_entities[2].prev.origin[axis]);
                    assert(fabsf(position[axis]-expected[axis])<.0002f);
                }
                ++checks;
            }
        }
    }
    test_lerpmodels="1";
    printf("PASS muzzle attachment matrix: %u poses across all models/frames, pitch/roll/yaw wrap and interpolation off\n",checks);
}

static void TestAttachedPlayerMuzzleFlashes(void)
{
    static const struct { int event; const char *model; } weapons[] = {
        {MZ_BLASTER,"w_blaster.md2"}, {MZ_SHOTGUN,"w_shotgun.md2"},
        {MZ_SHOTGUN2,"w_shotgun.md2"}, {MZ_SSHOTGUN,"w_sshotgun.md2"},
        {MZ_MACHINEGUN,"w_machinegun.md2"}, {MZ_ETF_RIFLE,"w_machinegun.md2"},
        {MZ_CHAINGUN1,"w_chaingun.md2"}, {MZ_CHAINGUN2,"w_chaingun.md2"},
        {MZ_CHAINGUN3,"w_chaingun.md2"}, {MZ_GRENADE,"w_glauncher.md2"},
        {MZ_ROCKET,"w_rlauncher.md2"}, {MZ_HYPERBLASTER,"w_hyperblaster.md2"},
        {MZ_RAILGUN,"w_railgun.md2"}, {MZ_BFG,"w_bfg.md2"}, {MZ_SMG,"w_smg.md2"},
        {MZ_THUNDERHEAD,"w_thunderhead.md2"}
    };
    byte data[8];
    vec3_t expected, forward, right, up;
    cvar_t legacy_height = {.value=123}, legacy_crouch = {.value=77};
    cvar_t legacy_lag = {.value=1};
    extern cvar_t *cl_mflash_thirdperson_up, *cl_mflash_thirdperson_crouch_down;
    extern cvar_t *cl_mflash_thirdperson_model_lag_comp;
    cl_mflash_thirdperson_up=&legacy_height;
    cl_mflash_thirdperson_crouch_down=&legacy_crouch;
    cl_mflash_thirdperson_model_lag_comp=&legacy_lag;
    for (unsigned w=0;w<sizeof(weapons)/sizeof(*weapons);++w) {
        centity_t *shooter;
        explosion_t saved;
        uint64_t updates;
        unsigned rng;
        muzzle_flash_config_t *cfg;
        ResetEffects(); ss_state.session_active=false;
        cl_entities=test_entities[0]; cl_numentities=16;
        memset(test_entities,0,sizeof(test_entities));
        cl.frame.serverframe=5; cl.frame.servertime=1050; cl.lerpfrac=.35f;
        cl.playernum=0; cl_vwep=&one;
        num_cl_weaponmodels=3;
        strcpy(cl_weaponmodels[0],"weapon.md2");
        strcpy(cl_weaponmodels[1],weapons[w].model);
        strcpy(cl_weaponmodels[2],"w_shotgun.md2");
        cl.clientinfo[0].weaponmodel[0]=(struct model_s *)(uintptr_t)1;
        cl.clientinfo[0].weaponmodel[1]=(struct model_s *)(uintptr_t)1;
        cl.clientinfo[0].weaponmodel[2]=(struct model_s *)(uintptr_t)1;
        shooter=&cl_entities[2]; shooter->serverframe=5;
        shooter->current.number=2;
        shooter->current.modelindex=shooter->current.modelindex2=255;
        shooter->current.skinnum=1<<PP_PLAYER_SKINNUM_WEAPON_SHIFT;
        shooter->prev.frame=169; shooter->current.frame=170; /* crouched firing */
        VectorSet(shooter->prev.origin,20,30,40);
        VectorSet(shooter->current.origin,70,10,60);
        VectorSet(shooter->prev.angles,20,350,7);
        VectorSet(shooter->current.angles,30,10,-9);
        cfg=CL_GetMuzzleFlashConfig(weapons[w].event,true);
        memset(cfg,0,sizeof(*cfg));cfg->enabled=true;cfg->scale=2;cfg->duration_ms=50;
        cfg->forward=200;cfg->right=300;cfg->up=400;cfg->velocity_scale=99;
        strcpy(cfg->image,"sprites/muzzleFlashSmall.png");
        assert(CL_GetThirdPersonMuzzle(2,weapons[w].event,expected,forward,right,up));
        SZ_Init(&net_message,data,sizeof(data));
        MSG_WriteShort(&net_message,2);MSG_WriteByte(&net_message,weapons[w].event);
        MSG_BeginReading(&net_message);CL_AddMuzzleFlash();
        assert(cl_explosions[0].muzzle_attached && cl_explosions[0].muzzle_entity==2);
        for(int axis=0;axis<3;++axis) {
            assert(fabsf(cl_explosions[0].ent.origin[axis]-expected[axis])<.001f);
            assert(fabsf(cl_dlights[0].origin[axis]-expected[axis])<.001f);
            assert(cl_explosions[0].velocity[axis]==0);
        }
        cl.time+=25;CL_PrepareTEnts();
        saved=cl_explosions[0];updates=cl_effect_stats.sprite_updates;rng=random_calls;
        test_entities[1][2]=test_entities[0][2];
        test_entities[1][2].current.origin[0]+=100;
        test_entities[1][2].current.frame=171;
        /* Observer order must not affect the other view or mutate shared state. */
        for(int pass=0;pass<4;++pass) {
            int observer=pass==0||pass==3?1:0;
            cl_entities=test_entities[observer];cl.lerpfrac=observer?.8f:.35f;
            assert(CL_GetThirdPersonMuzzle(2,weapons[w].event,expected,forward,right,up));
            ResetOutput();CL_AddTEnts();assert(submitted_entities==1);
            for(int axis=0;axis<3;++axis)
                assert(fabsf(entity_submissions[0].origin[axis]-expected[axis])<.001f);
            assert(!memcmp(&saved,&cl_explosions[0],sizeof(saved)));
            assert(cl_effect_stats.sprite_updates==updates && random_calls==rng);
        }
        /* An event parsed before its snapshot can attach once the pose arrives. */
        cl_explosions[0].muzzle_attached=false;
        ResetOutput();CL_AddTEnts();assert(submitted_entities==1);
        for(int axis=0;axis<3;++axis)
            assert(fabsf(entity_submissions[0].origin[axis]-expected[axis])<.001f);
        cl_explosions[0]=saved;
        cl_entities[2].serverframe=4;ResetOutput();CL_AddTEnts();assert(!submitted_entities);
        cl_entities[2].serverframe=5;
        cl_entities[2].current.modelindex=0;ResetOutput();CL_AddTEnts();assert(!submitted_entities);
        cl_entities[2].current.modelindex=255;
        cl_entities[2].current.skinnum=2<<PP_PLAYER_SKINNUM_WEAPON_SHIFT;
        ResetOutput();CL_AddTEnts();assert(!submitted_entities);
        cl_entities[2].current.skinnum=1<<PP_PLAYER_SKINNUM_WEAPON_SHIFT;
        cl.time+=25;CL_PrepareTEnts();ResetOutput();CL_AddTEnts();assert(!submitted_entities);
    }
    cl_mflash_thirdperson_up=&zero;cl_mflash_thirdperson_crouch_down=&zero;
    cl_mflash_thirdperson_model_lag_comp=&zero;
    puts("PASS attached player muzzle flashes: all weapon events, live model pose, observer histories, no legacy lift/lag/drift, expiration and removed/switched shooters");
}

static entity_state_t test_streams[4][MAX_PARSE_ENTITIES];

static void TestSoldierPlayerReports(void)
{
    static const int flashes[3][8]={
        {MZ2_SOLDIER_BLASTER_1,MZ2_SOLDIER_BLASTER_2,MZ2_SOLDIER_BLASTER_3,MZ2_SOLDIER_BLASTER_4,
         MZ2_SOLDIER_BLASTER_5,MZ2_SOLDIER_BLASTER_6,MZ2_SOLDIER_BLASTER_7,MZ2_SOLDIER_BLASTER_8},
        {MZ2_SOLDIER_SHOTGUN_1,MZ2_SOLDIER_SHOTGUN_2,MZ2_SOLDIER_SHOTGUN_3,MZ2_SOLDIER_SHOTGUN_4,
         MZ2_SOLDIER_SHOTGUN_5,MZ2_SOLDIER_SHOTGUN_6,MZ2_SOLDIER_SHOTGUN_7,MZ2_SOLDIER_SHOTGUN_8},
        {MZ2_SOLDIER_MACHINEGUN_1,MZ2_SOLDIER_MACHINEGUN_2,MZ2_SOLDIER_MACHINEGUN_3,MZ2_SOLDIER_MACHINEGUN_4,
         MZ2_SOLDIER_MACHINEGUN_5,MZ2_SOLDIER_MACHINEGUN_6,MZ2_SOLDIER_MACHINEGUN_7,MZ2_SOLDIER_MACHINEGUN_8}
    };
    byte data[8];
    char expected[MAX_QPATH];
    unsigned int variants[3]={0,0,0};
    int kind,i,seed,variant,count;
    for(kind=0;kind<3;++kind) for(i=0;i<8;++i) for(seed=1;seed<=32;++seed) {
        const float *offset=monster_flash_offset[flashes[kind][i]];
        ResetEffects(); random_state=(unsigned int)seed*0x9e3779b9u;
        CL_RegisterTEntModels();
        cl_entities=test_entities[0]; cl_numentities=16;
        memset(test_entities[0],0,sizeof(test_entities[0]));
        VectorSet(cl_entities[2].current.origin,120,40,36);
        cl_entities[2].current.angles[YAW]=90;
        SZ_Init(&net_message,data,sizeof(data));
        MSG_WriteShort(&net_message,2); MSG_WriteByte(&net_message,flashes[kind][i]);
        MSG_BeginReading(&net_message); CL_AddMuzzleFlash2();
        assert(net_message.readcount==3 && sound_calls==1);
        count=kind==0?4:kind==1?1:5;
        for(variant=1;variant<=count;++variant) {
            if(kind==0) snprintf(expected,sizeof(expected),"soldier/player/pistol%d.wav",variant);
            else if(kind==1) strcpy(expected,"soldier/player/shotgf1b.wav");
            else snprintf(expected,sizeof(expected),"soldier/player/machgf%db.wav",variant);
            if(!strcmp(last_sound_name,expected)) break;
        }
        assert(variant<=count);
        variants[kind]|=1u<<(variant-1);
        assert(cl_dlights[0].key==2 && cl_dlights[0].radius>=200 && cl_dlights[0].die==cl.time);
        assert(cl_dlights[0].color[0]==1 && cl_dlights[0].color[1]==1 && cl_dlights[0].color[2]==0);
        assert(fabsf(cl_dlights[0].origin[0]-(120+offset[1]))<0.001f);
        assert(fabsf(cl_dlights[0].origin[1]-(40+offset[0]))<0.001f);
        assert(fabsf(cl_dlights[0].origin[2]-(36+offset[2]))<0.001f);
        assert(cl_effect_stats.particles_created==(kind==2?40u:0u));
        assert(cl_explosions[0].type!=ex_free && cl_explosions[1].type!=ex_free);
    }
    assert(variants[0]==15 && variants[1]==1 && variants[2]==31);
    ResetEffects();
    SZ_Init(&net_message,data,sizeof(data));
    MSG_WriteShort(&net_message,2); MSG_WriteByte(&net_message,MZ2_TURRET_BLASTER);
    MSG_BeginReading(&net_message); CL_AddMuzzleFlash2();
    assert(sound_calls==1 && !strcmp(last_sound_name,"soldier/solatck2.wav"));
    puts("PASS soldier player reports: all 24 light/shotgun/SS flashes and randomized reports; turret report unchanged");
}

static void TestHeavyMuzzleFlash(void)
{
    byte data[8];
    cdlight_t lights[MAX_DLIGHTS];
    unsigned int rng;
    const float *offset=monster_flash_offset[MZ2_SOLDIER_HEAVY];
    ResetEffects();
    cl_entities=test_entities[0]; cl_numentities=16;
    memset(test_entities[0],0,sizeof(test_entities[0]));
    VectorSet(cl_entities[2].current.origin,120,40,36);
    cl_entities[2].current.angles[YAW]=90;
    SZ_Init(&net_message,data,sizeof(data));
    MSG_WriteShort(&net_message,2); MSG_WriteByte(&net_message,MZ2_SOLDIER_HEAVY);
    MSG_BeginReading(&net_message); CL_AddMuzzleFlash2();
    assert(net_message.readcount==3 && MZ2_SOLDIER_HEAVY==211);
    assert(cl_dlights[0].key==2 && cl_dlights[0].radius>=200);
    assert(fabsf(cl_dlights[0].origin[0]-(120+offset[1]))<0.001f);
    assert(fabsf(cl_dlights[0].origin[1]-(40+offset[0]))<0.001f);
    assert(fabsf(cl_dlights[0].origin[2]-(36+offset[2]))<0.001f);
    assert(sound_calls==1 && !strncmp(last_sound_name,"soldier/player/m60",18));
    assert(last_sound_name[18]>='1' && last_sound_name[18]<='5');
    assert(!strcmp(last_sound_name+19,".wav"));
    assert(cl_effect_stats.particles_created==0);
    SZ_Clear(&net_message);
    MSG_WriteShort(&net_message,2); MSG_WriteByte(&net_message,MZ2_SOLDIER_ROCKET);
    MSG_BeginReading(&net_message); CL_AddMuzzleFlash2();
    offset=monster_flash_offset[MZ2_SOLDIER_ROCKET];
    assert(MZ2_SOLDIER_ROCKET==212 && sound_calls==2);
    assert(!strcmp(last_sound_name,"soldier/player/rocklf1a.wav"));
    assert(fabsf(cl_dlights[0].origin[0]-(120+offset[1]))<0.001f);
    assert(fabsf(cl_dlights[0].origin[1]-(40+offset[0]))<0.001f);
    assert(fabsf(cl_dlights[0].origin[2]-(36+offset[2]))<0.001f);
    assert(cl_dlights[0].color[1]==0.5f && cl_effect_stats.particles_created==0);
    memcpy(lights,cl_dlights,sizeof(lights)); rng=random_calls;
    SZ_Clear(&net_message);
    MSG_WriteShort(&net_message,2); MSG_WriteByte(&net_message,MZ2_HELICOPTER_ROCKET_R+1);
    MSG_BeginReading(&net_message); CL_AddMuzzleFlash2();
    assert(net_message.readcount==3 && sound_calls==2 && random_calls==rng);
    assert(!memcmp(lights,cl_dlights,sizeof(lights)) && cl_effect_stats.particles_created==0);
    puts("PASS soldier muzzle flashes: M60/rocket barrel offsets and reports, no particle flood; invalid flash ignored");
}

static void TestHelicopterMuzzleFlash(void)
{
    byte data[8];
    const int flashes[]={MZ2_HELICOPTER_MACHINEGUN_L,MZ2_HELICOPTER_MACHINEGUN_R,
        MZ2_HELICOPTER_ROCKET_L,MZ2_HELICOPTER_ROCKET_R};
    const vec3_t local[]={{64,24,-10},{64,-24,-10},{30,46,-2},{30,-46,-2}};
    const vec3_t poses[]={{0,90,0},{12,135,17}};
    vec3_t forward,right,up,expected;
    int i,p,axis;
    for(p=0;p<2;++p) for(i=0;i<4;++i) {
        ResetEffects();
        cl_entities=test_entities[0]; cl_numentities=16;
        memset(test_entities[0],0,sizeof(test_entities[0]));
        VectorSet(cl_entities[2].current.origin,120,40,200);
        VectorCopy(poses[p],cl_entities[2].current.angles);
        SZ_Init(&net_message,data,sizeof(data));
        MSG_WriteShort(&net_message,2); MSG_WriteByte(&net_message,flashes[i]);
        MSG_BeginReading(&net_message); CL_AddMuzzleFlash2();
        assert(net_message.readcount==3 && sound_calls==1);
        AngleVectors(poses[p],forward,right,up);
        VectorMA(cl_entities[2].current.origin,local[i][0],forward,expected);
        VectorMA(expected,-local[i][1],right,expected);
        VectorMA(expected,local[i][2],up,expected);
        for(axis=0;axis<3;++axis)
            assert(fabsf(cl_dlights[0].origin[axis]-expected[axis])<0.001f);
        assert(!strcmp(last_sound_name,i<2?"weapons/machgf1b.wav":"weapons/rocklf1a.wav"));
        assert(cl_dlights[0].color[1]==(i<2?1.0f:0.5f));
    }
    puts("PASS helicopter muzzle flashes: both guns and rocket pods match rotated model endpoints and play reports");
}

static void SetupProjectileTrail(int view, int number, float lerp, unsigned effects)
{
    centity_t *c=&test_entities[view][number];
    memset(c,0,sizeof(*c)); c->current.number=number; c->current.modelindex=1;
    c->current.effects=effects; c->current.origin[0]=100;
    c->prev=c->current; c->prev.origin[0]=80;
    c->serverframe=10; c->trailcount=1024; c->lerp_origin[0]=80;
    test_streams[view][0]=c->current;
    cl_entities=test_entities[view]; cl_numentities=16;
    cl_entity_parse_stream=test_streams[view]; cl.playernum=view; cl.lerpfrac=lerp;
    cl.frame.num_entities=1; cl.frame.parse_entities=0;
    CL_QueueEntityEffects(&cl.frame,view);
}

static void SetupTrail(int view, int number, float lerp)
{ SetupProjectileTrail(view,number,lerp,EF_ROCKET); }

static void TestPilotCockpit(void)
{
    ResetEffects();
    cl_entities=test_entities[0]; cl_numentities=16;
    cl_entity_parse_stream=test_streams[0];
    cl.frame.num_entities=3;
    cl.serverframetime=100;
    cl.helicopter_cockpit=(struct model_s *)(uintptr_t)4;
    cl.helicopter_needle=(struct model_s *)(uintptr_t)5;
    const char *models[]={"body","main_rotor","tail_rotor"};
    for (int i=0; i<3; ++i) {
        snprintf(cl.configstrings[CS_MODELS+1+i],MAX_QPATH,
            "models/monsters/plastic_helicopter/%s.md2",models[i]);
        cl.model_draw[1+i]=(struct model_s *)(uintptr_t)(1+i);
        centity_t *part=&cl_entities[8+i];
        part->serverframe=cl.frame.serverframe;
        part->current=(entity_state_t){.number=8+i, .modelindex=1+i,
            .skinnum=i ? 8 : 1, .renderfx=i ? 0 : RF_PP_PLAYER_COLOR};
        part->prev=cl_entity_parse_stream[i]=part->current;
    }
    cl.frame.playerstate.pmove.pm_type=PM_FREEZE;
    cl.frame.playerstate.stats[STAT_LAYOUTS]=LAYOUT_HELICOPTER_PILOT;
    cl.playernum=1;
    VectorSet(cl.refdef.vieworg,20,60,90);
    CL_AddPacketEntities(&cl.frame);
    assert(submitted_entities==3 && entity_submissions[0].model==cl.helicopter_cockpit);
    assert(VectorCompare(entity_submissions[0].origin,cl.refdef.vieworg));
    assert(entity_submissions[1].model==cl.helicopter_needle && entity_submissions[2].model==cl.helicopter_needle);
    assert(entity_submissions[1].origin[1]>60 && entity_submissions[2].origin[1]<60);
    /* Other local players and chase spectators see the complete aircraft. */
    for (int viewer=0; viewer<2; ++viewer) {
        ResetOutput();
        cl.playernum=viewer;
        cl.frame.playerstate.stats[STAT_CHASE]=viewer;
        CL_AddPacketEntities(&cl.frame);
        assert(submitted_entities==3);
        for (int i=0; i<3; ++i)
            assert(entity_submissions[i].model==cl.model_draw[1+i]);
    }
    puts("PASS helicopter cockpit and exterior visibility per viewport");
}

static void TestMonstrosityChange(void)
{
    ResetEffects();
    ss_state.session_active=false;
    cl_entities=test_entities[0];
    cl_numentities=16;
    cl_entity_parse_stream=test_streams[0];
    cl.frame.num_entities=1;
    cl.zombie_body=(struct model_s *)(uintptr_t)7;
    cl.zombie_monster=(struct model_s *)(uintptr_t)8;
    cl_mod_splatter=(struct model_s *)(uintptr_t)9;
    centity_t *z=&cl_entities[2];
    *z=(centity_t){.serverframe=9};
    z->prev=(entity_state_t){.number=2,.modelindex=255,.renderfx=RF_PP_INFECTED};
    z->prev.origin[0]=200;
    z->current=z->prev;
    z->current.renderfx|=RF_PP_MONSTER;
    test_streams[0][0]=z->current;
    CL_RecordMonsterChange(z,&z->current,10,1000);
    assert(z->monster_start==1000);
    z->serverframe=10;
    z->prev=z->current;
    CL_RecordMonsterChange(z,&z->current,11,1100);
    assert(z->monster_start==1000);
    for(int ms=80; ms<=560; ms+=80) {
        cl.time=1000+ms;
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        assert(submitted_entities==(ms<540?2:1));
        assert(submitted_lights==(ms<540));
        if(ms<540) {
            entity_t *burst=&entity_submissions[0];
            assert(burst->model==cl_mod_splatter && burst->frame>=0 && burst->frame<8);
            assert(burst->alpha>0 && burst->alpha<=1 && burst->skinnum<0);
        }
        entity_t *body=&entity_submissions[submitted_entities-1];
        assert(body->model==(ms<140?cl.zombie_body:cl.zombie_monster));
        if(ms<360) assert(body->oldframe==135 && body->backlerp>0);
    }
    /* The first punch, death and throw must retain their actual poses. */
    cl.time=1080;
    int frames[]={46,178,202};
    for(int i=0; i<3; ++i) {
        z->current.frame=test_streams[0][0].frame=frames[i];
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        entity_t *body=&entity_submissions[submitted_entities-1];
        assert(body->model==cl.zombie_monster && body->frame==frames[i] && body->oldframe!=135);
        assert(submitted_lights==(frames[i]!=178));
    }
    cl.playernum=1;
    cl.time=1340;
    VectorSet(cl.v_up,0,0,1);
    player_state_t *ps=&cl.frame.playerstate;
    ps->stats[STAT_DM_ULTIMATE]=ZULT_MONSTROSITY;
    ps->stats[STAT_DM_CHARGE]=-60;
    entity_t hands={0};
    CL_ZombieHands(&hands,ps,NULL);
    assert(hands.origin[2]>2 && VectorCompare(hands.origin,hands.oldorigin));
    ps->gunframe=1;
    hands=(entity_t){0};
    CL_ZombieHands(&hands,ps,NULL);
    assert(!hands.origin[2]);
    CL_RecordMonsterChange(z,&z->current,90,9000);
    assert(!z->monster_start); /* first sighting after leaving visibility */
    cl_mod_splatter=NULL;
    puts("PASS Monstrosity coils, bursts and rises once without replacing combat or death poses");
}

static void TestZombieFumes(void)
{
    /* Same path with the display slower and faster than the server. */
    entity_t reference[6];
    unsigned int count=0;
    for (int step=100; step>=25; step/=4) {
        ResetEffects();
        ss_state.session_active=false;
        cl.zombie_fumes=(struct model_s *)(uintptr_t)7;
        cl.zombie_body=(struct model_s *)(uintptr_t)8;
        cl_entities=test_entities[0];
        cl_numentities=16;
        cl_entity_parse_stream=test_streams[0];
        cl.frame.num_entities=1;
        centity_t *z=&cl_entities[2];
        memset(z,0,sizeof(*z));
        z->current.number=2;
        z->current.modelindex=255;
        z->current.renderfx=RF_PP_INFECTED|RF_PP_FUMES;
        cl.playernum=0;
        cl.serverframetime=step==100 ? 25 : 100;
        for (int ms=0; ms<=600; ms+=step) {
            cl.time=1000+ms;
            cl.frame.serverframe=cl.time/cl.serverframetime;
            z->current.origin[0]=ms*.2f;
            z->prev=z->current;
            test_streams[0][0]=z->current;
            CL_QueueEntityEffects(&cl.frame,0);
        }
        CL_AddPacketEntities(&cl.frame);
        assert(submitted_entities>=4 && submitted_entities<=7);
        assert(entity_submissions[submitted_entities-1].model==cl.zombie_body);
        assert(entity_submissions[0].origin[0]<75); /* a wake behind the runner */
        assert(entity_submissions[submitted_entities-2].origin[0]>100);
        if (step==100) {
            count=submitted_entities-1;
            memcpy(reference,entity_submissions,count*sizeof(entity_t));
        } else {
            assert(count==submitted_entities-1);
            for (unsigned i=0; i<count; ++i) {
                entity_t *p=&entity_submissions[i];
                assert(p->model==cl.zombie_fumes && p->frame>=0 && p->frame<6);
                assert(p->alpha>0 && p->alpha<.5f && p->skinnum<0);
                for (int axis=0; axis<3; ++axis)
                    assert(fabsf(p->origin[axis]-reference[i].origin[axis])<.001f);
            }
        }
        /* A second view can be seeing a different snapshot of this player.
         * Turning around and ducking must leave old wisps in place. */
        z->current.origin[0]=-300;
        z->prev=z->current;
        test_streams[0][0]=z->current;
        CL_QueueEntityEffects(&cl.frame,1);
        cl.time+=100;
        cl.frame.serverframe=cl.time/cl.serverframetime;
        z->current.origin[0]=100;
        z->current.frame=135;
        z->prev=z->current;
        test_streams[0][0]=z->current;
        CL_QueueEntityEffects(&cl.frame,0);
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        assert(entity_submissions[0].origin[0]<90);
        assert(entity_submissions[0].origin[2]>10);
        assert(entity_submissions[submitted_entities-2].origin[2]<0);
        /* Do not bridge even a short teleport. */
        cl.time+=100;
        ++cl.frame.serverframe;
        z->current.origin[0]=180;
        z->current.event=EV_PLAYER_TELEPORT;
        z->prev=z->current;
        test_streams[0][0]=z->current;
        CL_QueueEntityEffects(&cl.frame,0);
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        for (unsigned i=0; i<submitted_entities-1; ++i)
            assert(fabsf(entity_submissions[i].origin[0]-180)<23);
        z->current.renderfx=RF_PP_INFECTED;
        test_streams[0][0]=z->current;
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        assert(submitted_entities==1 && entity_submissions[0].model==cl.zombie_body);
    }
    puts("PASS Toxic Fumes follow the rendered path at 10 and 40 fps and reset on teleport");
}

static void TestBoulderImpact(void)
{
    byte buffer[32];
    vec3_t pos={0,0,12}, normal={-1,0,0};
    ResetEffects();
    ss_state.session_active=false;
    cl_mod_stone_dust=(struct model_s *)(uintptr_t)8;
    cl_mod_stone_chip=(struct model_s *)(uintptr_t)9;
    SZ_Init(&net_message,buffer,sizeof(buffer));
    MSG_WriteByte(&net_message,TE_SPLASH);
    MSG_WriteByte(&net_message,56);
    MSG_WritePos(&net_message,pos);
    MSG_WriteDir(&net_message,normal);
    MSG_WriteByte(&net_message,SPLASH_BOULDER);
    MSG_BeginReading(&net_message);
    CL_ParseTEnt();
    assert(net_message.readcount==net_message.cursize && sound_calls==1);
    cl.time+=100;
    CL_PrepareTEnts(); CL_PrepareParticles();
    CL_AddTEnts(); CL_AddParticles();
    assert(!submitted_lights && submitted_particles==56);
    for (unsigned i=0; i<submitted_particles; ++i)
        assert(submissions[i].color>=216 && submissions[i].color<255 && submissions[i].origin[0]<0);
    unsigned clouds=0, chips=0;
    for (unsigned i=0; i<submitted_entities; ++i) {
        entity_t *e=&entity_submissions[i];
        assert(e->origin[0]<0 && e->alpha>0);
        if (e->model==cl_mod_stone_dust) ++clouds;
        else if (e->model==cl_mod_stone_chip) ++chips;
    }
    assert(clouds && chips && clouds+chips==submitted_entities);
    entity_t dust=entity_submissions[0], chip=entity_submissions[clouds];
    cl.time+=100;
    ResetOutput(); CL_PrepareTEnts(); CL_AddTEnts();
    assert(entity_submissions[0].alpha<dust.alpha && entity_submissions[0].skinnum<dust.skinnum);
    assert(entity_submissions[clouds].origin[2]-pos[2]<2*(chip.origin[2]-pos[2]));
    cl.time+=800;
    ResetOutput(); CL_PrepareTEnts(); CL_PrepareParticles(); CL_AddTEnts(); CL_AddParticles();
    assert(!submitted_entities && !submitted_particles && !submitted_lights);
    puts("PASS boulders eject gray grit, tumbling stone and expanding dust without fire or lights");
}

static void TestMultiplayerAttachments(void)
{
    for (int view=0; view<4; view++) {
        ResetEffects();
        ss_state.session_active=false;
        cl_entities=test_entities[view];
        cl_numentities=16;
        cl_entity_parse_stream=test_streams[view];
        cl.playernum=view;
        cl.frame.num_entities=1;
        cl.model_draw[1]=(struct model_s *)(uintptr_t)1;
        cl.model_draw[2]=(struct model_s *)(uintptr_t)2;
        strcpy(cl.configstrings[CS_MODELS+2],PP_PARACHUTE_MODEL);

        centity_t *cent=&cl_entities[view+1];
        memset(cent,0,sizeof(*cent));
        cent->current.number=view+1;
        cent->current.modelindex=255;
        cent->current.modelindex3=2;
        cent->current.skinnum=view;
        gear_owner=&cl.clientinfo[view];
        cent->current.frame=170;
        cent->current.angles[PITCH]=-28;
        cent->prev=cent->current;
        cent->serverframe=10;
        test_streams[view][0]=cent->current;
        VectorSet(cl.refdef.vieworg,23,50,80);
        VectorSet(cl.refdef.viewangles,-84,60,0);
        cl.frame.playerstate.viewoffset[2]=22;
        CL_AddPacketEntities(&cl.frame);
        entity_t *chute=&entity_submissions[0];
        assert(submitted_entities==1 && chute->model==cl.model_draw[2]);
        assert(chute->skin==(struct image_s *)(uintptr_t)10);
        assert(!chute->frame && !chute->angles[PITCH] && chute->origin[2]==58);
        cl.playernum=(view+1)%4;
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        assert(submitted_entities==2 && chute->model==cl.model_draw[2]);
        assert(!chute->frame && !chute->angles[PITCH] && chute->origin[2]==0);
        /* The material follows the infection bit, independent of chosen color,
         * viewport, powerup shell and the previous occupant of this slot. */
        cl.zombie_skin=(struct image_s *)(uintptr_t)3;
        struct image_s *normal=entity_submissions[1].skin;
        cent->current.renderfx=test_streams[view][0].renderfx=RF_PP_INFECTED;
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        assert(entity_submissions[1].skin==cl.zombie_skin && entity_submissions[0].skin!=cl.zombie_skin);
        assert((entity_submissions[1].flags & RF_MINLIGHT) && !(entity_submissions[1].flags & RF_PP_INFECTED));
        cent->current.effects=test_streams[view][0].effects=EF_COLOR_SHELL;
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        assert(entity_submissions[1].skin==cl.zombie_skin);
        cent->current.effects=test_streams[view][0].effects=0;
        cl.zombie_body=(struct model_s *)(uintptr_t)4;
        cl.zombie_monster=(struct model_s *)(uintptr_t)5;
        cl.zombie_wings=(struct model_s *)(uintptr_t)6;
        cl.zombie_fumes=(struct model_s *)(uintptr_t)7;
        cent->current.renderfx=test_streams[view][0].renderfx=RF_PP_INFECTED|RF_PP_WINGS|RF_PP_INVISIBLE;
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        assert(submitted_entities==3 && chute->model==cl.model_draw[2]);
        entity_t *wings=&entity_submissions[1], *body=&entity_submissions[2];
        assert(wings->model==cl.zombie_wings && body->model==cl.zombie_body);
        assert(!body->skin && !wings->skin);
        assert(wings->origin[2]==body->origin[2]-12 && wings->oldorigin[2]==body->oldorigin[2]-12);
        assert((body->flags & RF_TRANSLUCENT) && (wings->flags & RF_TRANSLUCENT));
        assert(body->alpha>0 && body->alpha<.2f && wings->alpha==body->alpha);
        assert(wings->frame>=0 && wings->frame<8 && wings->oldframe==(wings->frame+7)%8);
        /* The left and paired cuts live beyond the old throw-only cutoff. */
        const int contacts[]={217,49,209};
        for (int i=0; i<3; ++i) {
            cent->current.frame=test_streams[view][0].frame=contacts[i];
            cent->prev.frame=contacts[i]-1;
            ResetOutput();
            CL_AddPacketEntities(&cl.frame);
            assert(body->frame==contacts[i] && body->oldframe==contacts[i]-1);
        }
        cent->prev.frame=170;
        cent->current.frame=test_streams[view][0].frame=0; /* Standing again. */
        cent->current.renderfx=test_streams[view][0].renderfx=RF_PP_INFECTED|RF_PP_WINGS;
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        assert(submitted_entities==3 && VectorCompare(wings->origin,body->origin));
        assert(!(body->flags & RF_TRANSLUCENT) && !(wings->flags & RF_TRANSLUCENT));
        cent->current.renderfx=test_streams[view][0].renderfx=RF_PP_INFECTED|RF_PP_MONSTER|RF_PP_FUMES;
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        assert(submitted_entities>=5 && submitted_entities<=8);
        body=&entity_submissions[submitted_entities-1];
        assert(body->model==cl.zombie_monster && !(body->flags & RF_TRANSLUCENT));
        for (unsigned i=1; i<submitted_entities-1; ++i)
            assert(entity_submissions[i].model==cl.zombie_fumes && entity_submissions[i].alpha<1);
        cent->current.renderfx=test_streams[view][0].renderfx=0;
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        assert(entity_submissions[1].skin==normal && !(entity_submissions[1].flags & RF_FULLBRIGHT));
        cl.zombie_skin=NULL;
        /* A delayed pose must keep the canopy and effects on the same body. */
        CL_RemoteSnapshot(&cl.remote_motion,250,25,100);
        CL_RecordRemotePlayer(&cl.remote_motion,&cent->current);
        cent->current.origin[0]=25;
        test_streams[view][0]=cent->current;
        CL_RemoteSnapshot(&cl.remote_motion,275,25,125);
        CL_RecordRemotePlayer(&cl.remote_motion,&cent->current);
        CL_AdvanceRemoteMotion(&cl.remote_motion,130);
        ResetOutput();
        CL_QueueEntityEffects(&cl.frame,0);
        CL_AddPacketEntities(&cl.frame);
        /* First 5 ms of motion, averaged with the initial pose. */
        assert(submitted_entities==2 && chute->origin[0]==2.5f);
        assert(entity_submissions[1].origin[0]==2.5f && entity_submissions[1].oldorigin[0]==2.5f);
        assert(cent->lerp_origin[0]==2.5f);
        /* Unnatural Senses follows the interpolated body in this viewport,
         * never its canopy or the next viewport's player state. */
        short *stats=cl.frame.playerstate.stats;
        stats[STAT_MATCH_MODE]=MATCH_ZOMBIES;
        stats[STAT_OBJECTIVE]=ROUND_LIVE;
        stats[STAT_OBJECTIVE_A+1]=1;
        stats[STAT_HEALTH]=125;
        stats[STAT_DM_PERKS]=1 << MUT_UNNATURAL_SENSES;
        cent->current.renderfx=test_streams[view][0].renderfx=RF_PP_SURVIVOR;
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        assert(submitted_entities==3 && !(entity_submissions[1].flags & RF_DEPTHHACK));
        entity_t *shell=&entity_submissions[2];
        assert(shell->model==entity_submissions[1].model && shell->origin[0]==2.5f);
        int flags=RF_DEPTHHACK|RF_TRANSLUCENT|RF_SHELL_RED|RF_PP_SURVIVOR;
        assert((shell->flags & flags)==flags && !(shell->flags & RF_WEAPONMODEL));
        assert(shell->alpha>0 && shell->alpha<1);
        stats[STAT_DM_PERKS]=0;
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        assert(submitted_entities==2);
        memset(stats,0,sizeof(cl.frame.playerstate.stats));
        cent->current.renderfx=test_streams[view][0].renderfx=0;
        memset(&cl.remote_motion,0,sizeof(cl.remote_motion));
        cl.playernum=view;
        cent->current.modelindex3=test_streams[view][0].modelindex3=0;
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        assert(!submitted_entities);

        strcpy(cl.configstrings[CS_MODELS+1],PP_MOUNT_MODEL);
        strcpy(cl.configstrings[CS_MODELS+2],"models/weapons/g_chain/tris.md2");
        cent=&cl_entities[10];
        memset(cent,0,sizeof(*cent));
        cent->current.number=10;
        cent->current.modelindex=1;
        cent->current.modelindex2=2;
        cent->current.skinnum=view;
        cent->current.renderfx=RF_PP_PLAYER_COLOR;
        cent->current.origin[2]=15;
        cent->prev=cent->current;
        cent->serverframe=10;
        test_streams[view][0]=cent->current;
        cl.frame.playerstate.stats[STAT_DM_MOUNT]=10;
        cl.frame.playerstate.pmove.origin[2]=33*8;
        VectorSet(cl.refdef.viewangles,30,90,0);
        CL_ApplyMountView(&cl.refdef,&cl.frame,test_streams[view]);
        assert(fabsf(cl.refdef.vieworg[0])<.01f && cl.refdef.vieworg[1]<-19 && cl.refdef.vieworg[2]>55);
        for (int local=1; local>=0; --local) {
            cl.frame.playerstate.stats[STAT_DM_MOUNT]=local ? 10 : 0;
            ResetOutput();
            CL_AddPacketEntities(&cl.frame);
            entity_t *base=&entity_submissions[0], *gun=&entity_submissions[1];
            assert(submitted_entities==2 && base->model==cl.model_draw[1] && gun->model==cl.model_draw[2]);
            assert(base->skin==(struct image_s *)(uintptr_t)11 && gun->skin==(struct image_s *)(uintptr_t)12);
            assert(!VectorLength(base->angles) && base->origin[2]==15);
            vec3_t pivot, tip, muzzle, forward, right, up;
            AngleVectors(gun->angles,forward,NULL,up);
            VectorMA(gun->origin,18,up,pivot);
            assert(fabsf(pivot[0])<.01f && fabsf(pivot[1])<.01f && fabsf(pivot[2]-33)<.01f);
            VectorMA(pivot,-39,forward,tip);
            assert(local ? tip[1]>33 : tip[0]>38);
            assert(CL_GetThirdPersonMuzzle(10,MZ_CHAINGUN1,muzzle,forward,right,up));
            for (int axis=0; axis<3; ++axis) assert(fabsf(tip[axis]-muzzle[axis])<.01f);
        }
    }
    gear_owner=NULL;
    puts("PASS all four views: local and remote parachutes, fixed tripod, pivoting camera and barrel");
}

static void TestFriendlyDropshipPresentation(void)
{
    const char *backends[]={"gl1","gl3","soft"};
    const char *bodies[]={"models/monsters/boss2/tris.md2","models/vehicles/platoon_dropship/body.md2","models/monsters/plastic_boss/body.md2"};
    const char *rotors[]={"models/monsters/boss2/propeller.md2","models/vehicles/platoon_dropship/main_rotor.md2","models/monsters/plastic_boss/main_rotor.md2"};
    for(int backend=0;backend<3;++backend) for(int view=0;view<4;++view) for(int moving=0;moving<2;++moving) {
        entity_t legacy[2];
        for(int family=0;family<3;++family) {
            ResetEffects();ss_state.session_active=false;renderer.string=(char *)backends[backend];
            strcpy(cl.configstrings[CS_MODELS+1],bodies[family]);
            strcpy(cl.configstrings[CS_MODELS+2],rotors[family]);
            cl.model_draw[1]=(struct model_s *)(uintptr_t)1;cl.model_draw[2]=(struct model_s *)(uintptr_t)2;
            centity_t *cent=&test_entities[view][10];memset(cent,0,sizeof(*cent));
            cent->current.number=10;cent->current.modelindex=1;cent->current.modelindex2=2;
            cent->current.frame=62;
            cent->current.renderfx=RF_FRAMELERP|RF_PP_FRIENDLY_COLOR;
            VectorSet(cent->current.origin,140,36,56);VectorSet(cent->current.old_origin,900,800,700);
            VectorSet(cent->current.angles,10,10,14);cent->prev=cent->current;
            if(moving)VectorSet(cent->prev.origin,100,20,40);
            VectorSet(cent->prev.angles,-8,350,-12);cent->serverframe=10;
            test_streams[view][0]=cent->current;
            cl_entities=test_entities[view];cl_numentities=16;cl_entity_parse_stream=test_streams[view];
            cl.playernum=view;cl.lerpfrac=.5f;cl.frame.num_entities=1;cl.frame.parse_entities=0;
            CL_AddPacketEntities(&cl.frame);
            assert(submitted_entities==2&&entity_submissions[0].model==cl.model_draw[1]&&entity_submissions[1].model==cl.model_draw[2]);
            entity_t *body=&entity_submissions[0],*rotor=&entity_submissions[1];
            assert(body->frame==0&&body->oldframe==0&&body->backlerp==0);
            float bob=moving?0.f:sinf(cl.time*.0125f+10*.37f)*2.f;
            assert(fabsf(body->origin[0]-(moving?120.f:140.f))<.001f);
            assert(fabsf(body->origin[1]-(moving?28.f:36.f))<.001f);
            assert(fabsf(body->origin[2]-(moving?48.f:56.f)-bob)<.001f);
            assert(rotor->frame==0&&rotor->oldframe==0&&rotor->backlerp==0);
            if(!family)memcpy(legacy,entity_submissions,sizeof(legacy));
            else for(int part=0;part<2;++part) {
                for(int axis=0;axis<3;++axis) {
                    assert(fabsf(entity_submissions[part].origin[axis]-legacy[part].origin[axis])<.001f);
                    assert(fabsf(entity_submissions[part].angles[axis]-legacy[part].angles[axis])<.001f);
                    assert(fabsf(entity_submissions[part].oldorigin[axis]-legacy[part].oldorigin[axis])<.001f);
                }
                assert(entity_submissions[part].flags==legacy[part].flags);
            }
        }
    }
    renderer.string="gl1";
    puts("PASS friendly dropship presentation: dedicated body/rotor retain legacy snapshot interpolation, bob, local spin and GL1/GL3/software attachment in four views");
}

static void TestPerkProps(void)
{
    ResetEffects();
    ss_state.session_active=false;
    strcpy(cl.configstrings[CS_MODELS+1],PP_FIRECRACKER_MODEL);
    cl.model_draw[1]=(struct model_s *)(uintptr_t)1;
    assert(CL_BeginSharedEffects());
    SetupProjectileTrail(0,10,1,0);
    CL_AddPacketEntities(&cl.frame);
    assert(submitted_entities==1 && submitted_lights==1 && last_light_origin[2]==26);
    float first=last_light_intensity;
    ResetOutput();
    cl.time+=60;
    test_streams[0][0].frame=PP_FIRECRACKER_FRAMES-1;
    CL_AddPacketEntities(&cl.frame);
    assert(submitted_entities==1 && submitted_lights==1 && last_light_origin[2]<20);
    assert(last_light_intensity!=first && last_light_intensity>80 && last_light_color[0]>last_light_color[1]);

    ResetOutput();
    cl_mod_grapple_cable=(struct model_s *)(uintptr_t)2;
    vec3_t start={0,0,5}, end={800,0,5};
    CL_AddRope(NULL,start,end,false,NULL);
    assert(submitted_entities>1 && submitted_entities<32 && !submitted_lights);
    assert(entity_submissions[submitted_entities/2].origin[2]<start[2]);
    for (unsigned i=0; i<submitted_entities; ++i) {
        entity_t *s=&entity_submissions[i];
        assert(s->model==cl_mod_grapple_cable && !(s->flags & (RF_FULLBRIGHT|RF_BEAM)));
        assert(s->frame>=0 && s->frame<48);
        vec3_t f, tip;
        AngleVectors(s->angles,f,NULL,NULL);
        VectorMA(s->origin,s->frame+1,f,tip);
        VectorSubtract(tip,(i+1<submitted_entities ? entity_submissions[i+1].origin : end),tip);
        assert(VectorLength(tip)<1.01f);
    }
    cl_mod_grapple_hook=(struct model_s *)(uintptr_t)3;
    refdef_t scene={.entities=entity_submissions,.num_entities=MAX_ENTITIES-1};
    cl.frame.playerstate.stats[STAT_GRAPPLE_Z]=1024;
    CL_AddLocalGrapple(&scene,start);
    assert(scene.num_entities==MAX_ENTITIES && entity_submissions[MAX_ENTITIES-1].angles[PITCH]==-90);
    assert(entity_submissions[MAX_ENTITIES-1].model==cl_mod_grapple_hook);

    /* The two seats have different previous shots. The tip moves from
     * each seat's own history to the impact point, then stays fixed. */
    ResetEffects();
    ResetRecipients();
    cl_mod_grapple_cable=(struct model_s *)(uintptr_t)2;
    cl_mod_grapple_hook=(struct model_s *)(uintptr_t)3;
    cl.frame.playerstate.stats[STAT_GRAPPLE_FLIGHT]=1;
    cl.frame.playerstate.stats[STAT_GRAPPLE_X]=200*8;
    cl.frames[9]=cl.frame;
    cl.frames[9].serverframe=9;
    cl.frames[9].playerstate.stats[STAT_GRAPPLE_X]=100*8;
    ss_state.slots[1].frames[9]=cl.frames[9];
    ss_state.slots[1].frames[9].playerstate.stats[STAT_GRAPPLE_X]=60*8;
    for (int slot=0;slot<2;++slot) {
        ResetOutput();
        cl_effect_render_slot=slot;
        CL_AddViewTEnts(NULL);
        assert(submitted_entities>1 && entity_submissions[0].model==cl_mod_grapple_hook);
        assert(entity_submissions[0].origin[0]==(slot ? 130 : 150));
    }
    cl.frame.playerstate.stats[STAT_GRAPPLE_FLIGHT]=0;
    cl.frame.playerstate.pmove.pm_flags=PMF_GRAPPLING;
    cl.lerpfrac=1;
    ResetOutput();
    CL_AddViewTEnts(NULL);
    assert(entity_submissions[0].origin[0]==200);
    cl.frame.playerstate.pmove.pm_flags=0;
    ResetOutput();
    CL_AddViewTEnts(NULL);
    assert(!submitted_entities);

    cl_mod_tentacle=(struct model_s *)(uintptr_t)4;
    cl_mod_grabber=(struct model_s *)(uintptr_t)5;
    cl_mod_climbing_claw=(struct model_s *)(uintptr_t)6;
    cl_mod_sinew=(struct model_s *)(uintptr_t)7;
    cl.frame.playerstate.stats[STAT_MATCH_MODE]=MATCH_ZOMBIES;
    cl.frame.playerstate.stats[STAT_OBJECTIVE_A+1]=1;
    cl.frame.playerstate.stats[STAT_GRAPPLE_FLIGHT]=GRAPPLE_OUTBOUND;
    cl.frame.playerstate.stats[STAT_GRAPPLE_Z]=5*8;
    cl.lerpfrac=.5f;
    for(int slot=0;slot<2;++slot) {
        ResetOutput();
        cl_effect_render_slot=slot;
        cl.frame.playerstate.stats[STAT_DM_PERKS]=0;
        CL_AddLocalGrapple(NULL,vec3_origin);
        assert(submitted_entities>2 && entity_submissions[0].model==cl_mod_climbing_claw);
        assert(entity_submissions[0].origin[0]==(slot?130:150));
        assert(entity_submissions[0].origin[2]==2.5f);
        for(unsigned i=1;i<submitted_entities;++i) {
            entity_t *link=&entity_submissions[i];
            assert(link->model==cl_mod_sinew && link->frame>=0 && link->frame<48);
            vec3_t axis,delta;
            AngleVectors(link->angles,axis,NULL,NULL);
            VectorMA(link->origin,link->frame+1,axis,delta);
            if(i+1==submitted_entities) VectorMA(delta,16,axis,delta);
            VectorSubtract(delta,entity_submissions[(i+1)%submitted_entities].origin,delta);
            assert(VectorLength(delta)<1.01f);
        }
        ResetOutput();
        cl.frame.playerstate.stats[STAT_DM_PERKS]=1 << MUT_TENTACLES;
        CL_AddLocalGrapple(NULL,vec3_origin);
        assert(submitted_entities>2 && entity_submissions[0].model==cl_mod_grabber);
        assert(entity_submissions[0].frame==(cl.time/60)%6);
        vec3_t forward,tip;
        AngleVectors(entity_submissions[0].angles,forward,NULL,NULL);
        VectorMA(entity_submissions[0].origin,14,forward,tip);
        assert(fabsf(tip[0]-(slot?130:150))<.001f && fabsf(tip[2]-2.5f)<.001f);
        for(unsigned i=1;i<submitted_entities;++i) {
            assert(entity_submissions[i].model==cl_mod_tentacle);
            vec3_t delta;
            VectorSubtract(entity_submissions[i].origin,
                entity_submissions[(i+1)%submitted_entities].origin,delta);
            assert(VectorLength(delta)<=14.001f);
        }
    }
    scene.num_entities=MAX_ENTITIES-1;
    cl.lerpfrac=1;
    cl.frame.playerstate.stats[STAT_GRAPPLE_FLIGHT]=GRAPPLE_VEHICLE;
    CL_AddLocalGrapple(&scene,start);
    entity_t *head=&entity_submissions[MAX_ENTITIES-1];
    assert(scene.num_entities==MAX_ENTITIES && head->model==cl_mod_grabber);
    assert(head->frame==3 && head->origin[0]==186 && head->origin[2]==5);
    scene.num_entities=MAX_ENTITIES-1;
    cl.frame.playerstate.stats[STAT_DM_PERKS]=0;
    cl.frame.playerstate.stats[STAT_GRAPPLE_FLIGHT]=0;
    cl.frame.playerstate.pmove.pm_flags=PMF_GRAPPLING;
    CL_AddLocalGrapple(&scene,start);
    assert(scene.num_entities==MAX_ENTITIES && head->model==cl_mod_climbing_claw);
    assert(head->origin[0]==200 && head->origin[2]==5);
    cl.frame.playerstate.pmove.pm_flags=0;
    cl_entities=test_entities[1]; cl_numentities=16; cl.playernum=0;
    cl_entities[2].current.renderfx=RF_PP_INFECTED;
    CL_Beams_Set(&cl_beams[0],2,0,cl_mod_grapple_cable,start,end,NULL,BEAM_LIFETIME_MS);
    VectorCopy(end,cl_beams[0].previous_tip);
    ResetOutput();
    CL_AddBeams();
    assert(submitted_entities>2 && entity_submissions[0].model==cl_mod_grabber);
    assert(entity_submissions[0].frame==3);
    cl_entities[2].current.renderfx=RF_PP_INFECTED|RF_PP_CLIMBING_CLAW;
    ResetOutput();
    CL_AddBeams();
    assert(submitted_entities>2 && entity_submissions[0].model==cl_mod_climbing_claw);
    for(unsigned i=1;i<submitted_entities;++i)
        assert(entity_submissions[i].model==cl_mod_sinew && entity_submissions[i].origin[2]==5);
    cl_entities[2].current.renderfx=0;
    ResetOutput();
    CL_AddBeams();
    assert(submitted_entities>2 && entity_submissions[0].model==cl_mod_grapple_hook);
    puts("PASS animated fuse, human hook, Climbing Claw and Tentacles per seat, remote and stereo entity budget");
}

static void TestProjectilePresentation(void)
{
    const char *paths[]={"models/objects/rocket/tris.md2","models/objects/grenade/tris.md2",
        "models/objects/grenade2/tris.md2","models/objects/mortar/tris.md2"};
    for(int kind=0;kind<4;++kind) for(int views=1;views<=4;views+=3) {
        ResetEffects();ss_state.session_active=false;
        strcpy(cl.configstrings[CS_MODELS+1],paths[kind]);
        cl.model_draw[1]=(struct model_s *)(uintptr_t)1;
        assert(CL_BeginSharedEffects());
        for(int view=0;view<views;++view)
            SetupProjectileTrail(view,10,.5f,kind?EF_GRENADE:EF_ROCKET);
        CL_EmitQueuedEntityEffects();CL_PrepareParticles();
        assert(cl_effect_stats.particles_created>0&&cl_effect_stats.entity_effect_evaluations==1);
        assert(cl_effect_stats.entity_effect_reuses==(unsigned)(views-1));
        for(int view=0;view<views;++view) {
            ResetOutput();cl_effect_render_slot=view;
            cl_entities=test_entities[view];cl_entity_parse_stream=test_streams[view];cl.playernum=view;
            CL_AddPacketEntities(&cl.frame);CL_AddParticles();
            assert(submitted_entities==1&&submitted_particles>0);
            assert(entity_submissions[0].model==cl.model_draw[1]&&entity_submissions[0].frame==0);
            assert(submitted_lights==(kind?0u:1u));
            if(!kind) {
                assert(last_light_intensity==200.f&&last_light_color[0]==1.f&&
                    last_light_color[1]==1.f&&last_light_color[2]==0.f);
            }
        }
    }
    puts("PASS flying projectile presentation: static rocket/GL/hand-grenade/mortar models, smoke, rocket light, shared single/four-view trails");
}

static void TestTrailInputs(void)
{
    uint64_t single;
    unsigned int rng;
    ResetEffects(); ss_state.session_active=false;
    assert(CL_BeginSharedEffects()); SetupTrail(0,10,0.5f); CL_EmitQueuedEntityEffects(); single=cl_effect_stats.particles_created;
    assert(single>0);
    ResetEffects(); assert(CL_BeginSharedEffects());
    SetupTrail(1,10,0.5f); SetupTrail(0,10,0.5f); CL_EmitQueuedEntityEffects(); CL_PrepareParticles();
    assert(cl_effect_stats.particles_created==single && cl_effect_stats.entity_effect_evaluations==1 && cl_effect_stats.entity_effect_reuses==1);
    assert(!memcmp(&test_entities[0][10],&test_entities[1][10],sizeof(centity_t)));
    rng=random_calls;
    { centity_t saved=test_entities[0][10];
      cl.model_draw[1]=(struct model_s *)(uintptr_t)1;
      cl_effect_render_slot=1; CL_AddPacketEntities(&cl.frame); CL_AddTEnts(); CL_AddParticles(); assert(submitted_particles==single);
      ResetOutput(); cl_effect_render_slot=0; CL_AddPacketEntities(&cl.frame); CL_AddTEnts(); CL_AddParticles();
      assert(submitted_particles==single && random_calls==rng && !memcmp(&saved,&test_entities[0][10],sizeof(saved)));
      assert(cl_effect_stats.particles_created==single); }
    ResetEffects(); assert(CL_BeginSharedEffects());
    SetupTrail(0,10,0.25f); SetupTrail(1,10,0.75f); CL_EmitQueuedEntityEffects(); CL_PrepareParticles();
    assert(cl_effect_stats.entity_effect_evaluations==2 && cl_effect_stats.entity_effect_reuses==0);
    cl_effect_render_slot=0; CL_AddParticles(); assert(submitted_particles>0 && submitted_particles<cl_effect_stats.prepared_particles);
    ResetOutput(); cl_effect_render_slot=1; CL_AddParticles(); assert(submitted_particles>0 && submitted_particles<cl_effect_stats.prepared_particles);
    ResetEffects(); assert(CL_BeginSharedEffects());
    SetupTrail(0,10,0.5f); SetupTrail(1,11,0.5f); CL_EmitQueuedEntityEffects(); CL_PrepareParticles();
    assert(cl_effect_stats.entity_effect_evaluations==2 && cl_effect_stats.entity_effect_reuses==0);
    cl_effect_render_slot=0; CL_AddParticles(); assert(submitted_particles==cl_effect_stats.prepared_particles);
    printf("PASS trails: one/two equivalent views both create %llu particles; differing interpolation and disjoint snapshot union retained\n",(unsigned long long)single);
}

static void TestSpritePreparation(void)
{
    explosion_t *e; unsigned int rng; uint64_t updates;
    ResetEffects(); ss_state.session_active=false;
    e=CL_AllocExplosion(); e->type=ex_mflash_billboard; e->duration=1000; e->start=cl.time;
    e->ent.oldorigin[0]=10; e->velocity[0]=20; e->effect_only_slot=2;
    cl.time+=100; CL_PrepareTEnts(); assert(fabsf(e->ent.origin[0]-12)<0.001f);
    updates=cl_effect_stats.sprite_updates; rng=random_calls;
    cl_effect_render_slot=0; CL_AddTEnts(); assert(submitted_entities==0);
    cl_effect_render_slot=1; CL_AddTEnts(); assert(submitted_entities==1 && fabsf(entity_submissions[0].origin[0]-12)<0.001f);
    assert(cl_effect_stats.sprite_updates==updates && random_calls==rng);
    cl.time+=100; CL_PrepareTEnts(); assert(fabsf(e->ent.origin[0]-14)<0.001f);
    puts("PASS sprites: scoped submission, shared update once, immutable spawn origin prevents accumulated velocity drift");
}

static void TestBulletImpacts(void)
{
    const int types[] = {TE_GUNSHOT, TE_SHOTGUN, TE_BULLET_SPARKS, TE_SPARKS, TE_BLOOD, TE_GREENBLOOD};
    const unsigned int particle_counts[] = {40, 20, 6, 6, 60, 60};
    vec3_t pos = {5, 6, 7}, normal = {0, 0, 1};
    byte buffer[64]; size_t i;
    struct model_s *smoke=(struct model_s *)(uintptr_t)2;
    struct model_s *flash=(struct model_s *)(uintptr_t)3;
    struct model_s *legacy_smoke=(struct model_s *)(uintptr_t)4;
    struct model_s *legacy_flash=(struct model_s *)(uintptr_t)5;

    for (i=0; i<sizeof(types)/sizeof(types[0]); ++i) {
        ResetEffects();
        cl_mod_smoke_sprite=smoke; cl_mod_explosion_sprite=flash;
        cl_mod_smoke=legacy_smoke; cl_mod_flash=legacy_flash;
        SZ_Init(&net_message,buffer,sizeof(buffer));
        MSG_WriteByte(&net_message,types[i]); MSG_WritePos(&net_message,pos); MSG_WriteDir(&net_message,normal);
        MSG_BeginReading(&net_message); CL_ParseTEnt();
        assert(cl_effect_stats.particles_created==particle_counts[i]);
        CL_PrepareParticles(); CL_AddParticles();
        assert(submitted_particles==particle_counts[i]);
        for (unsigned int j=0; j<submitted_particles; ++j) {
            unsigned int color=submissions[j].color;
            unsigned int red=color/36, green=color/6%6, blue=color%6;
            if (types[i]==TE_BLOOD)
                assert(color<216 && red>green && red>blue);
            else if (types[i]==TE_GREENBLOOD)
                assert(color<216 && green>red && green>blue);
            else
                assert(color>=216 && color<255);
        }
        if (types[i]==TE_BLOOD || types[i]==TE_GREENBLOOD || types[i]==TE_SPARKS) {
            assert(cl_explosions[0].type==ex_free);
            continue;
        }
        assert(cl_explosions[0].type==ex_impact_sprite && cl_explosions[0].ent.model==smoke);
        assert(cl_explosions[1].type==ex_impact_sprite && cl_explosions[1].ent.model==flash);
        assert(cl_explosions[0].ent.skinnum==-24 && cl_explosions[1].ent.skinnum==-16);
        CL_PrepareTEnts(); CL_AddTEnts(); assert(submitted_entities==2);
        cl.time+=100; ResetOutput(); CL_PrepareTEnts(); CL_AddTEnts();
        assert(submitted_entities==1 && entity_submissions[0].model==smoke);
        cl.time+=201; ResetOutput(); CL_PrepareTEnts(); CL_AddTEnts(); assert(submitted_entities==0);
    }
    for (int skin=SPLASH_PLASTIC_GREEN; skin<=SPLASH_PLASTIC_WHITE; ++skin) {
        ResetEffects();
        SZ_Init(&net_message,buffer,sizeof(buffer));
        MSG_WriteByte(&net_message,TE_SPLASH); MSG_WriteByte(&net_message,60);
        MSG_WritePos(&net_message,pos); MSG_WriteDir(&net_message,normal);
        MSG_WriteByte(&net_message,skin);
        MSG_BeginReading(&net_message); CL_ParseTEnt();
        assert(net_message.readcount==net_message.cursize);
        assert(cl_effect_stats.particles_created==60 && !sound_calls);
        assert(cl_explosions[0].type==ex_free);
        const byte *shades=plastic_impact_shades[skin-SPLASH_PLASTIC_GREEN];
        CL_PrepareParticles(); CL_AddParticles();
        assert(submitted_particles==60);
        for (unsigned int j=0; j<submitted_particles; ++j)
            assert(memchr(shades,submissions[j].color,4));
    }
    ResetEffects();
    SZ_Init(&net_message,buffer,sizeof(buffer));
    MSG_WriteByte(&net_message,TE_SPLASH); MSG_WriteByte(&net_message,96);
    MSG_WritePos(&net_message,pos); MSG_WriteDir(&net_message,normal);
    MSG_WriteByte(&net_message,SPLASH_SHOCKWAVE);
    MSG_BeginReading(&net_message); CL_ParseTEnt();
    assert(net_message.readcount==net_message.cursize && cl_effect_stats.particles_created==96);
    cl.time+=200;
    CL_PrepareParticles(); CL_AddParticles();
    assert(submitted_particles==96);
    for (unsigned int j=0; j<submitted_particles; ++j) {
        particle_t *p=&submissions[j];
        float radius=hypotf(p->origin[0]-pos[0],p->origin[1]-pos[1]);
        assert(fabsf(radius-(18+DM_SHOCKWAVE_RADIUS)*.5f)<.01f && fabsf(p->alpha-.5f)<.001f);
    }
    /* Handheld four-player impacts retain a dust burst and both hit sprites. */
    ResetEffects(); ResetRecipients(); ss_state.requested_players=4;
    viddef.width=viddef.height=240;
    cl_mod_smoke_sprite=smoke; cl_mod_explosion_sprite=flash;
    SZ_Init(&net_message,buffer,sizeof(buffer));
    MSG_WriteByte(&net_message,TE_GUNSHOT); MSG_WritePos(&net_message,pos); MSG_WriteDir(&net_message,normal);
    MSG_BeginReading(&net_message); CL_ParseTEnt();
    assert(cl_effect_stats.particles_created==8);
    assert(cl_explosions[0].ent.model==smoke && cl_explosions[1].ent.model==flash);
    viddef.width=640;
    assert(!CL_UseCompactWeaponEffects());
    viddef.width=240; ss_state.requested_players=2;
    assert(!CL_UseCompactWeaponEffects());
    viddef.width=viddef.height=0;
    /* Legacy muzzle effects can still use the installed models. */
    ResetEffects(); cl_mod_smoke=smoke; cl_mod_flash=flash;
    cl_mod_smoke_sprite=flash; cl_mod_explosion_sprite=smoke;
    CL_SmokeAndFlash(pos);
    assert(cl_explosions[0].type==ex_misc && cl_explosions[0].ent.model==smoke);
    assert(cl_explosions[1].type==ex_flash && cl_explosions[1].ent.model==flash);
    ResetEffects(); CL_SmokeAndFlash(pos);
    assert(cl_explosions[0].type==ex_free); /* no missing-model submissions */
    cl_mod_smoke=legacy_smoke; cl_mod_flash=legacy_flash;
    CL_BulletImpactSprites(pos);
    assert(cl_explosions[0].type==ex_free); /* no legacy color bleed without shipped sprites */
    puts("PASS bullet impacts: gray dust, sparks and bundled sprites with legacy models installed");
}

static void TestBeamViews(void)
{
    vec3_t offset={0,0,0}, origin;
    unsigned int rng, owner_particles;
    uint64_t created;
    ResetEffects(); ResetRecipients();
    cl_effect_render_slot=1; cl.playernum=1; cl.refdef.vieworg[0]=100;
    cl.frame.serverframe=10; cl.frame.playerstate.gunoffset[0]=10;
    ss_state.slots[1].frames[9].serverframe=9;
    ss_state.slots[1].frames[9].valid=true;
    ss_state.slots[1].frames[9].playerstate.gunoffset[0]=0;
    cl.frames[9].serverframe=9; cl.frames[9].valid=true;
    cl.frames[9].playerstate.gunoffset[0]=1000;
    AngleVectors(vec3_origin,cl.v_forward,cl.v_right,cl.v_up);
    AdjustToWeapon(offset,1,origin);
    assert(fabsf(origin[0]-105)<0.001f);
    cl_heatbeams[0].model=(struct model_s *)(uintptr_t)1;
    cl_heatbeams[0].entity=2; cl_heatbeams[0].endtime=cl.time+100;
    cl_heatbeams[0].start[0]=100; cl_heatbeams[0].end[0]=200;
    assert(CL_BeginSharedEffects()); CL_PrepareViewBeamParticles(); CL_PrepareTEnts(); CL_PrepareParticles();
    rng=random_calls; created=cl_effect_stats.particles_created;
    CL_AddHeatBeams(); CL_AddParticles(); owner_particles=submitted_particles; assert(owner_particles>0);
    ResetOutput(); cl_effect_render_slot=0; cl.playernum=0; CL_AddHeatBeams(); CL_AddParticles();
    assert(submitted_particles>0 && owner_particles+submitted_particles==cl_effect_stats.prepared_particles);
    assert(random_calls==rng && cl_effect_stats.particles_created==created);
    puts("PASS beams: secondary snapshot history, owner-scoped rings, one shared world shell, read-only per-view submission");
}

static void WriteEmptyFrame(sizebuf_t *msg,int frame,int delta)
{
    SZ_Clear(msg);
    MSG_WriteLong(msg,frame); MSG_WriteLong(msg,delta); MSG_WriteByte(msg,0);
    MSG_WriteByte(msg,1); MSG_WriteByte(msg,0xaa);
    MSG_WriteByte(msg,svc_playerinfo); MSG_WriteShort(msg,PS_FOV); MSG_WriteByte(msg,90);
    MSG_WriteLong(msg,0); MSG_WriteLong(msg,0); /* stat bits 0-31, 32-63 */
    MSG_WriteByte(msg,svc_packetentities); MSG_WriteShort(msg,0);
    MSG_BeginReading(msg);
}

static void TestMapTransition(void)
{
    static centity_t entities[32];
    ss_local_player_t *slot;
    byte bytes[256]; sizebuf_t msg;
    ResetEffects(); ResetRecipients(); slot=&ss_state.slots[1];
    SZ_Init(&slot->netchan.message,slot->netchan.message_buf,sizeof(slot->netchan.message_buf));
    SZ_Init(&msg,bytes,sizeof(bytes));
    slot->entities=entities; slot->entity_count=32;
    cl.servercount=slot->servercount=100;
    slot->snapshot_valid=true; slot->frame.valid=true;
    assert(SS_GetViewFrame(slot)==&slot->frame);
    ++cl.servercount;
    assert(!SS_GetViewFrame(slot)); /* stale model indices cannot render */
    --cl.servercount;
    slot->snapshot_valid=false;
    assert(!SS_GetViewFrame(slot)); /* no server-playerstate/old-entity mix */
    slot->snapshot_valid=true;
    slot->frames[8].valid=true; slot->frames[8].serverframe=8;
    slot->parse_entities[37].modelindex=5; slot->parse_entities_num=38;
    slot->entities[9].current.modelindex=5;
    slot->inventory[7]=9; strcpy(slot->layout,"old-map");
    strcpy(slot->screen_image.pic,"old-map-image"); slot->screen_image.endtime=5000;
    slot->cmds[5].forwardmove=123; slot->muzzle_flash_seq=44; slot->viewmodel_valid=true;
    slot->axis_left_x=12345; slot->attack_down=true;
    transmit_calls=0; test_loopback_slot=0;
    SS_HandleStuffText(slot,"changing\n");
    assert(!slot->snapshot_valid && slot->servercount==0 && slot->connection_state==ca_connected);
    assert(!slot->frame.valid && !slot->frames[8].valid && !slot->parse_entities_num);
    assert(!slot->parse_entities[37].modelindex && !slot->entities[9].current.modelindex);
    assert(!slot->inventory[7] && !slot->layout[0] && !slot->cmds[5].forwardmove);
    assert(!slot->screen_image.pic[0] && !slot->screen_image.endtime);
    assert(!slot->muzzle_flash_seq && !slot->viewmodel_valid && transmit_calls==0);
    assert(slot->axis_left_x==12345 && slot->attack_down); /* held input survives */
    strcpy(slot->screen_image.pic,"old-map-image"); slot->screen_image.endtime=5000;
    SS_HandleStuffText(slot,"reconnect\n");
    assert(!slot->screen_image.pic[0] && !slot->screen_image.endtime);
    assert(transmit_calls==1 && transmitted_slot==1 && test_loopback_slot==0);
    assert(transmitted_length==5 && transmitted_command[0]==clc_stringcmd && !strcmp((char *)transmitted_command+1,"new"));
    /* Even serverdata without a preceding changing command clears all delta
     * history, so a recycled server tick cannot refer to the old map. */
    slot->frames[8].valid=true; slot->frames[8].serverframe=8;
    strcpy(slot->screen_image.pic,"old-map-image"); slot->screen_image.endtime=5000;
    MSG_WriteLong(&msg,PROTOCOL_VERSION); MSG_WriteLong(&msg,101);
    MSG_WriteByte(&msg,0); MSG_WriteString(&msg,"baseq2");
    MSG_WriteShort(&msg,1); MSG_WriteString(&msg,"new map");
    MSG_BeginReading(&msg); SS_ParseServerData(slot,&msg);
    assert(slot->servercount==101 && slot->playernum==1 && !slot->frames[8].valid);
    assert(!slot->screen_image.pic[0] && !slot->screen_image.endtime);
    assert(!slot->snapshot_valid && slot->connection_state==ca_connected);
    SS_HandleStuffText(slot,"precache 101\n");
    assert(transmit_calls==2 && !strcmp((char *)transmitted_command+1,"begin 101"));
    assert(slot->connection_state==ca_active && !SS_GetViewFrame(slot));
    WriteEmptyFrame(&msg,9,8); SS_ParseFrame(slot,&msg);
    assert(!slot->snapshot_valid && !SS_GetViewFrame(slot));
    WriteEmptyFrame(&msg,1,-1); SS_ParseFrame(slot,&msg);
    assert(slot->snapshot_valid && slot->frame.valid && slot->frame.areabits[0]==0xaa);
    assert(!SS_GetViewFrame(slot)); /* primary has not registered new map */
    cl.servercount=101;
    assert(SS_GetViewFrame(slot) && SS_GetViewFrame(slot)->playerstate.fov==90);
    slot->connection_state=ca_connected;
    assert(!SS_GetViewFrame(slot));
    puts("PASS map changes: secondary changing/reconnect handshake, full history reset, held input preserved, generation/connection/snapshot presentation gates");
}

/* Protocol 3401: stats 32-63 travel in a second bit mask and pm_flags is a
 * short, so both survive a split-screen slot's frame parse. */
static void TestWidePlayerState(void)
{
    ss_local_player_t *slot=&ss_state.slots[1];
    byte bytes[256]; sizebuf_t msg;
    SZ_Init(&msg,bytes,sizeof(bytes));
    MSG_WriteLong(&msg,2); MSG_WriteLong(&msg,-1); MSG_WriteByte(&msg,0);
    MSG_WriteByte(&msg,1); MSG_WriteByte(&msg,0xaa);
    MSG_WriteByte(&msg,svc_playerinfo); MSG_WriteShort(&msg,PS_M_FLAGS);
    MSG_WriteShort(&msg,PMF_COOP_DOWNED|0x100);
    MSG_WriteLong(&msg,1<<3); MSG_WriteLong(&msg,1<<(40-32));
    MSG_WriteShort(&msg,-7); MSG_WriteShort(&msg,1234);
    MSG_WriteByte(&msg,svc_packetentities); MSG_WriteShort(&msg,0);
    MSG_BeginReading(&msg); SS_ParseFrame(slot,&msg);
    assert(MAX_STATS==64 && slot->frame.valid);
    assert(slot->frame.playerstate.pmove.pm_flags==(PMF_COOP_DOWNED|0x100));
    assert(slot->frame.playerstate.stats[3]==-7 && slot->frame.playerstate.stats[40]==1234);
    assert(msg.readcount==msg.cursize);
}

static void TestStyleEffects(void)
{
    cvar_t *saved = cl_stylefx;
    cl_stylefx = &one;
    SetupSplitMuzzleObservers(2, 2);
    cl.playernum = 1;
    CL_SetEffectScope(1, -1, false);
    clientinfo_t *owner = &cl.clientinfo[1];
    owner->paint[BAG_WEAPON] = 2;
    owner->paint[BAG_SLOTS + BAG_GUN_M16] = BAG_PRESTIGE;
    CL_PlayMuzzleFlash(2, MZ_MACHINEGUN);
    assert(!cl_effect_stats.particles_created);
    owner->style = BAG_TRACER;
    CL_PlayMuzzleFlash(2, MZ_MACHINEGUN | MZ_SILENCED);
    cl_entities[2].current.renderfx = RF_PP_INVISIBLE;
    CL_PlayMuzzleFlash(2, MZ_MACHINEGUN);
    cl_entities[2].current.renderfx = 0;
    CL_PlayMuzzleFlash(2, MZ_ROCKET);
    assert(!cl_effect_stats.particles_created);
    CL_PlayMuzzleFlash(2, MZ_MACHINEGUN);
    CL_PrepareParticles();
    cl_effect_render_slot = 0;
    CL_AddParticles();
    assert(!submitted_particles);
    cl_effect_render_slot = 1;
    CL_AddParticles();
    assert(submitted_particles == 10 && submissions[1].color == CL_FinishAccent(BAG_PRESTIGE));
    cl.time += 100;
    CL_PrepareParticles();
    assert(!cl_effect_stats.active_particles);

    byte payload[16];
    vec3_t center = {50, 0, 32}, up = {0, 0, 1};
    SZ_Init(&net_message, payload, sizeof(payload));
    MSG_WriteByte(&net_message, TE_LASER_SPARKS);
    MSG_WriteByte(&net_message, 0);
    MSG_WritePos(&net_message, center);
    MSG_WriteDir(&net_message, up);
    MSG_WriteByte(&net_message, 1);
    MSG_BeginReading(&net_message);
    CL_ParseTEnt();
    assert(!cl_effect_stats.active_particles);
    owner->style = BAG_KILLFX;
    owner->paint[BAG_BODY] = 3;
    MSG_BeginReading(&net_message);
    CL_ParseTEnt();
    ResetOutput();
    CL_PrepareParticles();
    CL_AddParticles();
    assert(net_message.readcount == net_message.cursize && submitted_particles == 30);
    assert(submissions[0].color == CL_FinishAccent(3) && !submitted_lights);
    cl.time += 500;
    CL_PrepareParticles();
    assert(!cl_effect_stats.active_particles);

    ResetEffects();
    ss_state.session_active = false;
    SetupProjectileTrail(0, 10, 1, 0);
    cl.model_draw[1] = (struct model_s *)(uintptr_t)1;
    test_streams[0][0].renderfx = RF_PP_PLAYER_COLOR;
    test_streams[0][0].skinnum = 1;
    const char *vehicles[] = {"models/monsters/plastic_tank/hull.md2",
        "models/vehicles/plastic_jeep/tris.md2", "models/monsters/plastic_helicopter/body.md2"};
    for (size_t i = 0; i < ARRLEN(vehicles); ++i) {
        strcpy(cl.configstrings[CS_MODELS + 1], vehicles[i]);
        owner->style = BAG_EXHAUST;
        ResetOutput();
        CL_AddPacketEntities(&cl.frame);
        assert(submitted_particles == 12 && submissions[0].origin[0] < 65 && !submitted_lights);
        assert(!cl_effect_stats.active_particles);
        ResetOutput();
        owner->style = 0;
        CL_AddPacketEntities(&cl.frame);
        assert(!submitted_particles);
    }
    owner->style = BAG_EXHAUST | BAG_TRACER | BAG_KILLFX;
    cl_stylefx = &zero;
    CL_AddPacketEntities(&cl.frame);
    assert(!submitted_particles && !CL_StyleOwner(1, BAG_TRACER) && !CL_StyleOwner(1, BAG_KILLFX));
    cl_stylefx = saved;
    puts("PASS optional styles: scoped shot streaks, killer burst, occupied vehicle exhaust and viewer opt-out");
}

int main(void)
{
    Swap_Init();
    TestMonstrosityChange(); TestZombieFumes(); TestBoulderImpact();
    TestOccurrences(); TestParticleFrame(); TestAuthoredWeaponADS(); TestPlayerMuzzleFlashes(); TestDualPistolViews();
    TestCompactMuzzleLight(); TestScopedModelMuzzleFlashes(); TestMovingSplitViewMuzzle(); TestPrimaryViewHistory(); TestFlamethrowerAndMortarPresentation(); TestSniperSplitZoom(); TestGrenadeLauncherAndHandGrenadeFlashes(); TestSplitMuzzleScopes(); TestMuzzleModelMatrix(); TestAttachedPlayerMuzzleFlashes(); TestSoldierPlayerReports(); TestHeavyMuzzleFlash(); TestHelicopterMuzzleFlash(); TestFriendlyDropshipPresentation(); TestPilotCockpit(); TestMultiplayerAttachments(); TestPerkProps(); TestProjectilePresentation(); TestTrailInputs(); TestSpritePreparation(); TestBulletImpacts(); TestBeamViews(); TestMapTransition(); TestWidePlayerState();
    TestStyleEffects();
    puts("All shared-effect production regressions passed.");
    return 0;
}
