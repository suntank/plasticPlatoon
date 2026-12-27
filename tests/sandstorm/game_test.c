#include "../../src/game/header/local.h"
#include "../../src/game/header/bot_modes.h"
#include <assert.h>
#include <stdarg.h>
#include <unistd.h>
#include "../tagged_alloc.h"

extern game_export_t *GetGameAPI(game_import_t *imports);
extern void SP_trigger_platoon_extract(edict_t *self);
extern void platoon_extract_think(edict_t *self);
extern void SP_misc_platoon_dropship(edict_t *self);
extern void platoon_dropship_think(edict_t *self);
extern void SP_trigger_counter(edict_t *self);
extern void SP_target_changelevel(edict_t *self);
extern void SP_target_platoon_intermission(edict_t *self);
extern void Killed(edict_t *target, edict_t *inflictor, edict_t *attacker,
                   int damage, vec3_t point);
extern void CheckDMRules(void);
extern void Cmd_Score_f(edict_t *ent);
extern void SV_CalcBlend(edict_t *ent);
extern void NoAmmoWeaponChange(edict_t *ent);
extern void TossClientWeapon(edict_t *ent);
extern void CopyToBodyQue(edict_t *ent);
extern void ClientObituary(edict_t *self, edict_t *inflictor, edict_t *attacker);

static cvar_t clients, entities, zero, cooperative;
enum { TEST_CLIENT_CAPACITY = 3 };
static int center_calls[TEST_CLIENT_CAPACITY + 1];
static char center_text[TEST_CLIENT_CAPACITY + 1][128];
static char layouts[TEST_CLIENT_CAPACITY + 1][1024], layout_message[1024];
static int message_bytes[4], message_count;
static int purchase_sounds[TEST_CLIENT_CAPACITY + 1], purchase_sound_index[TEST_CLIENT_CAPACITY + 1];
static char model_names[64][MAX_QPATH];
static int model_count;
static int capture_media_rebind, capture_ship_index, media_rebind_calls;
static edict_t before_media_rebind;
static qboolean block_pickup_trace;
static int pickup_sound;
static void link_entity(edict_t *ent)
{
    VectorAdd(ent->s.origin, ent->mins, ent->absmin);
    VectorAdd(ent->s.origin, ent->maxs, ent->absmax);
    VectorSubtract(ent->maxs, ent->mins, ent->size);
}
static void set_model(edict_t *ent, char *model)
{
    if (model[0] == '*')
    {
        VectorSet(ent->mins, -128, -128, 0);
        VectorSet(ent->maxs, 128, 128, 128);
    }
    else
    {
        ent->s.modelindex = gi.modelindex(model);
    }
}
static trace_t pickup_trace(vec3_t start, vec3_t mins, vec3_t maxs,
                            vec3_t end, edict_t *pass, int mask)
{
    trace_t trace = {.fraction = block_pickup_trace ? 0 : 1, .ent = g_edicts};
    const float *destination = block_pickup_trace ? start : end;
    float bottom = mins ? mins[2] : 0;
    VectorCopy(destination, trace.endpos);
    if (!block_pickup_trace && end[2] + bottom < 0 && start[2] + bottom >= 0)
    {
        trace.fraction = (start[2] + bottom) / (start[2] - end[2]);
        trace.endpos[2] = -bottom;
        trace.plane.normal[2] = 1;
        trace.plane.type = 2;
    }
    if (trace.fraction == 1)
        trace.ent = NULL;
    return trace;
}
static trace_t clear_spawn_trace(vec3_t start, vec3_t mins, vec3_t maxs,
                                 vec3_t end, edict_t *pass, int mask)
{
    trace_t trace = {.fraction = 1};
    VectorCopy(end, trace.endpos);
    return trace;
}
static int empty_contents(vec3_t point) { return 0; }
static int no_triggers(vec3_t mins, vec3_t maxs, edict_t **list, int maxcount, int type)
{
    return 0;
}
static int match_cues, match_cue_index;
static void play_sound(edict_t *ent, int channel, int soundindex, float volume,
                       float attenuation, float time_offset)
{
    if (ent == world && channel == (CHAN_VOICE | CHAN_RELIABLE))
    {
        assert(attenuation == ATTN_NONE);
        ++match_cues;
        match_cue_index = soundindex;
    }
    if (channel == CHAN_ITEM)
        pickup_sound = soundindex;
}
static int model_index(char *name)
{
    if(!name)return 0;
    if(capture_media_rebind&&(!strcmp(name,"models/vehicles/platoon_dropship/body.md2")||
            !strcmp(name,"models/vehicles/platoon_dropship/main_rotor.md2"))) {
        if(!media_rebind_calls)memcpy(&before_media_rebind,&g_edicts[capture_ship_index],sizeof(before_media_rebind));
        ++media_rebind_calls;
    }
    for (int i=1;i<=model_count;++i) if (!strcmp(model_names[i],name)) return i;
    assert(model_count<63);snprintf(model_names[++model_count],MAX_QPATH,"%s",name);return model_count;
}
static void unlink_entity(edict_t *self) { (void)self; }
static char music_track[MAX_QPATH], match_goal[64];
static char awards_music[TEST_CLIENT_CAPACITY + 1][MAX_QPATH];
static char player_skins[MAX_CLIENTS][MAX_QPATH];
static int zombie_speed, zombie_jump;
static void config_string(int index, char *value)
{
    if (index == CS_ZOMBIE_SPEED) zombie_speed = atoi(value);
    if (index == CS_ZOMBIE_JUMP) zombie_jump = atoi(value);
    if (index >= CS_PLAYERSKINS && index < CS_PLAYERSKINS + MAX_CLIENTS)
        Q_strlcpy(player_skins[index - CS_PLAYERSKINS], value, MAX_QPATH);
    if (index == CS_CDTRACK)
        Q_strlcpy(music_track, value, sizeof(music_track));
    if (index == CS_MATCH_GOAL)
        Q_strlcpy(match_goal, value, sizeof(match_goal));
}
static void write_byte(int value)
{
    if (message_count < ARRLEN(message_bytes))
        message_bytes[message_count] = value;
    ++message_count;
}
static void write_string(char *value) { Q_strlcpy(layout_message, value, sizeof(layout_message)); }
static void multicast(vec3_t origin, multicast_t to) { (void)origin; (void)to; message_count = 0; }
static void unicast(edict_t *ent, qboolean reliable)
{
    int index = ent - g_edicts;
    assert(index > 0 && index <= TEST_CLIENT_CAPACITY);
    if (message_count && message_bytes[0] == svc_configstring)
    {
        assert(reliable && message_count == 2 && message_bytes[1] == CS_CDTRACK);
        assert(!awards_music[index][0]);
        Q_strlcpy(awards_music[index], layout_message, sizeof(awards_music[index]));
    }
    else if (message_count && message_bytes[0] == svc_sound)
    {
        assert(reliable && message_count == ARRLEN(message_bytes));
        assert(message_bytes[1] == SND_ATTENUATION && message_bytes[3] == ATTN_NONE);
        ++purchase_sounds[index];
        purchase_sound_index[index] = message_bytes[2];
    }
    else
        Q_strlcpy(layouts[index], layout_message, sizeof(layouts[index]));
    message_count = 0;
}
static void center_print(edict_t *ent, const char *format, ...)
{
    int index = ent - g_edicts;
    va_list args;
    assert(index > 0 && index <= TEST_CLIENT_CAPACITY);
    ++center_calls[index];
    va_start(args, format);
    vsnprintf(center_text[index], sizeof(center_text[index]), format, args);
    va_end(args);
}
static void print(const char *fmt, ...) { (void)fmt; }
static cvar_t *cvar(const char *name, const char *value, int flags)
{
    static cvar_t defaults[32 + MR_COUNT];
    static int count;

    if (!strcmp(name, "sv_mission_log"))
        return &zero;
    for (int i = 0; i < count; ++i)
        if (!strcmp(defaults[i].name, name))
            return &defaults[i];
    assert(count < ARRLEN(defaults));
    defaults[count] = (cvar_t){.name = (char *)name, .string = (char *)value,
        .flags = flags, .value = strtof(value, NULL)};
    return &defaults[count++];
}
static char last_broadcast[256];
static void broadcast(int priority, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vsnprintf(last_broadcast, sizeof(last_broadcast), fmt, args);
    va_end(args);
}
static void client_print(edict_t *ent, int level, const char *fmt, ...) { (void)fmt; }
static YQ2_ATTR_NORETURN void error(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt); vfprintf(stderr, fmt, args); va_end(args);
    abort();
}
static void reset(void)
{
    int i;
    memset(g_edicts, 0, game.maxentities * sizeof(*g_edicts));
    memset(game.clients, 0, game.maxclients * sizeof(*game.clients));
    memset(&level, 0, sizeof(level));
    QM_ClearMapWeapons();
    music_track[0] = '\0';
    memset(center_calls, 0, sizeof(center_calls));
    memset(center_text, 0, sizeof(center_text));
    memset(layouts, 0, sizeof(layouts));
    memset(awards_music, 0, sizeof(awards_music));
    message_count = 0;
    memset(purchase_sounds, 0, sizeof(purchase_sounds));
    memset(purchase_sound_index, 0, sizeof(purchase_sound_index));
    memset(model_names,0,sizeof(model_names));model_count=0;
    capture_media_rebind=capture_ship_index=media_rebind_calls=0;
    globals.num_edicts = game.maxclients + 1;
    level.time = 10;
    g_edicts[0].inuse = true;
    g_edicts[0].classname = "worldspawn";
    for (i = 1; i <= game.maxclients; i++)
    {
        g_edicts[i].inuse = true;
        g_edicts[i].classname = "player";
        g_edicts[i].health = 100;
        g_edicts[i].max_health = 100;
        g_edicts[i].client = &game.clients[i - 1];
        game.clients[i - 1].pers.connected = true;
        VectorSet(g_edicts[i].s.origin, 0, i * 32, 24);
    }
}
static edict_t *counter(void)
{
    edict_t *self = G_Spawn();
    self->classname = "trigger_counter";
    self->targetname = "arrival";
    self->count = 99;
    self->spawnflags = 1;
    SP_trigger_counter(self);
    return self;
}
static edict_t *extract(int flags)
{
    edict_t *self = G_Spawn();
    self->classname = "trigger_platoon_extract";
    self->model = "*1";
    self->spawnflags = flags;
    self->target = "arrival";
    SP_trigger_platoon_extract(self);
    return self;
}
static void tick(edict_t *self)
{
    level.time += FRAMETIME;
    if (self->think && self->nextthink && self->nextthink <= level.time + .0001f)
    {
        self->nextthink = 0;
        self->think(self);
    }
}
static void test_extraction(void)
{
    edict_t *self, *event;
    reset(); event = counter(); self = extract(4);
    tick(self); platoon_extract_think(self);
    assert(!self->count && event->count == 99 && self->solid == SOLID_NOT);
    self->use(self, NULL, NULL);
    g_edicts[2].s.origin[0] = 200;
    tick(self);
    assert(!self->count && event->count == 99);
    /* Reusing an enabled trigger cannot bypass the squad check. */
    self->use(self, NULL, &g_edicts[1]); tick(self);
    assert(!self->count);
    g_edicts[2].s.origin[0] = 0;
    tick(self);
    assert(self->count == 1 && event->count == 98 && !self->use);
    platoon_extract_think(self); tick(self);
    assert(event->count == 98);

    reset(); event = counter(); self = extract(0);
    g_edicts[2].s.origin[0] = 200;
    g_edicts[2].health = 0;
    tick(self);
    assert(self->count && event->count == 98);

    reset(); event = counter(); self = extract(0);
    g_edicts[2].s.origin[0] = 200;
    g_edicts[2].client->pers.connected = false;
    tick(self);
    assert(self->count);

    reset(); event = counter(); self = extract(0);
    g_edicts[2].s.origin[0] = 200;
    g_edicts[2].client->resp.spectator = true;
    tick(self);
    assert(self->count);

    reset(); event = counter(); self = extract(0);
    g_edicts[1].health = g_edicts[2].health = 0;
    tick(self);
    assert(!self->count && event->count == 99);
    /* A reconnect/respawn can complete without another touch event. */
    g_edicts[1].health = 100; tick(self);
    assert(self->count);

    reset(); event = counter(); self = extract(0);
    g_edicts[1].s.origin[2] = 129;
    tick(self);
    assert(!self->count); /* Standing above the helipad does not count. */
}
static edict_t *corner(char *name, char *target, float x, float y, float z)
{
    edict_t *self = G_Spawn();
    self->classname = "path_corner";
    self->targetname = name;
    self->target = target;
    VectorSet(self->s.origin, x, y, z);
    return self;
}
static edict_t *dropship(int flags)
{
    edict_t *self = G_Spawn();
    self->classname = "misc_platoon_dropship";
    self->target = "takeoff";
    self->spawnflags = flags;
    self->speed = 100;
    SP_misc_platoon_dropship(self);
    assert(self->s.renderfx & RF_PP_FRIENDLY_COLOR);
    assert(!(self->s.renderfx & RF_PP_ENEMY_COLOR));
    return self;
}
static void test_dropship_spawn_contract(void)
{
    for(int hidden=0;hidden<2;++hidden) {
        reset();edict_t *self=G_Spawn();self->classname="misc_platoon_dropship";self->spawnflags=hidden;
        SP_misc_platoon_dropship(self);
        assert(!strcmp(model_names[self->s.modelindex],"models/vehicles/platoon_dropship/body.md2"));
        assert(!strcmp(model_names[self->s.modelindex2],"models/vehicles/platoon_dropship/main_rotor.md2"));
        assert(!strcmp(model_names[self->noise_index],"bosshovr/bhvengn1.wav"));
        assert(self->movetype==MOVETYPE_NONE&&self->solid==SOLID_NOT&&self->speed==240);
        assert((self->s.renderfx&(RF_FRAMELERP|RF_PP_FRIENDLY_COLOR))==(RF_FRAMELERP|RF_PP_FRIENDLY_COLOR));
        assert(!(self->s.renderfx&RF_PP_ENEMY_COLOR)&&!(self->svflags&SVF_MONSTER));
        assert(self->mins[0]==-114&&self->mins[1]==-68&&self->mins[2]==36);
        assert(self->maxs[0]==68&&self->maxs[1]==68&&self->maxs[2]==96);
        assert(!!(self->svflags&SVF_NOCLIENT)==hidden);
        assert(self->s.sound==(hidden?0:self->noise_index));
    }
}
static void test_flight_vector_speed(void)
{
    reset();corner("takeoff",NULL,30,40,30);edict_t *self=dropship(0);
    self->use(self,NULL,&g_edicts[1]);tick(self);
    vec3_t expected={30,40,30};VectorNormalize(expected);VectorScale(expected,10,expected);
    for(int axis=0;axis<3;++axis)assert(fabsf(self->s.origin[axis]-expected[axis])<.001f);
    assert(self->s.angles[YAW] > 13 && self->s.angles[YAW] <= 14);
    assert(self->s.angles[PITCH] == -5);
    for (int step = 0; step < 3; step++) tick(self);
    assert(self->s.angles[YAW] == 53); /* Native vectoyaw truncates degrees. */
    assert(fabsf(self->s.angles[PITCH]+30/sqrtf(3400)*12)<.001f);
    assert(VectorLength(self->velocity)==0&&self->nextthink>level.time);
}
static void test_flight(void)
{
    edict_t *first, *last, *self, *event;
    int i;
    reset(); event = counter();
    first = corner("takeoff", "landing", 0, 0, 30);
    first->wait = .5f; first->pathtarget = "arrival";
    last = corner("landing", NULL, 30, 0, 30);
    last->pathtarget = "arrival";
    self = dropship(1);
    assert(self->solid == SOLID_NOT && !(self->svflags & SVF_MONSTER));
    assert(self->s.modelindex2 && self->svflags & SVF_NOCLIENT && !self->s.sound);
    tick(self); assert(!self->s.origin[2]);
    self->use(self, NULL, &g_edicts[1]);
    assert(!(self->svflags & SVF_NOCLIENT) && self->s.sound);
    tick(self); assert(fabsf(self->s.origin[2] - 10) < .001f);
    self->use(self, NULL, &g_edicts[2]); /* No restarting or swapping activator. */
    assert(self->activator == &g_edicts[1]);
    tick(self); tick(self);
    assert(event->count == 98 && self->movetarget == last);
    for (i = 0; i < 3; i++) tick(self);
    assert(self->s.origin[0] == 0);
    assert(self->s.angles[PITCH] == 0);
    for (i = 0; i < 12; i++) tick(self);
    assert(self->s.origin[0] == 30 && self->s.origin[2] == 30);
    assert(!self->movetarget && !self->nextthink && event->count == 97);
    platoon_dropship_think(self); assert(event->count == 97);
    assert(!self->s.angles[PITCH]);
    self->use(self, NULL, &g_edicts[1]);
    assert(!self->nextthink && self->count == 2); /* No outbound path: one use. */

    reset(); self = dropship(0);
    self->use(self, NULL, &g_edicts[1]);
    assert(!self->count && !self->nextthink); /* Missing route is recoverable. */
    first = corner("takeoff", NULL, 20, 0, 0);
    self->use(self, NULL, &g_edicts[1]);
    G_FreeEdict(first); tick(self); assert(!self->nextthink);
}
static void restore(const char *path)
{
    int i;
    WriteLevel(path); ReadLevel(path);
    for (i = 0; i < game.maxclients; i++) {
        edict_t *player = &g_edicts[i + 1];
        if (Coop_HasSavedBody(player)) {
            player->inuse = true;
            player->svflags &= ~SVF_NOCLIENT;
            gi.linkentity(player);
        }
        game.clients[i].pers.connected = true;
    }
}
static void test_sandbox_extraction(const char *path)
{
    reset();
    coop->value = 1;
    Q_strlcpy(level.mapname, "pp_sandbox_assault", sizeof(level.mapname));
    edict_t *exit = G_Spawn();
    exit->classname = "target_changelevel";
    exit->map = "pp_swing_extraction";
    exit->targetname = "sandbox_manual_extract";
    SP_target_changelevel(exit);
    G_Spawn()->classname = "info_player_intermission";
    edict_t *self = extract(4);
    self->target = exit->targetname;
    int index = self - g_edicts;

    g_edicts[1].s.origin[0] = 200;
    tick(self);
    assert(!level.intermissiontime); /* The manual has not been collected. */
    g_edicts[2].s.origin[0] = 200;
    self->use(self, NULL, &g_edicts[1]);
    restore(path);
    self = &g_edicts[index];
    tick(self);
    assert(!level.intermissiontime);

    g_edicts[2].s.origin[0] = 0;
    tick(self);
    assert(self->count == 1 && !self->think);
    assert(level.intermission_state == INTERMISSION_QUARTERMASTER);
    assert(!strcmp(level.changemap, "pp_swing_extraction"));
    coop->value = 0;
    unlink(path);
}
static void test_dropship_turn(const char *path)
{
    reset();
    edict_t *event = counter();
    edict_t *landing = corner("takeoff", NULL, 10, 6, 0);
    landing->pathtarget = "arrival";
    edict_t *ship = dropship(0);
    int ship_index = ship - g_edicts;
    ship->s.angles[YAW] = 350;

    ship->use(ship, NULL, &g_edicts[1]);
    tick(ship);
    /* Take the short arc through zero while continuing along the route. */
    assert(ship->s.angles[YAW] > 3 && ship->s.angles[YAW] <= 4);
    assert(ship->s.origin[0] > 0 && ship->s.origin[0] < 10);
    tick(ship);
    assert(ship->count == 2 && !ship->movetarget && ship->nextthink);
    assert(ship->s.angles[YAW] > 17 && ship->s.angles[YAW] <= 18);
    assert(ship->s.origin[0] == 10 && ship->s.origin[1] == 6 && event->count == 98);

    restore(path);
    ship = &g_edicts[ship_index];
    tick(ship);
    assert(ship->s.angles[YAW] == 30 && !ship->nextthink);
    assert(ship->s.origin[0] == 10 && ship->s.origin[1] == 6 && event->count == 98);
}
static void test_legacy_dropship_media_restore(const char *path)
{
    for(int state=0;state<=4;++state) {
        reset();edict_t *inbound=corner("takeoff",NULL,30,40,30);
        edict_t *outbound=corner("outbound",NULL,80,20,90);
        edict_t *ship=dropship(state==0);ship->deathtarget="outbound";
        ship->count=state;ship->activator=&g_edicts[2];ship->speed=117;
        ship->timestamp=level.time+.35f;
        if(state==1||state==3) {
            ship->movetarget=state==1?inbound:outbound;
            ship->think=platoon_dropship_think;ship->nextthink=level.time+FRAMETIME;
        }
        VectorSet(ship->s.origin,15,23,42);VectorSet(ship->s.angles,-7,213,3);
        int old_body=gi.modelindex("models/monsters/boss2/tris.md2");
        int old_rotor=gi.modelindex("models/monsters/boss2/propeller.md2");
        ship->s.modelindex=old_body;ship->s.modelindex2=old_rotor;
        edict_t *enemy=G_Spawn();enemy->classname="monster_boss2";enemy->svflags=SVF_MONSTER;
        enemy->s.modelindex=old_body;enemy->s.modelindex2=old_rotor;
        int enemy_index=enemy-g_edicts;
        capture_ship_index=ship-g_edicts;capture_media_rebind=true;
        restore(path);capture_media_rebind=false;
        ship=&g_edicts[capture_ship_index];enemy=&g_edicts[enemy_index];
        assert(media_rebind_calls==2);
        assert(before_media_rebind.s.modelindex==old_body&&before_media_rebind.s.modelindex2==old_rotor);
        assert(!strcmp(model_names[ship->s.modelindex],"models/vehicles/platoon_dropship/body.md2"));
        assert(!strcmp(model_names[ship->s.modelindex2],"models/vehicles/platoon_dropship/main_rotor.md2"));
        edict_t expected;memcpy(&expected,&before_media_rebind,sizeof(expected));
        expected.s.modelindex=ship->s.modelindex;expected.s.modelindex2=ship->s.modelindex2;
        assert(!memcmp(&expected,ship,sizeof(expected))); /* Exactly two integers change. */
        assert(!strcmp(model_names[enemy->s.modelindex],"models/monsters/plastic_boss/body.md2"));
        assert(!strcmp(model_names[enemy->s.modelindex2],"models/monsters/plastic_boss/main_rotor.md2"));
    }
    unlink(path);
}
static void test_outbound_flight_and_camera(const char *path)
{
    edict_t *first, *outbound, *ship, *camera, *scene, *event;
    usercmd_t input;
    int ship_index, scene_index, i;

    reset();
    first = corner("takeoff", NULL, 0, 0, 30);
    outbound = corner("outbound", NULL, 80, 0, 90);
    ship = dropship(1);
    ship->deathtarget = "outbound";
    ship_index = ship - g_edicts;
    ship->use(ship, NULL, &g_edicts[1]);
    ship->use(ship, NULL, &g_edicts[2]); /* Cannot start the return while flying. */
    for (i = 0; i < 3; ++i) tick(ship);
    assert(ship->count == 2 && ship->s.origin[2] == 30);
    assert(ship->s.angles[PITCH] == -5 && ship->nextthink);
    tick(ship);
    assert(ship->s.angles[PITCH] == 0 && !ship->nextthink);

    /* The parked state, outbound route and callbacks survive save/load. */
    restore(path); ship = &g_edicts[ship_index];
    assert(ship->count == 2 && ship->deathtarget && ship->use);
    ship->use(ship, NULL, &g_edicts[1]);
    assert(ship->count == 3 && ship->movetarget == outbound);
    tick(ship);
    restore(path); ship = &g_edicts[ship_index];
    assert(ship->count == 3 && ship->think == platoon_dropship_think);
    for (i = 0; i < 15; ++i) tick(ship);
    assert(ship->count == 4 && !ship->nextthink && ship->s.origin[0] == 80);
    ship->use(ship, NULL, &g_edicts[1]);
    assert(ship->count == 4 && !ship->nextthink); /* Exactly one departure. */

    reset();
    coop->value = 1;
    Q_strlcpy(level.mapname, "pp_sandstorm", sizeof(level.mapname));
    event = counter();
    camera = G_Spawn();
    camera->classname = "info_player_intermission";
    VectorSet(camera->s.origin, 100, 200, 300);
    scene = G_Spawn();
    scene->classname = "target_platoon_intermission";
    scene->map = "*pp_sandstorm";
    scene->target = "arrival";
    scene->count = 12;
    scene->message = "MISSION COMPLETE";
    SP_target_platoon_intermission(scene);
    scene_index = scene - g_edicts;
    restore(path); scene = &g_edicts[scene_index];
    assert(scene->use); /* Savegame function table covers the new callback. */
    game.serverflags = SFL_CROSS_TRIGGER_MASK | 0x400;
    scene->use(scene, &g_edicts[1], &g_edicts[1]);
    assert(level.intermissiontime == 22 && !QM_IsOpen());
    assert(!strcmp(music_track, PP_MISSION_COMPLETE_MUSIC));
    assert(game.serverflags == 0x400);
    assert(event->count == 98);
    assert(center_calls[1] == 1 && center_calls[2] == 1);
    assert(!strcmp(center_text[1], "MISSION COMPLETE") && !strcmp(center_text[2], "MISSION COMPLETE"));
    assert(!strcmp(scene->message, "MISSION COMPLETE"));
    for (i = 1; i <= 2; ++i)
    {
        assert(g_edicts[i].s.origin[0] == 100 && g_edicts[i].s.origin[2] == 300);
        assert(!g_edicts[i].client->showscores && !g_edicts[i].client->showhelp);
        G_SetStats(&g_edicts[i]);
        assert(!(g_edicts[i].client->ps.stats[STAT_LAYOUTS] & 1));
    }
    restore(path);
    assert(level.intermissiontime == 22 && !QM_IsOpen());
    memset(&input, 0, sizeof(input));
    input.buttons = BUTTON_ANY;
    level.time = 21.9f;
    ClientThink(&g_edicts[1], &input);
    assert(!QM_IsOpen());
    level.time = 22.1f;
    ClientThink(&g_edicts[2], &input);
    assert(QM_IsOpen() && !QM_Frame());
    reset();
    camera = G_Spawn();
    camera->classname = "info_player_intermission";
    scene = G_Spawn();
    scene->classname = "target_platoon_intermission";
    scene->map = "*pp_sandstorm";
    SP_target_platoon_intermission(scene);
    scene->use(scene, &g_edicts[1], &g_edicts[1]);
    assert(center_calls[1] == 0 && center_calls[2] == 0);
    coop->value = 0;
    unlink(path);
}
static void shop_input(edict_t *player, short move, short jump, int buttons)
{
    usercmd_t input = {.forwardmove = move, .upmove = jump, .buttons = buttons};
    usercmd_t released = {0};
    ClientThink(player, &input);
    ClientThink(player, &released);
}

static void test_monster_die(edict_t *self, edict_t *inflictor, edict_t *attacker,
                             int damage, vec3_t point)
{
    self->deadflag = DEAD_DEAD;
}

static void test_sprue_pickups(const char *path)
{
    gitem_t *single = FindItem("Sprues");
    gitem_t *pack = FindItem("Sprue Pack");
    edict_t *first = &g_edicts[1], *second = &g_edicts[2];
    const int health[] = {99, 100, 400}, count[] = {2, 5, 15};
    int saved_drop_index = 0;

    reset();
    coop->value = 1;
    InitBodyQue();
    Q_strlcpy(level.mapname, "pp_garden_infiltration", sizeof(level.mapname));

    for (int i = 0; i < ARRLEN(health); i++)
    {
        edict_t *enemy = G_Spawn();
        enemy->svflags = SVF_MONSTER;
        enemy->max_health = health[i];
        enemy->die = test_monster_die;
        enemy->s.origin[2] = 24;
        int first_drop = globals.num_edicts;
        Killed(enemy, first, first, 100, vec3_origin);
        assert(!first->client->quartermaster.progress.sprues);
        assert(globals.num_edicts == first_drop + count[i]);
        Killed(enemy, first, first, 100, vec3_origin);
        assert(globals.num_edicts == first_drop + count[i]);
        enemy->die = NULL;
        for (int j = first_drop; j < globals.num_edicts; j++)
        {
            edict_t *drop = &g_edicts[j];
            assert(drop->item == single && drop->spawnflags & DROPPED_ITEM);
            if (i == 2 && j == first_drop)
            {
                saved_drop_index = j;
                continue;
            }
            drop->touch(drop, second, NULL, NULL);
            assert(!drop->inuse);
        }
    }
    assert(!first->client->quartermaster.progress.sprues);
    assert(second->client->quartermaster.progress.sprues == 21);
    assert(second->client->quartermaster.progress.kills_earned == 21);
    assert(!strcmp(model_names[pickup_sound], "items/sprue_pickup.wav"));

    edict_t *loose = G_Spawn();
    int loose_index = loose - g_edicts;
    loose->classname = "item_sprue";
    loose->count = 99;
    VectorSet(loose->s.origin, 0, 0, 24);
    ED_CallSpawn(loose);
    assert(loose->item == single);
    level.time += 2 * FRAMETIME;
    G_RunEntity(loose);
    loose->groundentity = &g_edicts[0];
    restore(path);
    loose = &g_edicts[loose_index];
    assert(!strcmp(model_names[loose->s.modelindex], "models/items/sprues/single.md2"));
    VectorSet(first->s.origin, 0, 200, 24);
    VectorSet(second->s.origin, 0, 65, 24);
    block_pickup_trace = true;
    level.time += FRAMETIME;
    G_RunEntity(loose);
    assert(loose->s.origin[1] == 0 && loose->movetype == MOVETYPE_TOSS);
    block_pickup_trace = false;
    level.time += FRAMETIME;
    G_RunEntity(loose);
    assert(loose->s.origin[1] > 0 && loose->s.origin[1] < 65);
    for (int i = 0; i < 4 && loose->inuse; i++)
    {
        level.time += FRAMETIME;
        G_RunEntity(loose);
    }
    assert(!loose->inuse && !first->client->quartermaster.progress.sprues);
    assert(second->client->quartermaster.progress.sprues == 22);
    assert(second->client->quartermaster.progress.discoveries_earned == 1);

    edict_t *cache = G_Spawn();
    cache->classname = "item_sprues";
    ED_CallSpawn(cache);
    assert(cache->item == pack && pack == FindItemByClassname("item_sprue_pack"));
    Touch_Item(cache, first, NULL, NULL);
    assert(first->client->quartermaster.progress.sprues == 20);
    assert(second->client->quartermaster.progress.sprues == 42);
    assert(!strcmp(model_names[pickup_sound], "items/sprue_pack.wav"));

    edict_t *saved_drop = &g_edicts[saved_drop_index];
    assert(saved_drop->inuse && saved_drop->item == single);
    assert(saved_drop->timestamp > level.time);
    level.time = saved_drop->timestamp;
    G_RunEntity(saved_drop);
    assert(!saved_drop->inuse);
    coop->value = 0;
}

static void test_quartermaster(const char *path)
{
    edict_t *camera, *exit;
    edict_t *first = &g_edicts[1], *second = &g_edicts[2];
    gitem_t *light = FindItem("Light Bullets");
    gitem_t *sprues = FindItemByClassname("item_sprues");
    edict_t cache = {.item = sprues, .count = 20};

    reset();
    coop->value = 1;
    Q_strlcpy(level.mapname, "pp_garden_infiltration", sizeof(level.mapname));
    edict_t *saved_pickup = G_Spawn();
    int pickup_index = saved_pickup - g_edicts;
    saved_pickup->classname = "item_sprues";
    saved_pickup->item = sprues;
    saved_pickup->count = 37;
    saved_pickup->s.modelindex = gi.modelindex("models/items/armor/shard/tris.md2");
    restore(path);
    saved_pickup = &g_edicts[pickup_index];
    assert(saved_pickup->count == 37);
    assert(!strcmp(model_names[saved_pickup->s.modelindex], "models/items/sprues/tris.md2"));
    G_FreeEdict(saved_pickup);

    assert(Add_Ammo(first, light, 200));
    assert(first->client->pers.inventory[ITEM_INDEX(light)] == 150);
    assert(!Add_Ammo(first, light, 1));
    QM_AwardSprues(20, false);
    assert(sprues->pickup(&cache, second));
    assert(first->client->quartermaster.progress.sprues == 40);
    assert(second->client->quartermaster.progress.sprues == 40);
    QM_AwardSprues(900, false);
    first->health = 62;
    camera = G_Spawn();
    camera->classname = "info_player_intermission";
    exit = G_Spawn();
    exit->map = "pp_sandbox_assault";
    BeginIntermission(exit);
    assert(level.intermissiontime == 10 && QM_IsOpen());
    assert(!strcmp(music_track, PP_MISSION_COMPLETE_MUSIC));
    assert(first->client->ps.pmove.pm_type == PM_FREEZE);
    assert(!QM_Frame());
    assert(strstr(layouts[1], "qmup 00000"));
    assert(strstr(layouts[1], "940 Sprues") && strstr(layouts[1], "20 found"));
    shop_input(first, 0, 0, BUTTON_ATTACK); /* Held fire on entry is ignored. */
    shop_input(first, 0, 0, BUTTON_ATTACK);
    assert(strstr(layouts[1], "qmbuy 0 1 940 840 ") && !strstr(layouts[2], "qmbuy"));
    for (int i = 0; i < 4; ++i)
        shop_input(first, 0, 0, BUTTON_ATTACK);
    assert(purchase_sounds[1] == 4 && !purchase_sounds[2]);
    assert(!strcmp(model_names[purchase_sound_index[1]], "misc/purchase_upgrade.wav"));
    assert(first->health == 162 && first->max_health == 200);
    assert(first->client->quartermaster.progress.tier[QM_HEALTH] == 4);
    assert(first->client->quartermaster.progress.sprues == 90);
    assert(!QM_Frame() && strstr(layouts[1], "qmup 40000"));
    assert(!strstr(layouts[1], "qmbuy"));
    assert(strstr(layouts[1], "Capacity   200"));
    shop_input(first, 0, 200, 0); /* Resupply tab. */
    assert(!QM_Frame() && strstr(layouts[1], "qmres"));
    shop_input(first, 0, 0, BUTTON_ATTACK);
    assert(first->health == 187 && first->client->quartermaster.progress.sprues == 75);
    shop_input(first, 0, 0, BUTTON_ATTACK);
    assert(first->health == 200 && first->client->quartermaster.progress.sprues == 67);
    shop_input(first, 0, 0, BUTTON_ATTACK);
    assert(first->client->quartermaster.progress.sprues == 67);
    QM_Shortcut(first, "ready"); /* Start jumps directly from Health to Ready. */
    QM_Shortcut(first, "ready"); /* Start never unreadies. */
    shop_input(second, 0, 0, BUTTON_ANY); /* Any-key exit must stay disabled. */
    assert(!QM_Frame() && strstr(layouts[2], "Squad ready 1/2"));
    assert(strstr(layouts[1], "67 Sprues") && strstr(layouts[2], "940 Sprues"));
    assert(strstr(layouts[1], "A/RT SELECT")); /* All resupply rows fit in the layout message. */
    shop_input(first, 0, 0, BUTTON_ATTACK); /* Unready while the squad shops. */
    assert(!QM_Frame() && strstr(layouts[2], "Squad ready 0/2"));
    shop_input(first, 0, 0, BUTTON_ATTACK);
    second->client->pers.connected = false;
    assert(QM_Frame()); /* A departed player cannot hold up the squad. */
    second->client->pers.connected = true;
    shop_input(second, -200, 0, 0); /* Vest. */
    shop_input(second, 0, 0, BUTTON_ATTACK);
    assert(QM_ArmorCap(second->client) == 125 && QM_ArmorPoints(second) == 25);
    shop_input(second, -200, 0, 0); /* Bandolier. */
    shop_input(second, 0, 0, BUTTON_ATTACK);
    assert(QM_AmmoCap(second->client, AMMO_LIGHT_BULLETS) == 200);
    shop_input(second, 0, 200, 0);
    shop_input(second, 200, 0, 0);
    shop_input(second, 0, 0, BUTTON_ATTACK);
    assert(QM_Frame()); /* Both co-op players are ready. */

    int bay = ITEM_INDEX(FindItem("Shotgun"));
    game.clients[0].range_progress.earned[bay][2] = 5;
    WriteGame(path, false);
    game.clients[0].range_progress.earned[bay][2] = 0;
    ReadGame(path);
    assert(game.clients[0].range_progress.earned[bay][2] == 5);
    assert(game.clients[1].range_progress.earned[bay][2] == 0);
    assert(game.clients[0].quartermaster.progress.sprues == 67);
    assert(game.clients[0].tips_seen & (1u << PP_TIP_CAMPAIGN_SHOP));
    assert(game.clients[0].pers.health == 200 && game.clients[0].pers.max_health == 200);
    assert(game.clients[1].quartermaster.progress.tier[QM_BANDOLIER] == 1);
    assert(game.clients[1].quartermaster.progress.tier[QM_ARMOR] == 1);
    unlink(path);

    reset();
    coop->value = 0;
    Q_strlcpy(level.mapname, "PP_SANDSTORM_BRIEFING", sizeof(level.mapname));
    exit = G_Spawn();
    exit->map = "pp_garden_infiltration";
    BeginIntermission(exit);
    assert(level.intermission_state == INTERMISSION_EXIT && !music_track[0]);

    reset();
    Q_strlcpy(level.mapname, "pp_sandbreak", sizeof(level.mapname));
    exit = G_Spawn();
    exit->map = "pp_sandbreak_end";
    BeginIntermission(exit);
    assert(level.intermission_state == INTERMISSION_EXIT && !music_track[0]);
}
static void test_savegame(const char *path)
{
    edict_t *self, *first, *last;
    int i, index, event_index;
    reset(); event_index = counter() - g_edicts; self = extract(4);
    index = self - g_edicts;
    restore(path); self = &g_edicts[index];
    assert(self->use && !self->think && self->solid == SOLID_NOT);
    self->use(self, NULL, &g_edicts[1]);
    g_edicts[2].s.origin[0] = 200;
    restore(path); self = &g_edicts[index];
    assert(self->think == platoon_extract_think);
    tick(self); assert(!self->count);
    g_edicts[2].s.origin[0] = 0;
    tick(self); assert(self->count && g_edicts[event_index].count == 98);
    restore(path); self = &g_edicts[index];
    assert(self->count && !self->use && !self->think);

    reset(); event_index = counter() - g_edicts;
    first = corner("takeoff", "landing", 0, 0, 30);
    first->wait = .5f; first->pathtarget = "arrival";
    last = corner("landing", NULL, 50, 0, 30);
    last->pathtarget = "arrival";
    self = dropship(1); index = self - g_edicts;
    restore(path); self = &g_edicts[index];
    assert(self->use && !self->count && self->svflags & SVF_NOCLIENT);
    self->use(self, NULL, &g_edicts[1]); tick(self);
    restore(path); self = &g_edicts[index];
    assert(self->think == platoon_dropship_think && self->movetarget == first);
    assert(self->activator == &g_edicts[1]);
    tick(self); tick(self); restore(path); self = &g_edicts[index];
    assert(self->movetarget == last && g_edicts[event_index].count == 98);
    for (i = 0; i < 20; i++) tick(self);
    assert(g_edicts[event_index].count == 97 && !self->nextthink);
    restore(path); assert(!g_edicts[index].nextthink);
    unlink(path);
}
static void test_quartermaster_weapons(const char *path)
{
    edict_t *first = &g_edicts[1], *second = &g_edicts[2];
    gitem_t *shotgun = FindItem("Shotgun"), *smg = FindItem("SMG");
    gitem_t *rockets = FindItem("Rocket Launcher"), *light = FindItem("Light Bullets");
    int smg_index = ITEM_INDEX(smg), shotgun_index = ITEM_INDEX(shotgun);
    int light_index = ITEM_INDEX(light);

    reset();
    coop->value = 1;
    Q_strlcpy(level.mapname, "pp_quartermaster_test", sizeof(level.mapname));
    QM_RecordMapWeapon(shotgun);
    QM_RecordMapWeapon(shotgun);
    QM_RecordMapWeapon(smg);
    QM_RecordMapWeapon(rockets);
    QM_RecordMapWeapon(light);
    first->client->pers.inventory[shotgun_index] = 1;
    first->client->pers.inventory[ITEM_INDEX(rockets)] = 1;
    second->client->pers.inventory[ITEM_INDEX(rockets)] = 1;
    first->client->pers.inventory[light_index] = 145;
    first->client->quartermaster.progress.sprues = 174;
    second->client->quartermaster.progress.sprues = 350;
    G_Spawn()->classname = "info_player_intermission";
    edict_t *exit = G_Spawn();
    exit->map = "pp_garden_infiltration";
    BeginIntermission(exit);

    for (int i = 1; i <= 2; i++)
    {
        shop_input(&g_edicts[i], 0, 0, 0);
        shop_input(&g_edicts[i], 0, 200, 0);
        shop_input(&g_edicts[i], 0, 200, 0);
    }
    assert(!QM_Frame());
    assert(strstr(layouts[1], "qmweap weapon_smg") && strstr(layouts[1], "Includes 5 Light Bullets"));
    assert(!strstr(layouts[1], "Shotgun") && !strstr(layouts[1], "Rocket Launcher"));
    assert(!strstr(layouts[1], "Rifle"));
    assert(strstr(layouts[2], "qmweap weapon_shotgun"));

    shop_input(first, 0, 0, BUTTON_ATTACK);
    assert(first->client->quartermaster.progress.sprues == 174);
    assert(first->client->pers.inventory[smg_index] == 0);
    assert(!purchase_sounds[1] && !purchase_sounds[2]);
    first->client->quartermaster.progress.sprues = 175;
    shop_input(first, 0, 0, BUTTON_ATTACK);
    assert(first->client->quartermaster.progress.sprues == 0);
    assert(first->client->pers.inventory[smg_index] == 1);
    assert(first->client->pers.inventory[light_index] == 150);
    assert(purchase_sounds[1] == 1 && !purchase_sounds[2]);
    assert(!strcmp(model_names[purchase_sound_index[1]], "misc/w_pkup.wav"));
    assert(!QM_Frame() && strstr(layouts[1], "No missed weapons this mission"));
    assert(strstr(layouts[2], "SMG") && !second->client->pers.inventory[smg_index]);

    shop_input(second, 0, 0, BUTTON_ATTACK);
    assert(!QM_Frame() && strstr(layouts[2], "qmweap weapon_smg"));
    assert(second->client->pers.inventory[shotgun_index] == 1);
    shop_input(first, 0, 0, BUTTON_ATTACK);
    assert(!QM_Frame() && strstr(layouts[2], "Squad ready 1/2"));
    shop_input(second, 0, 0, BUTTON_ATTACK);
    assert(second->client->quartermaster.progress.sprues == 0);
    assert(second->client->pers.inventory[smg_index] == 1);
    shop_input(second, 0, 0, BUTTON_ATTACK);
    assert(QM_Frame());

    WriteGame(path, false);
    ReadGame(path);
    assert(game.clients[0].pers.inventory[smg_index] == 1);
    assert(game.clients[1].pers.inventory[shotgun_index] == 1);
    unlink(path);
}

static void test_quartermaster_resupply(void)
{
    edict_t *first = &g_edicts[1], *second = &g_edicts[2];
    gitem_t *mortar = FindItem("Mortar Rounds");
    const char *classes[] = {"weapon_blaster", "weapon_machinegun", "weapon_shotgun",
        "weapon_railgun", "weapon_grenadelauncher", "weapon_rocketlauncher",
        "weapon_hyperblaster", "weapon_bfg"};

    reset();
    coop->value = 1;
    Q_strlcpy(level.mapname, "pp_quartermaster_test", sizeof(level.mapname));
    first->client->pers.inventory[ITEM_INDEX(FindItemByClassname("weapon_blaster"))] = 1;
    first->client->pers.inventory[ITEM_INDEX(FindItem("Rockets"))] = 5;
    for (int i = 0; i < ARRLEN(classes); i++)
    {
        second->client->pers.inventory[ITEM_INDEX(FindItemByClassname(classes[i]))] = 1;
    }
    second->client->quartermaster.progress.sprues = 300;
    G_Spawn()->classname = "info_player_intermission";
    edict_t *exit = G_Spawn();
    exit->map = "pp_garden_infiltration";
    BeginIntermission(exit);

    QM_Shortcut(first, "prev");
    QM_Shortcut(second, "2");
    assert(!QM_Frame() && strstr(layouts[1], "qmcapults") && strstr(layouts[2], "qmres"));
    QM_Shortcut(first, "next");
    QM_Shortcut(first, "2");
    QM_Shortcut(first, "down");
    QM_Shortcut(first, "down");
    assert(!QM_Frame() && strstr(layouts[1], "qmsupply light"));
    assert(strstr(layouts[1], "Grenades") && !strstr(layouts[1], "Rockets"));
    assert(!strstr(layouts[1], "Mortar Rounds") && !strstr(layouts[1], "Shells"));
    assert(strstr(layouts[2], "Mortar Rounds") && strstr(layouts[2], "A/RT SELECT"));
    QM_Shortcut(second, "up"); /* Ready. */
    QM_Shortcut(second, "up"); /* Mortar is the last supply. */
    assert(!QM_Frame() && strstr(layouts[2], "qmsupply mortar"));
    assert(strstr(layouts[2], " 300"));
    QM_Shortcut(second, "select");
    assert(second->client->quartermaster.progress.sprues == 0);
    assert(second->client->pers.inventory[ITEM_INDEX(mortar)] == mortar->quantity);
    assert(!purchase_sounds[1] && purchase_sounds[2] == 1);
    assert(!strcmp(model_names[purchase_sound_index[2]], "misc/am_pkup.wav"));
    QM_Shortcut(second, "select"); /* Insufficient Sprues for another bundle. */
    assert(purchase_sounds[2] == 1);
    QM_Shortcut(second, "down");
    QM_Shortcut(second, "select");
    assert(second->client->quartermaster.ready && !QM_Frame());
    QM_Shortcut(second, "select");
    assert(!second->client->quartermaster.ready);
}

static void test_solo_purchase_sounds(void)
{
    edict_t *player = &g_edicts[1];
    gitem_t *pistol = FindItemByClassname("weapon_blaster");

    reset();
    coop->value = 0;
    g_edicts[2].client->pers.connected = false;
    Q_strlcpy(level.mapname, "pp_quartermaster_test", sizeof(level.mapname));
    player->client->pers.inventory[ITEM_INDEX(pistol)] = 1;
    player->client->quartermaster.progress.sprues = 400;
    QM_RecordMapWeapon(FindItem("Shotgun"));
    G_Spawn()->classname = "info_player_intermission";
    edict_t *exit = G_Spawn();
    exit->map = "pp_garden_infiltration";
    BeginIntermission(exit);

    QM_Shortcut(player, "select");
    assert(!strcmp(model_names[purchase_sound_index[1]], "misc/purchase_upgrade.wav"));
    QM_Shortcut(player, "3");
    QM_Shortcut(player, "select");
    assert(!strcmp(model_names[purchase_sound_index[1]], "misc/w_pkup.wav"));
    QM_Shortcut(player, "2");
    QM_Shortcut(player, "down");
    QM_Shortcut(player, "down");
    QM_Shortcut(player, "select");
    assert(!strcmp(model_names[purchase_sound_index[1]], "misc/am_pkup.wav"));
    assert(purchase_sounds[1] == 3 && !purchase_sounds[2]);
}

static void test_deathmatch_rewards(void)
{
    static cvar_t multiplayer = {.value = 1};
    edict_t *first = &g_edicts[1], *second = &g_edicts[2];

    reset();
    deathmatch = &multiplayer;
    coop->value = 0;
    dmflags = &zero;
    gi.bprintf = broadcast;
    gi.WriteShort = write_byte;
    gi.multicast = multicast;
    InitClientPersistant(first->client);
    InitClientPersistant(second->client);
    Q_strlcpy(first->client->pers.netname, "Green", sizeof(first->client->pers.netname));
    Q_strlcpy(second->client->pers.netname, "Tan", sizeof(second->client->pers.netname));

    for (int i = 0; i < 3; i++)
    {
        meansOfDeath = MOD_BLASTER;
        second->health = 0;
        player_die(second, first, first, 10, vec3_origin);
        player_die(second, first, first, 10, vec3_origin); /* Corpse damage. */
        second->deadflag = DEAD_NO;
        second->health = 100;
    }
    assert(first->client->resp.score == 3);
    assert(first->client->quartermaster.progress.sprues == 5 + 6 + 7);
    assert(second->client->deathmatch_round.stats[DM_DEATHS] == 3);

    meansOfDeath = MOD_SUICIDE;
    first->health = 0;
    player_die(first, first, first, 10, vec3_origin);
    first->deadflag = DEAD_NO;
    first->health = 100;
    meansOfDeath = MOD_BLASTER;
    player_die(second, first, first, 10, vec3_origin);
    assert(first->client->quartermaster.progress.sprues == 5 + 6 + 7 + 5);
    assert(first->client->deathmatch_round.stats[DM_STREAK] == 3);
    second->deadflag = DEAD_NO;
    second->health = 100;

    edict_t *pack = G_Spawn();
    pack->classname = "item_sprue_pack";
    ED_CallSpawn(pack);
    Touch_Item(pack, first, NULL, NULL);
    assert(first->client->quartermaster.progress.sprues == 43);
    assert(!second->client->quartermaster.progress.sprues);
    assert(pack->solid == SOLID_NOT && pack->nextthink == level.time + 60);
    pack->think(pack);
    assert(pack->solid == SOLID_TRIGGER);

    edict_t *ammo = G_Spawn();
    ammo->classname = "ammo_shells";
    ED_CallSpawn(ammo);
    int shells = ITEM_INDEX(ammo->item);
    first->client->pers.inventory[shells] = QM_AmmoCap(first->client, AMMO_SHELLS) - 1;
    Touch_Item(ammo, first, NULL, NULL);
    assert(first->client->deathmatch_round.stats[DM_AMMO] == 1);

    edict_t *health = G_Spawn();
    health->classname = "item_health_large";
    ED_CallSpawn(health);
    second->health = 99;
    Touch_Item(health, second, NULL, NULL);
    assert(second->client->deathmatch_round.stats[DM_HEALTH] == 1);

    DM_RecordPickup(second, DM_AMMO, 1); /* Ties pay both players. */
    G_Spawn()->classname = "info_player_intermission";
    edict_t *exit = G_Spawn();
    exit->map = "pp_switchyard";
    BeginIntermission(exit);
    BeginIntermission(exit);
    assert(level.intermission_state == INTERMISSION_DM_AWARDS);
    assert(!strcmp(music_track, PP_DM_MUSIC_PREFIX PP_MISSION_COMPLETE_MUSIC));
    assert(first->client->quartermaster.progress.sprues == 43 + 50 + 25 + 25 + 25);
    assert(second->client->quartermaster.progress.sprues == 25 + 25 + 25);
    assert(strstr(layouts[1], "MATCH AWARDS") && strstr(layouts[1], "2-way tie"));
    assert(!strncmp(layouts[1], "dmawards 43 168 ", strlen("dmawards 43 168 ")));
    assert(strstr(layouts[2], "Most Healthy") && strstr(layouts[2], "+75 awards"));
    assert(strstr(layouts[1], DM_WINNER_LAYOUT "1 3 \"Green\" \"\" 0 -1\n"));
    assert(strstr(layouts[2], DM_WINNER_LAYOUT "1 3 \"Green\" \"\" 0 -1\n"));

    game_import_t imports = gi;
    game_export_t *api = GetGameAPI(&imports);
    level.framenum = (int)((level.intermissiontime + DM_AWARDS_DURATION) / FRAMETIME);
    api->RunFrame();
    assert(level.intermission_state == INTERMISSION_QUARTERMASTER);
    assert(first->client->ps.stats[STAT_DM_INTERMISSION] >= DM_AWARDS_DURATION * 10);
    assert(!QM_Frame() && strstr(layouts[1], "qmdm"));
    QM_Shortcut(first, "3");
    QM_Shortcut(first, "select");
    assert(first->client->quartermaster.progress.sprues == 118);
    assert(first->client->quartermaster.progress.tier[QM_HEALTH] == 1);
    assert(purchase_sounds[1] == 1 && !purchase_sounds[2]);
    assert(!strcmp(model_names[purchase_sound_index[1]], "misc/purchase_upgrade.wav"));
    assert(strstr(layouts[1], "qmbuy 0 1 168 118 ") && !strstr(layouts[2], "qmbuy"));
    assert(!second->client->quartermaster.progress.tier[QM_HEALTH]);
    shop_input(second, 0, 0, 0);
    second->client->resp.spectator = true;
    shop_input(second, 200, 0, 0);
    shop_input(second, 0, 0, BUTTON_ATTACK);
    assert(!second->client->quartermaster.ready);
    second->client->resp.spectator = false;
    level.time += DM_SHOP_DURATION;
    assert(QM_Frame());

    level.intermissiontime = 0;
    level.intermission_state = INTERMISSION_WAITING;
    G_Spawn()->classname = "info_player_deathmatch";
    InitClientResp(first->client);
    gi.trace = clear_spawn_trace;
    PutClientInServer(first);
    gi.trace = pickup_trace;
    assert(first->health == 105 && first->max_health == 105);
    assert(first->client->quartermaster.progress.sprues == 118);
    assert(!first->client->deathmatch_round.stats[DM_FRAGS]);
    ClientDisconnect(first);
    assert(!first->client->quartermaster.progress.sprues);
    assert(!first->client->quartermaster.progress.tier[QM_HEALTH]);

    reset();
    first->client->resp.score = second->client->resp.score = 7;
    Q_strlcpy(first->client->pers.netname, "Green", sizeof(first->client->pers.netname));
    Q_strlcpy(second->client->pers.netname, "Tan", sizeof(second->client->pers.netname));
    DM_AwardMatchSprues();
    DM_SendAwards(first);
    assert(strstr(layout_message, DM_WINNER_LAYOUT "2 7 \"Green\" \"Tan\" 0 1\n"));

    second->client->resp.score = 8;
    DM_AwardMatchSprues();
    DM_SendAwards(first);
    assert(strstr(layout_message, DM_WINNER_LAYOUT "1 8 \"Tan\" \"\" 1 -1\n"));
    deathmatch = &zero;
}

static int nearby_sprues(vec3_t mins, vec3_t maxs, edict_t **list, int maxcount, int type)
{
    edict_t *drop = NULL;
    int count = 0;
    assert(type == AREA_TRIGGERS);
    while ((drop = G_Find(drop, FOFS(classname), "item_sprue")) && count < maxcount)
        list[count++] = drop;
    return count;
}

static void test_deathmatch_upgrades(void)
{
    static cvar_t enabled = {.value = 1};
    static const int prices[] = {0, 50, 100, 250, 500, 1000};
    static const int defense[] = {0, 5, 15, 30, 50, 75};
    static const int pickups[] = {0, 10, 25, 45, 70, 100};
    static const int training[] = {0, 5, 15, 30, 50, 75};
    static const int lucky[] = {0, 10, 25, 50, 100, 200};
    static const struct { const char *name; int cap[6]; } ammo[] = {
        {"Light Bullets", {150, 165, 188, 225, 300, 375}},
        {"Heavy Bullets", {200, 220, 250, 300, 400, 500}},
        {"Shells", {50, 55, 63, 75, 100, 125}},
        {"Sniper Rounds", {15, 17, 19, 23, 30, 38}},
        {"GL Ammo", {30, 33, 38, 45, 60, 75}},
        {"Grenades", {4, 5, 6, 8, 10, 14}},
        {"Proximity Mines", {4, 5, 6, 8, 10, 14}},
        {"Rockets", {30, 33, 38, 45, 60, 75}},
        {"Napalm", {100, 110, 125, 150, 200, 250}},
        {"Mortar Rounds", {6, 7, 8, 9, 12, 15}}
    };
    _Static_assert(ARRLEN(ammo) == AMMO_TYPE_COUNT, "Check every ammo type");
    edict_t *player = &g_edicts[1];
    gclient_t *client = &game.clients[0];
    quartermaster_progress_t *wallet = &client->quartermaster.progress;
    deathmatch_round_t *round = &client->deathmatch_round;
    reset();
    deathmatch = &enabled;
    coop = dmflags = sv_team_deathmatch = &zero;
    InitClientPersistant(client);
    level.intermission_state = INTERMISSION_QUARTERMASTER;
    level.intermissiontime = level.time;
    wallet->sprues = 9500;
    for (int tier = 0; tier <= 5; tier++)
    {
        InitClientResp(client);
        QM_Enter(player);
        QM_Shortcut(player, "3");
        for (int track = 0; tier && track < QM_UPGRADE_COUNT; ++track)
        {
            int before = wallet->sprues;
            QM_Shortcut(player, "select");
            assert(wallet->tier[track] == tier && wallet->sprues == before - prices[tier]);
            assert(strstr(layouts[1], "Field Training") && strstr(layouts[1], "Lucky Soldier"));
            if (track == QM_BANDOLIER)
            {
                assert(strstr(layouts[1], va("Ammo pickups   +%d%%", pickups[tier])));
                if (tier == 4)
                {
                    assert(strstr(layouts[1], "+70% -> +100%"));
                    assert(strstr(layouts[1], "Ammo cap +150%  Grenades/mines 14"));
                }
            }
            if (track + 1 < QM_UPGRADE_COUNT)
                QM_Shortcut(player, "down");
        }
        client->pers.health = client->pers.max_health = 100;
        QM_ApplyDeathmatchUpgrades(player);
        assert(player->health == 100 + defense[tier] && player->max_health == player->health);
        assert(QM_ArmorPoints(player) == defense[tier] && QM_DeathmatchArmorBonus(client) == defense[tier]);
        byte remainder = 0;
        assert(QM_ApplyBonus(client, QM_BANDOLIER, 100, &remainder) == 100 + pickups[tier]);
        assert(QM_ApplyBonus(client, QM_FIELD_TRAINING, 100, &remainder) == 100 + training[tier]);
        assert(QM_ApplyBonus(client, QM_LUCKY_SOLDIER, 100, &remainder) == 100 + lucky[tier]);
        for (int i = 0; i < ARRLEN(ammo); ++i)
        {
            gitem_t *item = FindItem(ammo[i].name);
            assert(item && Ammo_Cap(client, item) == ammo[i].cap[tier]);
        }
    }
    assert(!wallet->sprues && strstr(layouts[1], "qmup 55555") && strstr(layouts[1], "qmbuy 4 5 1000 0"));
    QM_Shortcut(player, "select");
    assert(!strcmp(client->quartermaster.feedback, "Already at Tier V"));
    level.intermissiontime = 0;
    level.intermission_state = INTERMISSION_WAITING;
    edict_t *pickup = G_Spawn();
    for (int i = 0; i < ARRLEN(ammo); ++i)
    {
        gitem_t *item = FindItem(ammo[i].name);
        int *stock = &client->pers.inventory[ITEM_INDEX(item)];
        *stock = 0;
        assert(Pickup_AddAmmo(pickup, player, item, 5) && *stock == 10);
        assert(Pickup_AddAmmo(pickup, player, item, 1000) && *stock == Ammo_Cap(client, item));
        assert(!Pickup_AddAmmo(pickup, player, item, 1));
    }

    /* A 10% bonus adds one grenade on the tenth single pickup, even
     * when a different ammo type or a dropped item is collected between them. */
    wallet->tier[QM_BANDOLIER] = 1;
    gitem_t *grenades = FindItem("Grenades"), *mines = FindItem("Proximity Mines");
    int *stock = &client->pers.inventory[ITEM_INDEX(grenades)];
    *stock = client->pers.inventory[ITEM_INDEX(mines)] = 0;
    for (int i = 0; i < 5; ++i)
        assert(Pickup_AddAmmo(pickup, player, grenades, 1) && *stock == i + 1);
    assert(!Pickup_AddAmmo(pickup, player, grenades, 1));
    assert(Pickup_AddAmmo(pickup, player, mines, 1) && client->pers.inventory[ITEM_INDEX(mines)] == 1);
    *stock = 0;
    assert(Pickup_AddAmmo(pickup, player, grenades, 4) && *stock == 4);
    *stock = 0;
    pickup->spawnflags = DROPPED_ITEM;
    assert(Pickup_AddAmmo(pickup, player, grenades, 1) && *stock == 1);
    pickup->spawnflags = 0;
    assert(Pickup_AddAmmo(pickup, player, grenades, 1) && *stock == 3);

    wallet->tier[QM_FIELD_TRAINING] = wallet->tier[QM_LUCKY_SOLDIER] = 1;
    client->loadout.ultimate = ULT_MEDIC;
    /* Ten seconds earns 5% plus the tier I bonus on both sources. */
    for (int i = 0; i < 100; i++)
        DM_LoadoutFrame(player);
    assert(round->ultimate_charge == 63);
    DM_RewardFrag(player, &g_edicts[2]);
    assert(round->ultimate_charge == 63 + 126 && wallet->sprues == 5);
    for (int i = 0; i < 5; i++)
        QM_CreditSprues(player, 1, true);
    assert(wallet->sprues == 11);
    wallet->tier[QM_LUCKY_SOLDIER] = 5;
    edict_t *pack = G_Spawn();
    pack->classname = "item_sprue_pack";
    ED_CallSpawn(pack);
    Touch_Item(pack, player, NULL, NULL);
    assert(wallet->sprues == 71 && round->stats[DM_SPRUES_FOUND] == 20);
    DM_AwardMatchSprues();
    DM_SendAwards(player);
    assert(wallet->sprues == 71 + 150 + 75 + 75 + 75);
    assert(strstr(layout_message, "Most Frags  +150") && strstr(layout_message, "+375 awards"));
    deathmatch = &zero;
    puts("Multiplayer upgrade prices, all Bandolier caps, fractional bonuses and awards passed");
}

typedef struct {
    const char *name;
    int id, cost;
} unlock_price_t;

static const unlock_price_t perk_prices[] = {
    {"Item Magnet", PERK_ITEM_MAGNET, 50},
    {"Parachute", PERK_PARACHUTE, 75},
    {"Salvage", PERK_SALVAGE, 125},
    {"Sticky Boots", PERK_STICKY_BOOTS, 150},
    {"Strapped", PERK_STRAPPED, 175},
    {"Sprue Spree", PERK_SPRUE_SPREE, 200},
    {"Grappling Hook", PERK_GRAPPLING_HOOK, 250},
    {"Crackshot", PERK_CRACKSHOT, 300},
    {"Grenadier", PERK_GRENADIER, 400},
    {"Dual Pistols", PERK_DUAL_PISTOLS, 500}
};

static const unlock_price_t ultimate_prices[] = {
    {"Resupply", ULT_RESUPPLY, 25},
    {"Shockwave", ULT_SHOCKWAVE, 50},
    {"Medic", ULT_MEDIC, 150},
    {"Mounted", ULT_MOUNTED, 200},
    {"Hard Shell", ULT_HARD_SHELL, 200},
    {"Ultraspeed", ULT_ULTRASPEED, 300},
    {"Power Surge", ULT_POWER_SURGE, 500},
    {"Battle Tank", ULT_BATTLE_TANK, 600},
    {"Air Support", ULT_AIR_SUPPORT, 750},
    {"Helicopter", ULT_HELICOPTER, 1000}
};

static void test_unlock_prices(qboolean perks)
{
    static cvar_t enabled = {.value = 1};
    edict_t *player = &g_edicts[1];
    quartermaster_t *shop = &game.clients[0].quartermaster;
    dm_loadout_t *kit = &game.clients[0].loadout;
    reset();
    deathmatch = &enabled;
    level.intermission_state = INTERMISSION_QUARTERMASTER;
    level.intermissiontime = level.time;
    QM_Enter(player);
    const unlock_price_t *prices = perks ? perk_prices : ultimate_prices;
    const unsigned *owned = perks ? &kit->owned_perks : &kit->owned_ultimates;
    int rows = perks ? ARRLEN(perk_prices) : ARRLEN(ultimate_prices);
    assert(rows == (perks ? PERK_COUNT : ULT_COUNT - 1));
    if (!perks)
        QM_Shortcut(player, "2");
    for (int row = 0; row < rows; ++row)
    {
        int cost = prices[row].cost;
        unsigned bit = 1u << prices[row].id;
        shop->progress.sprues = cost - 1;
        assert(!QM_Frame());
        char line[48];
        snprintf(line, sizeof(line), "> %-16s %8s %4d *", prices[row].name, "", cost);
        assert(strstr(layouts[1], line) && strstr(layouts[1], "qmdm "));
        if (perks && prices[row].id == PERK_GRENADIER)
            assert(strstr(layouts[1], "Spawn with 2 grenades."));
        if (!perks && prices[row].id == ULT_SHOCKWAVE)
            assert(strstr(layouts[1], "200 damage up close"));
        QM_Shortcut(player, "select");
        assert(!kit->perks && !kit->ultimate && !(*owned & bit) && shop->progress.sprues == cost - 1);
        shop->progress.sprues++;
        QM_Shortcut(player, "select");
        assert((*owned & bit) && !shop->progress.sprues);
        assert(perks ? kit->perks == bit : kit->ultimate == prices[row].id);
        QM_Shortcut(player, "select");
        QM_Shortcut(player, "down");
    }
    assert(*owned == (perks ? (1u << PERK_COUNT) - 1 : (1u << ULT_COUNT) - 2));
    deathmatch = &zero;
    printf("Quartermaster %s order, displayed prices and purchase thresholds passed\n", perks ? "perk" : "ultimate");
}

static void test_deathmatch_loadout(void)
{
    static cvar_t enabled = {.value = 1}, team_flags = {.value = DF_SKINTEAMS};
    edict_t *player = &g_edicts[1], *other = &g_edicts[2];
    gclient_t *client = &game.clients[0];
    quartermaster_t *shop = &client->quartermaster;
    dm_loadout_t *kit = &client->loadout;
    int *stock = client->pers.inventory;

    reset();
    deathmatch = &enabled;
    coop = dmflags = aimfix = g_swap_speed = &zero;
    /* Reserve the body slots that G_FreeEdict deliberately leaves alone. */
    InitBodyQue();
    InitClientPersistant(client);
    level.intermission_state = INTERMISSION_QUARTERMASTER;
    level.intermissiontime = level.time;
    QM_Enter(player);
    assert(shop->page == QM_PAGE_PERKS);
    QM_Shortcut(player, "prev");
    assert(shop->page == QM_PAGE_UPGRADES);
    QM_Shortcut(player, "next");
    assert(shop->page == QM_PAGE_PERKS);
    assert(!QM_Frame());
    assert(strstr(layouts[1], "quartermaster qmperks") && strstr(layouts[1], "qmdm "));
    assert(strstr(layouts[1], "Crackshot") && strstr(layouts[1], "Perks 0/2"));
    QM_Shortcut(player, "select");
    assert(!kit->perks && !kit->owned_perks);
    shop->progress.sprues = 425; /* Magnet, Spree, Resupply and Medic. */
    QM_Shortcut(player, "select");
    for (int row = 0; row < 5; ++row)
        QM_Shortcut(player, "down");
    QM_Shortcut(player, "select");
    assert(shop->progress.sprues == 175 && purchase_sounds[1] == 2);
    QM_Shortcut(player, "down");
    QM_Shortcut(player, "select");
    assert(kit->perks == 3 && kit->owned_perks == 3 && shop->progress.sprues == 175);
    QM_Shortcut(player, "1");
    QM_Shortcut(player, "select");
    assert(kit->perks == 2 && kit->owned_perks == 3);
    QM_Shortcut(player, "select");
    assert(kit->perks == 3 && shop->progress.sprues == 175);
    QM_Shortcut(player, "2");
    assert(shop->page == QM_PAGE_ULTIMATES && !QM_Frame());
    assert(strstr(layouts[1], "qmults") && strstr(layouts[1], "Helicopter") &&
        strstr(layouts[1], "1000") && strstr(layouts[1], "qmdm "));
    QM_Shortcut(player, "select");
    for (int row = 0; row < 2; ++row)
        QM_Shortcut(player, "down");
    QM_Shortcut(player, "select");
    assert(kit->ultimate == ULT_MEDIC && !shop->progress.sprues);
    QM_Shortcut(player, "select");
    assert(!kit->ultimate);
    QM_Shortcut(player, "select");
    assert(kit->ultimate == ULT_MEDIC && !shop->progress.sprues);
    assert(!other->client->loadout.perks && !other->client->loadout.ultimate);

    level.intermissiontime = 0;
    level.intermission_state = INTERMISSION_WAITING;
    G_Spawn()->classname = "info_player_deathmatch";
    gi.trace = clear_spawn_trace;
    InitClientResp(client);
    PutClientInServer(player);
    assert(kit->perks == 3 && kit->ultimate == ULT_MEDIC);
    DM_RewardFrag(player, other);
    assert(shop->progress.sprues == 5);
    edict_t *drops[4];
    assert(nearby_sprues(NULL, NULL, drops, 4, AREA_TRIGGERS) == 3);
    assert(drops[0]->think == G_FreeEdict);
    gi.BoxEdicts = nearby_sprues;
    gi.trace = pickup_trace;
    block_pickup_trace = true;
    DM_LoadoutFrame(player);
    assert(shop->progress.sprues == 5);
    block_pickup_trace = false;
    DM_LoadoutFrame(player);
    assert(shop->progress.sprues == 8);
    assert(client->deathmatch_round.stats[DM_SPRUES_FOUND] == 3);
    gi.BoxEdicts = no_triggers;
    DM_LoadoutStats(player);
    assert(client->ps.stats[STAT_DM_CHARGE] == 10 && client->ps.stats[STAT_DM_PERKS] == 3);
    DM_UseUltimate(player);
    assert(!DM_UltimateActive(player, ULT_MEDIC));
    DM_RecordDeath(player);
    gi.trace = clear_spawn_trace;
    PutClientInServer(player);
    DM_LoadoutStats(player);
    assert(client->ps.stats[STAT_DM_CHARGE] == 10);
    int confirmations = purchase_sounds[1];
    /* One frag plus 180 seconds of passive charge, including the two
     * pickup frames before respawn. */
    for (int i = 2; i < 1800; i++)
    {
        assert(!DM_UltimateReady(player));
        level.framenum++;
        DM_LoadoutFrame(player);
    }
    DM_LoadoutStats(player);
    assert(client->ps.stats[STAT_DM_CHARGE] == 100 && purchase_sounds[1] == confirmations + 1);
    assert(!strcmp(model_names[purchase_sound_index[1]], DM_ULT_READY_SOUND));
    assert(!purchase_sounds[2]);
    DM_UseUltimate(player);
    DM_LoadoutStats(player);
    assert(client->ps.stats[STAT_DM_CHARGE] == -30 && DM_UltimateActive(player, ULT_MEDIC));
    player->health = other->health = 70;
    level.framenum++;
    DM_LoadoutFrame(player);
    assert(player->health == 75 && other->health == 70); /* Free for all */
    dmflags = &team_flags;
    sv_team_deathmatch = &enabled;
    Info_SetValueForKey(client->pers.userinfo, "skin", "soldier/green");
    Info_SetValueForKey(other->client->pers.userinfo, "skin", "soldier/green");
    level.framenum += 10;
    DM_LoadoutFrame(player);
    assert(player->health == 80 && other->health == 75);
    Info_SetValueForKey(other->client->pers.userinfo, "skin", "soldier/red");
    level.framenum += 10;
    DM_LoadoutFrame(player);
    assert(player->health == 85 && other->health == 75);
    kit->perks = 0;
    for (int i = 0; i < 10; i++)
        DM_RewardFrag(player, other);
    assert(purchase_sounds[1] == confirmations + 1);
    level.framenum += 279;
    assert(!DM_UltimateActive(player, ULT_MEDIC));
    DM_LoadoutFrame(player);
    DM_LoadoutStats(player);
    assert(client->ps.stats[STAT_DM_CHARGE] == 100 && purchase_sounds[1] == confirmations + 2);
    sv_team_deathmatch = dmflags = &zero;

    kit->ultimate = ULT_RESUPPLY;
    client->deathmatch_round.ultimate_charge = 1200;
    DM_UseUltimate(player);
    int light = ITEM_INDEX(FindItem("Light Bullets"));
    stock[light] = 0;
    for (int i = 0; i < 300; i++)
    {
        level.framenum++;
        DM_LoadoutFrame(player);
    }
    assert(stock[light] == Ammo_Cap(client, FindItem("Light Bullets")));
    assert(stock[ITEM_INDEX(FindItem("Grenades"))] == 3);
    assert(!client->deathmatch_round.stats[DM_AMMO]);

    PP_Weapon_Init();
    kit->perks = 1u << PERK_CRACKSHOT;
    kit->ultimate = ULT_ULTRASPEED;
    client->deathmatch_round.ultimate_charge = 1200;
    client->weapon_state.current_bloom = 1;
    float normal = PP_Weapon_GetParams(WEAP_PP_PISTOL)->hitscan.spread_base;
    assert(fabsf(PP_Weapon_GetSpreadMultiplier(player, WEAP_PP_PISTOL) - normal * .67f * 2) < .001f);
    DM_UseUltimate(player);
    assert(fabsf(PP_Weapon_GetSpreadMultiplier(player, WEAP_PP_PISTOL) - normal * .67f * .67f) < .001f);
    assert(PP_Weapon_ADSMoveScaleMilli(player) == 1000);

    kit->perks = (1u << PERK_DUAL_PISTOLS) | (1u << PERK_GRENADIER);
    PutClientInServer(player);
    assert(stock[ITEM_INDEX(FindItem("Pistol"))] == 2 && stock[ITEM_INDEX(FindItem("Grenades"))] == 2);
    stock[ITEM_INDEX(FindItem("Grenades"))] = 5;
    DM_LoadoutSpawn(player);
    assert(stock[ITEM_INDEX(FindItem("Grenades"))] == 5);
    client->weaponstate = WEAPON_READY;
    client->buttons = BUTTON_ATTACK;
    int initial = stock[light];
    for (int i = 0; i < 3; i++)
        client->pers.weapon->weaponthink(player);
    assert(stock[light] == initial - 2 && client->weaponstate == WEAPON_READY);
    kit->perks = (1u << PERK_GRAPPLING_HOOK) | (1u << PERK_STRAPPED);
    PutClientInServer(player);
    assert(stock[ITEM_INDEX(FindItem("Grappling Hook"))] == 1);
    DM_RecordDeath(player);
    edict_t *toy = G_Find(NULL, FOFS(classname), "dm_firecracker");
    assert(toy && toy->owner == player && toy->prethink && !toy->s.effects);
    assert(!(toy->s.renderfx & (RF_SHELL_RED | RF_GLOW)));
    float dropped = level.time;
    assert(fabsf(toy->nextthink - dropped - 1.4f) < .001f);
    for (int i = 0; i < PP_FIRECRACKER_FRAMES; i++) {
        level.time = dropped + i * FRAMETIME;
        toy->prethink(toy);
        assert(toy->s.frame == i);
    }
    ClientDisconnect(player);
    assert(!toy->inuse && !kit->owned_perks && !kit->owned_ultimates && !kit->perks && !kit->ultimate);
    deathmatch = &zero;
    gi.trace = pickup_trace;
    puts("Deathmatch unlocks, equipment limits, pickups, charge, effects and disconnect passed");
}

static void dead_pmove(pmove_t *pm)
{
    assert(pm->s.pm_type == PM_DEAD || pm->s.pm_type == PM_GIB);
}

static void test_respawn_shop(void)
{
    static cvar_t enabled = {.value = 1}, forced = {.value = DF_FORCE_RESPAWN};
    edict_t *player = &g_edicts[1], *other = &g_edicts[2];
    gclient_t *client = &game.clients[0];
    quartermaster_t *shop = &client->quartermaster;

    reset();
    deathmatch = &enabled;
    coop = dmflags = sv_team_deathmatch = sv_gravity = &zero;
    gi.Pmove = dead_pmove;
    gi.trace = clear_spawn_trace;
    InitBodyQue();
    G_Spawn()->classname = "info_player_deathmatch";
    InitClientPersistant(client);
    shop->progress.sprues = 990;
    QM_Shortcut(player, "open");
    assert(client->respawn_shop && !QM_ShopOffersRespawn(player));
    player->health = 0;
    player_die(player, other, other, 10, vec3_origin);
    QM_RespawnShopFrame(player);
    assert(client->respawn_shop && strstr(layouts[1], "qmspawn"));
    QM_Shortcut(player, "close");
    client->resp.spectator = true;
    assert(!QM_CanShopDead(player));
    client->resp.spectator = false;
    player->svflags |= SVF_BOT;
    assert(!QM_CanShopDead(player));
    player->svflags &= ~SVF_BOT;
    dmflags = &forced;
    QM_Shortcut(player, "open");
    assert(!client->respawn_shop);
    dmflags = &zero;
    G_SetStats(player);
    assert(client->ps.stats[STAT_LAYOUTS] & LAYOUT_RESPAWN_SHOP);
    client->latched_buttons = BUTTON_ATTACK;
    QM_Shortcut(player, "open");
    assert(client->respawn_shop && !client->latched_buttons && !client->showscores);
    assert(!QM_IsOpen() && !level.intermissiontime && player->takedamage == DAMAGE_YES);
    ClientBeginServerFrame(player);
    G_SetStats(player);
    G_SetStats(other);
    assert(client->ps.stats[STAT_LAYOUTS] & LAYOUT_QUARTERMASTER);
    assert(!(other->client->ps.stats[STAT_LAYOUTS] & (LAYOUT_QUARTERMASTER | LAYOUT_RESPAWN_SHOP)));
    assert(strstr(layouts[1], "qmspawn") && strstr(layouts[1], "Respawn") &&
        !strstr(layouts[1], "Next round") && !strstr(layouts[1], "Players ready"));
    QM_CreditSprues(player, 10, false);
    ClientBeginServerFrame(player);
    assert(strstr(layouts[1], "1000 Sprues"));
    shop_input(player, 0, 0, BUTTON_ATTACK); /* Held fire on entry. */
    assert(shop->progress.sprues == 1000);
    assert(shop->page == QM_PAGE_PERKS);
    QM_Shortcut(player, "3");
    level.time += 60;
    shop_input(player, 0, 0, BUTTON_ATTACK);
    ClientBeginServerFrame(player);
    assert(player->deadflag && !client->latched_buttons && shop->progress.sprues == 950);
    assert(shop->progress.tier[QM_HEALTH] == 1 && strstr(layouts[1], "Equipped next spawn"));
    QM_Shortcut(player, "1");
    QM_Shortcut(player, "select");
    QM_Shortcut(player, "2");
    QM_Shortcut(player, "select");
    assert(shop->progress.sprues == 875 && client->loadout.ultimate == ULT_RESUPPLY);
    QM_Shortcut(player, "close");
    assert(!client->respawn_shop && client->showscores && !client->latched_buttons);
    assert(strstr(layouts[1], "client ") && !strstr(layouts[1], "quartermaster"));
    QM_Shortcut(player, "open");
    QM_Shortcut(player, "3");
    QM_Shortcut(player, "select");
    assert(shop->progress.sprues == 875 && shop->progress.tier[QM_HEALTH] == 1);
    QM_Shortcut(player, "up"); /* Wrap to Respawn. */
    QM_Shortcut(player, "select");
    ClientBeginServerFrame(player);
    assert(!player->deadflag && player->health == 105 && !client->respawn_shop);
    assert(DM_HasPerk(player, PERK_ITEM_MAGNET) && client->loadout.ultimate == ULT_RESUPPLY);
    player->health = 0;
    player_die(player, other, other, 10, vec3_origin);
    QM_Shortcut(player, "open");
    QM_Shortcut(player, "3");
    QM_Shortcut(player, "select");
    assert(shop->progress.tier[QM_HEALTH] == 1 && shop->progress.sprues == 875);
    QM_Shortcut(player, "spawn");
    ClientBeginServerFrame(player);
    assert(player->deadflag); /* The normal respawn delay still applies. */
    level.time += 2;
    ClientBeginServerFrame(player);
    assert(!player->deadflag && player->health == 105);
    player->health = 0;
    player_die(player, other, other, 10, vec3_origin);
    QM_Shortcut(player, "open");
    G_Spawn()->classname = "info_player_intermission";
    edict_t *exit = G_Spawn();
    exit->map = "pp_switchyard";
    BeginIntermission(exit);
    assert(!client->respawn_shop && strstr(layouts[1], "MATCH AWARDS"));
    level.time += DM_AWARDS_DURATION;
    level.intermission_state = INTERMISSION_QUARTERMASTER;
    QM_Enter(player);
    QM_Shortcut(player, "3");
    QM_Shortcut(player, "select");
    assert(shop->progress.tier[QM_HEALTH] == 1 && !strcmp(shop->feedback, "One tier per round"));
    gi.trace = pickup_trace;
    gi.Pmove = NULL;
    deathmatch = &zero;
    puts("Private respawn shop, purchases, round limits and awards transition passed");
}

static void test_deathmatch_bot_shop(void)
{
    static cvar_t enabled = {.value = 1};
    edict_t *human = &g_edicts[1], *bot = &g_edicts[2];
    gclient_t *client = &game.clients[1];
    quartermaster_progress_t *wallet = &client->quartermaster.progress;
    dm_loadout_t *kit = &client->loadout;
    game_import_t imports = gi;
    game_export_t *api = GetGameAPI(&imports);

    reset();
    deathmatch = &enabled;
    coop = dmflags = sv_team_deathmatch = &zero;
    InitClientPersistant(human->client);
    InitClientPersistant(client);
    bot->svflags |= SVF_BOT;

    /* Use the real awards-to-shop transition. Bots spend once, privately,
     * without sending a menu or delaying the remaining human. */
    wallet->sprues = 450; /* Slot 1 targets Grappling Hook and Mounted first. */
    G_Spawn()->classname = "info_player_intermission";
    edict_t *exit = G_Spawn();
    exit->map = "pp_switchyard";
    BeginIntermission(exit);
    assert(!kit->perks && !kit->ultimate && wallet->sprues == 450);
    layouts[2][0] = 0;
    level.framenum = (int)((level.intermissiontime + DM_AWARDS_DURATION) / FRAMETIME);
    api->RunFrame();
    assert(QM_IsOpen() && client->quartermaster.ready && !QM_Frame());
    assert(kit->perks == (1u << PERK_GRAPPLING_HOOK) && kit->ultimate == ULT_MOUNTED);
    assert(!wallet->sprues && !human->client->loadout.perks);
    assert(human->client->quartermaster.ready_count == 1);
    wallet->sprues = 125;
    shop_input(bot, 0, 0, 0);
    shop_input(bot, 0, 0, BUTTON_ATTACK);
    QM_Shortcut(bot, "ready");
    assert(!QM_Frame() && wallet->sprues == 125 && client->quartermaster.ready);
    assert(!layouts[2][0] && !purchase_sounds[2]);
    QM_Shortcut(human, "ready");
    assert(!QM_Frame() && strstr(layouts[1], "qmscores") && strstr(layouts[1], "2/2 READY"));
    QM_Shortcut(human, "select");
    assert(!QM_Frame() && !strstr(layouts[1], "qmscores") && !level.dm_ready_until);
    QM_Shortcut(human, "ready");
    assert(!QM_Frame());
    level.time += 3;
    assert(QM_Frame());

    /* The server uses ClientBegin on retained bot slots after a map change. */
    level.intermissiontime = 0;
    level.intermission_state = INTERMISSION_WAITING;
    sv_rollspeed = sv_rollangle = run_pitch = run_roll = &zero;
    bob_pitch = bob_roll = bob_up = gun_x = gun_y = gun_z = g_footsteps = &zero;
    G_Spawn()->classname = "info_player_deathmatch";
    gi.trace = clear_spawn_trace;
    ClientBegin(bot);
    gi.trace = pickup_trace;
    assert(bot->svflags & SVF_BOT);
    assert(kit->perks == (1u << PERK_GRAPPLING_HOOK) && kit->ultimate == ULT_MOUNTED);
    assert(wallet->sprues == 125);

    /* Small match payouts complete this slot's pair, then fund upgrades. */
    unsigned int seen_perks = kit->perks, seen_ultimates = 1u << kit->ultimate;
    level.intermission_state = INTERMISSION_QUARTERMASTER;
    level.intermissiontime = level.time;
    for (int visit = 0; visit < 150; ++visit)
    {
        quartermaster_progress_t old = *wallet;
        wallet->sprues += 100;
        InitClientResp(client);
        QM_Enter(bot);
        assert(wallet->sprues >= 0 && wallet->sprues <= old.sprues + 100);
        assert(kit->perks && !(kit->perks & ~kit->owned_perks));
        unsigned int second = kit->perks & (kit->perks - 1);
        assert(!(second & (second - 1)));
        assert(kit->ultimate > ULT_NONE && kit->ultimate < ULT_COUNT);
        assert(kit->ultimate == ULT_MOUNTED);
        assert(kit->owned_ultimates & (1u << kit->ultimate));
        seen_perks |= kit->perks;
        seen_ultimates |= 1u << kit->ultimate;
        for (int i = 0; i < QM_UPGRADE_COUNT; ++i)
            assert(wallet->tier[i] >= old.tier[i] && wallet->tier[i] <= old.tier[i] + 1);
    }
    assert(kit->perks == ((1u << PERK_GRAPPLING_HOOK) | (1u << PERK_GRENADIER)));
    assert(kit->ultimate == ULT_MOUNTED && kit->owned_ultimates == (1u << ULT_MOUNTED));
    assert(kit->owned_perks == seen_perks && kit->owned_ultimates == seen_ultimates);
    for (int i = 0; i < QM_UPGRADE_COUNT; ++i)
        assert(wallet->tier[i] == 5);
    int perk_cost = 0;
    for (int i = 0; i < PERK_COUNT; ++i)
        if (seen_perks & (1u << perk_prices[i].id)) perk_cost += perk_prices[i].cost;
    int ultimate_cost = 0;
    for (int i = 0; i < ARRLEN(ultimate_prices); ++i)
        if (seen_ultimates & (1u << ultimate_prices[i].id)) ultimate_cost += ultimate_prices[i].cost;
    assert(wallet->sprues == 450 + 125 + 15000 - perk_cost - ultimate_cost -
        QM_UPGRADE_COUNT * (50 + 100 + 250 + 500 + 1000));
    ClientDisconnect(bot);
    assert(!wallet->sprues && !kit->owned_perks && !kit->owned_ultimates);

    /* Two rich bots should vary their loadouts and respect tier caps. */
    reset();
    for (int i = 1; i <= 2; ++i)
    {
        g_edicts[i].svflags |= SVF_BOT;
        g_edicts[i].client->quartermaster.progress.sprues = 5000;
        QM_Enter(&g_edicts[i]);
        for (int j = 0; j < QM_UPGRADE_COUNT; ++j)
            assert(g_edicts[i].client->quartermaster.progress.tier[j] == 1);
        assert(!purchase_sounds[i] && !layouts[i][0]);
    }
    assert(game.clients[0].loadout.perks != kit->perks);
    assert(game.clients[0].loadout.ultimate != kit->ultimate);
    assert(QM_Frame());
    deathmatch = &zero;
    puts("Bot Quartermaster purchases, readiness, map carryover, pricing and tier limits passed");
}

static void test_round_kill(edict_t *victim, edict_t *attacker, int mod)
{
    meansOfDeath = mod;
    victim->health = 0;
    player_die(victim, attacker, attacker, 10, vec3_origin);
    victim->deadflag = DEAD_NO;
    victim->health = 100;
}

static void test_deathmatch_items(void)
{
    static cvar_t enabled = {.value = 1};
    edict_t *player = &g_edicts[1], *bot = &g_edicts[2];
    gitem_t *rifle = FindItem("Sniper Rifle"), *rounds = FindItem("Sniper Rounds");
    gitem_t *pistol = FindItem("Pistol"), *knife = FindItem("Knife");
    gitem_t *light = FindItem("Light Bullets"), *grenades = FindItem("Grenades");
    pp_rules_t saved = pp_rules;

    reset();
    deathmatch = &enabled;
    coop = dmflags = sv_team_deathmatch = &zero;
    InitBodyQue();
    gi.trace = clear_spawn_trace;
    G_Spawn()->classname = "info_player_deathmatch";
    bot->svflags |= SVF_BOT;
    InitClientPersistant(player->client);
    DM_StartingItems(player);
    int *inventory = player->client->pers.inventory;
    assert(player->client->pers.weapon == pistol && inventory[ITEM_INDEX(pistol)] == 1);
    assert(inventory[ITEM_INDEX(knife)] == 1 && inventory[ITEM_INDEX(light)] == light->quantity);
    assert(!DM_DeathDropAllowed(pistol) && !DM_DeathDropAllowed(knife));

    assert(PP_RulesPreset(&pp_rules, "snipers"));
    assert(!pp_rules.map_vehicles && saved.map_vehicles);
    char *vehicles[] = {"pp_vehicle_jeep", "pp_vehicle_tank", "vehicle_plastic_helicopter"};
    for (int i = 0; i < ARRLEN(vehicles); ++i)
    {
        edict_t *vehicle = G_Spawn();
        vehicle->classname = vehicles[i];
        ED_CallSpawn(vehicle);
        assert(!vehicle->inuse);
    }
    pp_rules.items[RI_SNIPER_ROUNDS].start = 20;
    pp_rules.items[RI_SNIPER_ROUNDS].map = 0;
    pp_rules.items[RI_RIFLE].replace = -1;
    pp_rules.items[RI_HEALTH].replace = RI_SNIPER_ROUNDS;
    char error[PP_RULE_ERROR];
    assert(PP_RulesValidate(&pp_rules, error));
    PrecacheAddedWeapons();

    for (int i = 0; i < 3; ++i)
    {
        edict_t *ent = i == 1 ? bot : player;
        PutClientInServer(ent);
        assert(ent->client->pers.weapon == rifle);
        int *stock = ent->client->pers.inventory;
        assert(stock[ITEM_INDEX(rifle)] && stock[ITEM_INDEX(rounds)] == 20);
        assert(!stock[ITEM_INDEX(pistol)] && !stock[ITEM_INDEX(knife)] && !stock[ITEM_INDEX(light)]);
        assert(!Add_Ammo(ent, grenades, 5));
        assert(!Add_Ammo(ent, rounds, 5) && stock[ITEM_INDEX(rounds)] == 20);
        stock[ITEM_INDEX(rounds)] = 0;
        stock[ITEM_INDEX(light)] = 10;
        NoAmmoWeaponChange(ent);
        assert(!ent->client->newweapon);
    }
    /* Original map ammo, disabled weapons, and respawns of a replacement. */
    edict_t *pickup = G_Spawn();
    pickup->classname = rounds->classname;
    ED_CallSpawn(pickup);
    assert(!pickup->inuse);
    pickup = G_Spawn();
    pickup->classname = "weapon_machinegun";
    ED_CallSpawn(pickup);
    assert(!pickup->inuse);
    pickup = G_Spawn();
    pickup->classname = "weapon_shotgun";
    pickup->count = 99;
    ED_CallSpawn(pickup);
    assert(pickup->item == rounds && !pickup->count && !strcmp(pickup->classname, rounds->classname));
    Touch_Item(pickup, player, NULL, NULL);
    assert(inventory[ITEM_INDEX(rounds)] == rounds->quantity && pickup->think && pickup->nextthink == level.time + 30);
    pickup->think(pickup);
    assert(pickup->item == rounds && pickup->solid == SOLID_TRIGGER);
    pickup = G_Spawn();
    pickup->classname = "item_health_mega";
    ED_CallSpawn(pickup);
    assert(pickup->item == rounds && !pickup->model && !pickup->count && !pickup->style);

    int before = globals.num_edicts;
    TossClientWeapon(player);
    assert(globals.num_edicts == before);
    pp_rules.items[RI_SNIPER_RIFLE].drop = 1;
    TossClientWeapon(player);
    edict_t *drop = G_Find(NULL, FOFS(classname), rifle->classname);
    assert(drop && drop->item == rifle && (drop->spawnflags & DROPPED_PLAYER_ITEM));

    /* A pistol can be a pickup without being a mandatory starting item. */
    pp_rules.items[RI_PISTOL].allowed = 1;
    pp_rules.items[RI_SHOTGUN].replace = RI_PISTOL;
    pp_rules.items[RI_PISTOL].replace = -1;
    inventory[ITEM_INDEX(light)] = 0;
    pickup = G_Spawn();
    pickup->classname = "weapon_shotgun";
    ED_CallSpawn(pickup);
    assert(pickup->item == pistol);
    Touch_Item(pickup, player, NULL, NULL);
    assert(inventory[ITEM_INDEX(pistol)] == 1 && !inventory[ITEM_INDEX(light)]);
    pp_rules.items[RI_PISTOL].allowed = 0;

    /* Disallowed multiplayer inventory never changes campaign grants. */
    deathmatch = &zero;
    InitClientPersistant(player->client);
    assert(player->client->pers.weapon == pistol && inventory[ITEM_INDEX(knife)]);
    assert(DM_ItemAllowed(pistol) && DM_ItemAllowed(grenades));
    edict_t *jeep = G_Spawn();
    jeep->classname = vehicles[0];
    ED_CallSpawn(jeep);
    assert(jeep->inuse && jeep->think && jeep->solid == SOLID_BBOX);
    pp_rules = saved;
    gi.trace = pickup_trace;
    puts("Custom spawns, bot loadouts, ammo caps, replacements, drops and campaign isolation passed");
}

static void test_team_match_scores(void)
{
    static cvar_t enabled = {.value = 1}, limit = {.value = 2};
    static cvar_t flags = {.value = DF_SKINTEAMS}, no_maps = {.string = ""};
    edict_t *first = &g_edicts[1], *second = &g_edicts[2], *red = &g_edicts[3];

    /* ReadGame replaced the original allocation with two saved slots. */
    game.maxclients = clients.value = TEST_CLIENT_CAPACITY;
    game.clients = allocate(TEST_CLIENT_CAPACITY * sizeof(*game.clients), TAG_GAME);
    reset();
    deathmatch = sv_team_deathmatch = &enabled;
    fraglimit = &limit;
    dmflags = &flags;
    timelimit = coop = &zero;
    sv_maplist = &no_maps;
    DM_ResetTeamScores();
    for (int i = 1; i <= game.maxclients; ++i)
    {
        InitClientPersistant(g_edicts[i].client);
        Info_SetValueForKey(g_edicts[i].client->pers.userinfo, "skin", i < 3 ? "soldier/green" : "soldier/red");
    }
    second->svflags |= SVF_BOT;

    G_SetStats(first);
    assert(first->client->ps.stats[STAT_LAYOUTS] & LAYOUT_TEAM_DEATHMATCH);
    assert(!first->client->ps.stats[STAT_TEAM_GREEN_SCORE] && !first->client->ps.stats[STAT_TEAM_RED_SCORE]);
    DM_AwardMatchSprues();
    DM_SendAwards(first);
    assert(strstr(layout_message, DM_WINNER_LAYOUT "2 0 \"Green Team\" \"Red Team\" -1 -1\n"));

    test_round_kill(red, first, MOD_BLASTER);
    test_round_kill(second, red, MOD_BLASTER);
    assert(DM_TeamScore(PP_TEAM_GREEN) == 1 && DM_TeamScore(PP_TEAM_RED) == 1);
    test_round_kill(red, red, MOD_SUICIDE);
    test_round_kill(second, first, MOD_BLASTER | MOD_FRIENDLY_FIRE);
    assert(!DM_TeamScore(PP_TEAM_GREEN) && !DM_TeamScore(PP_TEAM_RED));

    test_round_kill(red, first, MOD_BLASTER);
    Info_SetValueForKey(first->client->pers.userinfo, "skin", "soldier/red");
    red->client->resp.score = 99;
    CheckDMRules();
    assert(!level.intermissiontime && DM_TeamScore(PP_TEAM_GREEN) == 1 && !DM_TeamScore(PP_TEAM_RED));

    red->client->chase_target = first;
    G_SetSpectatorStats(red);
    assert(red->client->ps.stats[STAT_LAYOUTS] & LAYOUT_TEAM_DEATHMATCH);
    assert(red->client->ps.stats[STAT_TEAM_GREEN_SCORE] == 1 && red->client->ps.stats[STAT_TEAM_RED_SCORE] == 0);
    red->client->chase_target = NULL;

    G_Spawn()->classname = "info_player_intermission";
    edict_t *exit = G_Spawn();
    exit->classname = "target_changelevel";
    exit->map = "pp_sandbox2";
    test_round_kill(red, second, MOD_BLASTER);
    assert(first->client->resp.score == 1 && second->client->resp.score == 1);
    CheckDMRules();
    assert(level.intermission_state == INTERMISSION_DM_AWARDS);
    assert(strstr(layouts[1], DM_WINNER_LAYOUT "1 2 \"Green Team\" \"\" -1 -1\n"));
    DM_ResetTeamScores();
    assert(!DM_TeamScore(PP_TEAM_GREEN) && !DM_TeamScore(PP_TEAM_RED));
    assert(!strcmp(awards_music[3], PP_DM_MUSIC_PREFIX PP_ROUND_LOST_MUSIC));
    assert(!awards_music[2][0]); /* Bot */
    puts("Team frags, penalties, HUD stats, ties and team frag limit passed");
}

static const char *score_word;
static int score_argc(void) { return score_word ? 2 : 1; }
static char *score_argv(int i) { return i ? (char *)score_word : "score"; }

/* What the newer client reads behind the positioned scores. */
static void test_match_comments(void)
{
    enum { CROWD = 15 };
    static cvar_t enabled = {.value = 1}, limit = {.value = 100}, minutes = {.value = 7.5f}, no_flags;
    gclient_t *old_clients = game.clients;
    int old_max = game.maxclients;
    cvar_t *saved[] = {deathmatch, coop, sv_team_deathmatch, dmflags, fraglimit, timelimit};

    game.clients = allocate(CROWD * sizeof(*game.clients), TAG_GAME);
    game.maxclients = CROWD;
    clients.value = CROWD;
    reset();
    deathmatch = &enabled;
    coop = sv_team_deathmatch = &zero;
    dmflags = &no_flags;
    fraglimit = &limit;
    timelimit = &minutes;
    dm_match_mode = MATCH_DEATHMATCH;
    match_goal[0] = 0;
    DM_PublishGoal(true);
    assert(!strcmp(match_goal, "100 7.5 1"));
    match_goal[0] = 0;
    DM_PublishGoal(false);
    assert(!match_goal[0]); /* Only what changed goes out. */
    limit.value = 50;
    DM_PublishGoal(false);
    assert(!strcmp(match_goal, "50 7.5 1"));

    /* Equal scores share a rank, and the last row belongs to the reader. */
    for (int i = 0; i < CROWD; ++i)
    {
        Q_strlcpy(game.clients[i].pers.netname, "WWWWWWWWWWWWWWW", sizeof(game.clients[i].pers.netname));
        game.clients[i].resp.score = 100 - i / 2 * 2;
        game.clients[i].deathmatch_round.stats[DM_FRAGS] = 20 + i;
        game.clients[i].deathmatch_round.stats[DM_DEATHS] = i;
    }
    game.clients[2].resp.spectator = true;
    DeathmatchScoreboardMessage(&g_edicts[1], NULL);
    assert(strstr(layout_message, "client 0 32 0 100 ")); /* older clients */
    const char *table = strstr(layout_message, DM_TABLE_LAYOUT);
    assert(table && strstr(table, "dmtable 12 1 0 100 20 0 0 1 1 100 21 1 0 3 3 98 23 3 0 "));
    assert(strstr(table, " 12 12 88 32 12 0\n"));
    assert(table[strlen(table) - 1] == '\n');
    DeathmatchScoreboardMessage(&g_edicts[15], NULL);
    assert(strstr(layout_message, " 14 14 86 34 14 0\n"));
    DeathmatchScoreboardMessage(&g_edicts[3], NULL); /* A spectator has no row. */
    assert(!strstr(layout_message, " 2 98 22 2 0"));

    /* The best score of anyone else. */
    G_SetStats(&g_edicts[1]);
    assert(game.clients[0].ps.stats[STAT_RIVAL_SCORE] == 100 && game.clients[0].ps.stats[STAT_RIVAL_PLAYER] == 2);
    G_SetStats(&g_edicts[5]);
    assert(game.clients[4].ps.stats[STAT_RIVAL_PLAYER] == 1);
    for (int i = 1; i <= CROWD; ++i)
        g_edicts[i].inuse = i == 1;
    G_SetStats(&g_edicts[1]);
    assert(!game.clients[0].ps.stats[STAT_RIVAL_SCORE] && !game.clients[0].ps.stats[STAT_RIVAL_PLAYER]);

    /* A held key asks for a state, an older client for the other one. */
    int (*old_argc)(void) = gi.argc;
    char *(*old_argv)(int) = gi.argv;
    gclient_t *reader = &game.clients[0];
    gi.argc = score_argc;
    gi.argv = score_argv;
    score_word = "1";
    Cmd_Score_f(&g_edicts[1]);
    assert(reader->showscores);
    Cmd_Score_f(&g_edicts[1]);
    assert(reader->showscores);
    score_word = "0";
    Cmd_Score_f(&g_edicts[1]);
    Cmd_Score_f(&g_edicts[1]);
    assert(!reader->showscores);
    score_word = NULL;
    Cmd_Score_f(&g_edicts[1]);
    assert(reader->showscores);
    /* Killed with the scores open: they stay, and so do the updates. */
    layout_message[0] = 0;
    test_round_kill(&g_edicts[1], &g_edicts[0], MOD_FALLING);
    assert(reader->showscores && strstr(layout_message, DM_TABLE_LAYOUT));
    g_edicts[1].deadflag = DEAD_DEAD;
    Cmd_Score_f(&g_edicts[1]);
    assert(reader->showscores);
    g_edicts[1].deadflag = DEAD_NO;
    level.intermissiontime = 1;
    Cmd_Score_f(&g_edicts[1]);
    assert(reader->showscores);
    level.intermissiontime = 0;
    gi.argc = old_argc;
    gi.argv = old_argv;

    /* The longest message still fits, and nothing in it is cut. */
    for (int i = 0; i < CROWD; ++i)
    {
        g_edicts[i + 1].inuse = true;
        game.clients[i].resp.spectator = false;
        game.clients[i].resp.score = -10000 - i;
        game.clients[i].ping = 999;
        game.clients[i].resp.enterframe = -600 * 999;
        game.clients[i].deathmatch_round.stats[DM_FRAGS] = 9999;
        game.clients[i].deathmatch_round.stats[DM_DEATHS] = 9999;
    }
    DM_SetDeathWords(&g_edicts[2], &g_edicts[1], "CAUGHT YOU", "OOPS, SAME TEAM: Double Barrel Shotgun");
    g_edicts[2].health = -100;
    DeathmatchScoreboardMessage(&g_edicts[2], &g_edicts[1]);
    assert(strstr(layout_message, DM_DEATH_LAYOUT "0 "));
    printf("Longest scores: %d of 1023 bytes\n", (int)strlen(layout_message));
    assert(strstr(layout_message, DM_TABLE_LAYOUT) && layout_message[strlen(layout_message) - 1] == '\n');

    game.clients = old_clients;
    game.maxclients = clients.value = old_max;
    deathmatch = saved[0]; coop = saved[1]; sv_team_deathmatch = saved[2];
    dmflags = saved[3]; fraglimit = saved[4]; timelimit = saved[5];
    reset();
    puts("Match goal, table comment, shared ranks and the best rival passed");
}

static const char *death_words(edict_t *victim, edict_t *inflictor, edict_t *attacker, int mod)
{
    victim->deadflag = DEAD_NO;
    victim->client->ps.pmove.pm_type = 0;
    layout_message[0] = 0;
    meansOfDeath = mod;
    victim->health = 0;
    player_die(victim, inflictor, attacker, 10, vec3_origin);
    assert(victim->deadflag);
    victim->deadflag = DEAD_NO;
    victim->health = 100;
    const char *words = strstr(layout_message, DM_DEATH_LAYOUT);
    assert(words && strchr(words + 1, '\n'));
    return words + strlen(DM_DEATH_LAYOUT);
}
#define DIES(words, inflictor, attacker, mod) \
    assert(!strncmp(death_words(a, inflictor, attacker, mod), words "\n", strlen(words) + 1))

static void test_death_words(void)
{
    edict_t *a = &g_edicts[1], *b = &g_edicts[2], *missile;
    cvar_t *old_deathmatch = deathmatch, *old_teams = sv_team_deathmatch, *old_flags = dmflags;
    static cvar_t enabled = {.value = 1}, disabled;

    reset();
    deathmatch = &enabled;
    sv_team_deathmatch = dmflags = &disabled;
    coop = &disabled;
    dm_match_mode = MATCH_DEATHMATCH;
    InitBodyQue();
    missile = G_Spawn();
    missile->classname = "rocket";
    Q_strlcpy(b->client->pers.netname, "Sgt \"X\"", sizeof(b->client->pers.netname));
    assert(!strncmp(death_words(a, missile, b, MOD_ROCKET), "1 1 \"Sgt ?X? GOT YOU\" \"WITH THE Rocket Launcher\"\n", 40));
    Q_strlcpy(b->client->pers.netname, "Sgt", sizeof(b->client->pers.netname));
    DIES("1 1 \"Sgt GOT YOU\" \"WITH THE Rocket Launcher\"", missile, b, MOD_ROCKET);
    DIES("1 1 \"Sgt GOT YOU\" \"RUN OVER\"", b, b, MOD_RUN_OVER);
    DIES("1 1 \"Sgt GOT YOU\" \"STANDING IN THE SAME SPOT\"", b, b, MOD_TELEFRAG);
    DIES("1 1 \"Sgt GOT YOU\" \"IN YOUR JEEP\"", b, b, MOD_JEEP_DESTROYED);
    DIES("1 1 \"Sgt GOT YOU\" \"OOPS, SAME TEAM: Rocket Launcher\"", missile, b, MOD_ROCKET | MOD_FRIENDLY_FIRE);
    DIES("-1 1 \"YOU GOT YOURSELF\" \"WITH YOUR OWN Rocket Launcher\"", missile, a, MOD_ROCKET);
    DIES("-1 1 \"YOU GOT YOURSELF\" \"WITH YOUR OWN Hand Grenade\"", missile, a, MOD_HG_SPLASH);
    DIES("-1 1 \"YOU FELL TOO FAR\" \"\"", world, world, MOD_FALLING);
    DIES("-1 1 \"YOU RAN OUT OF AIR\" \"\"", world, world, MOD_WATER);
    DIES("-1 1 \"YOU FELL IN\" \"\"", world, world, MOD_LAVA);
    DIES("-1 1 \"YOU GOT SQUASHED\" \"\"", world, world, MOD_CRUSH);
    DIES("-1 1 \"YOU ARE DOWN\" \"\"", a, a, MOD_SUICIDE);
    DIES("-1 1 \"YOU ARE DOWN\" \"\"", world, world, MOD_UNKNOWN);
    dm_match_mode = MATCH_SURVIVAL;
    DIES("-1 -1 \"YOU FELL TOO FAR\" \"\"", world, world, MOD_FALLING);
    dm_match_mode = MATCH_DEATHMATCH;

    /* The picture behind the words stays visible. */
    a->client->damage_alpha = 0.6f;
    a->client->bonus_alpha = 0;
    a->deadflag = DEAD_DEAD;
    SV_CalcBlend(a);
    assert(a->client->ps.blend[3] < 0.26f);
    a->deadflag = DEAD_NO;
    a->client->damage_alpha = 0.6f;
    SV_CalcBlend(a);
    assert(a->client->ps.blend[3] > 0.55f);
    deathmatch = old_deathmatch;
    sv_team_deathmatch = old_teams;
    dmflags = old_flags;
    reset();
    puts("Killer, weapon and cause of every kind of death passed");
}

static void mode_step(int frames)
{
    for (int i = 0; i < frames; ++i)
    {
        level.framenum++;
        level.time = level.framenum * FRAMETIME;
        DM_ModeFrame();
    }
    DM_ModeStats(&g_edicts[1]);
}

static void mode_setup(pp_match_t mode, qboolean teams)
{
    static cvar_t enabled = {.value = 1};
    reset();
    deathmatch = &enabled;
    sv_team_deathmatch = teams ? &enabled : &zero;
    coop = dmflags = fraglimit = timelimit = sv_gravity = &zero;
    gi.trace = clear_spawn_trace;
    gi.bprintf = broadcast;
    gi.cvar("sv_matchmode", "0", 0)->value = mode;
    DM_ResetMode();
    DM_ResetTeamScores();
    /* Reserve the corpse slots before allocating the round's spawn points. */
    if (mode == MATCH_ZOMBIES) InitBodyQue();
    for (int i = 1; i <= game.maxclients; ++i)
    {
        gclient_t *cl = g_edicts[i].client;
        InitClientPersistant(cl);
        Info_SetValueForKey(cl->pers.userinfo, "skin", i < 3 ? "soldier/green" : "soldier/red");
        edict_t *spot = G_Spawn();
        spot->classname = "info_player_deathmatch";
        VectorSet(spot->s.origin, 500 * (i - 2), 0, 24);
    }
    level.framenum = 2;
}

static void test_map_playlist(void)
{
    static cvar_t limit = {.value = 1}, maps, random_maps, flags;
    static const struct {
        const char *current, *list, *next;
        int random, same_level;
    } cases[] = {
        {"pp_sandbox2", "pp_sandbox2 pp_tile_tide pp_playroom", "pp_tile_tide", 0, 0},
        {"pp_playroom", "pp_sandbox2,PP_PLAYROOM", "pp_sandbox2", 0, 0},
        {"pp_tile_tide", "pp_tile_tide", "pp_tile_tide", 1, 0},
        {"pp_tile_tide", "pp_playroom pp_tile_tide", "pp_playroom", 1, 0},
        {"pp_tile_tide", "pp_playroom pp_tile_tide", "pp_tile_tide", 1, DF_SAME_LEVEL},
        {"pp_tile_tide", "pp_playroom pp_sandbox2", "fallback", 0, 0},
        {"pp_tile_tide", "", "fallback", 1, 0},
    };
    cvar_t *old_list = sv_maplist, *old_random = sv_maprandom;
    sv_maplist = &maps;
    sv_maprandom = &random_maps;
    for (int mode = 0; mode < MATCH_COUNT; ++mode)
    {
        for (int i = 0; i < ARRLEN(cases); ++i)
        {
            mode_setup(mode, mode == MATCH_CTF);
            G_Spawn()->classname = "info_player_intermission";
            edict_t *exit = G_Spawn();
            exit->classname = "target_changelevel";
            exit->map = "fallback";
            Q_strlcpy(level.mapname, cases[i].current, sizeof(level.mapname));
            maps.string = (char *)cases[i].list;
            random_maps.value = cases[i].random;
            flags.value = cases[i].same_level;
            dmflags = &flags;
            timelimit = &limit;
            level.time = 60;
            CheckDMRules();
            assert(level.intermission_state == INTERMISSION_DM_AWARDS);
            assert(level.changemap && !strcmp(level.changemap, cases[i].next));
        }
    }
    sv_maplist = old_list;
    sv_maprandom = old_random;
    puts("Ordered, random and repeat map rotation passed in all competitive modes");
}

static void test_hills(void)
{
    edict_t *a = &g_edicts[1], *b = &g_edicts[2], *c = &g_edicts[3];
    short *stats = a->client->ps.stats;
    mode_setup(MATCH_HILL, true);
    for (int i = 1; i <= 3; ++i)
    {
        edict_t *item = G_Spawn();
        item->classname = "weapon_railgun";
        item->item = FindItem("Sniper Rifle");
        if (i == 3) item->spawnflags |= DROPPED_ITEM;
        VectorSet(item->s.origin, 1000*i, 0, 24);
    }
    mode_step(1);
    int x = stats[STAT_OBJECTIVE_A];
    assert((x == 1000 || x == 2000) && (stats[STAT_OBJECTIVE] & 3) == HILL_OPEN);
    assert((stats[STAT_OBJECTIVE] >> 4) == PP_TEAM_GREEN);
    test_round_kill(c, a, MOD_BLASTER);
    assert(a->client->resp.score == 1 && DM_TeamScore(PP_TEAM_GREEN) == 1);
    test_round_kill(b, a, MOD_BLASTER | MOD_FRIENDLY_FIRE);
    assert(a->client->resp.score == 1 && DM_TeamScore(PP_TEAM_GREEN) == 1);
    VectorSet(a->s.origin, x, 0, 24);
    VectorCopy(a->s.origin, b->s.origin);
    VectorSet(c->s.origin, x, 0, 200);
    mode_step(10);
    assert((stats[STAT_OBJECTIVE] & 3) == HILL_GREEN && DM_TeamScore(PP_TEAM_GREEN) == 2);
    assert(a->client->resp.score == 2 && b->client->resp.score == 1);
    VectorCopy(a->s.origin, c->s.origin);
    mode_step(10);
    assert((stats[STAT_OBJECTIVE] & 3) == HILL_CONTESTED && DM_TeamScore(PP_TEAM_GREEN) == 2);
    b->client->resp.spectator = true;
    a->health = 0;
    mode_step(10);
    assert((stats[STAT_OBJECTIVE] & 3) == HILL_RED && DM_TeamScore(PP_TEAM_RED) == 1);
    mode_step(570);
    assert(stats[STAT_OBJECTIVE_A] != x && stats[STAT_OBJECTIVE_TIME] == 60);
    gi.cvar("sv_hilltime", "60", 0)->value = 0;
    mode_step(1200);
    assert(stats[STAT_OBJECTIVE_A] != x && !stats[STAT_OBJECTIVE_TIME]);
    gi.cvar("sv_hilltime", "60", 0)->value = 5;
    mode_step(1);
    assert(stats[STAT_OBJECTIVE_A] == x && stats[STAT_OBJECTIVE_TIME] == 5);
    mode_step(50);
    assert(stats[STAT_OBJECTIVE_A] != x);
    gi.cvar("sv_hilltime", "60", 0)->value = 60;
    mode_setup(MATCH_HILL, false);
    for (int i = 0; i < 3; ++i)
    {
        edict_t *item = G_Spawn();
        item->classname = i ? "weapon_shotgun" : "weapon_railgun";
        item->item = FindItemByClassname(item->classname);
        if (i == 1) item->s.renderfx |= RF_PP_RAIL;
        VectorSet(item->s.origin, 1200 + i, 0, 24);
    }
    pp_rules.items[RI_SNIPER_RIFLE].allowed = 0;
    mode_step(1);
    pp_rules.items[RI_SNIPER_RIFLE].allowed = 1;
    assert(stats[STAT_OBJECTIVE_A] == 1202 && !stats[STAT_OBJECTIVE_TIME]);
    mode_setup(MATCH_HILL, false);
    mode_step(1);
    VectorSet(a->s.origin, stats[STAT_OBJECTIVE_A], 0, 24);
    VectorCopy(a->s.origin, b->s.origin);
    c->health = 0;
    mode_step(10);
    assert((stats[STAT_OBJECTIVE] & 3) == HILL_CONTESTED && !a->client->resp.score);
    test_round_kill(b, a, MOD_BLASTER);
    assert(a->client->resp.score == 1);
    b->health = 0;
    mode_step(10);
    assert((stats[STAT_OBJECTIVE] & 3) == HILL_GREEN && a->client->resp.score == 2);
    puts("Solo and team hills, kills, height, contesting, pickups, fallback and rotation passed");
}

static void test_team_awards_music(void)
{
    static cvar_t limit = {.value = 1};
    const char *win = PP_DM_MUSIC_PREFIX PP_MISSION_COMPLETE_MUSIC;
    const char *loss = PP_DM_MUSIC_PREFIX PP_ROUND_LOST_MUSIC;
    for (int mode = MATCH_DEATHMATCH; mode < MATCH_COUNT; ++mode)
    {
        if (mode == MATCH_ZOMBIES) continue;
        mode_setup(mode, true);
        g_edicts[2].client->resp.spectator = true;
        g_edicts[1].health = 0; /* Eliminated players still hear their result. */
        if (mode == MATCH_CTF)
        {
            fraglimit = &limit;
            match_cues = 0;
            VectorSet(g_edicts[3].s.origin, -500, 0, 24);
            mode_step(1);
            VectorSet(g_edicts[3].s.origin, 500, 0, 24);
            mode_step(1);
            assert(!match_cues && DM_TeamScore(PP_TEAM_RED) == 1);
        }
        else
            DM_AddTeamPoints(PP_TEAM_RED, 1);
        G_Spawn()->classname = "info_player_intermission";
        edict_t *exit = G_Spawn();
        exit->classname = "target_changelevel";
        exit->map = "pp_sandbox2";
        if (mode != MATCH_CTF) timelimit = &limit;
        level.time = mode == MATCH_CTF ? 10 : 60;
        CheckDMRules();
        CheckDMRules();
        assert(level.intermission_state == INTERMISSION_DM_AWARDS && !music_track[0]);
        assert(!strcmp(awards_music[1], loss) && !strcmp(awards_music[2], win));
        assert(!strcmp(awards_music[3], win));
    }
    mode_setup(MATCH_DEATHMATCH, true);
    G_Spawn()->classname = "info_player_intermission";
    edict_t *exit = G_Spawn();
    exit->map = "pp_sandbox2";
    DM_AddTeamPoints(PP_TEAM_GREEN, 1);
    DM_AddTeamPoints(PP_TEAM_RED, 1);
    BeginIntermission(exit);
    assert(!strcmp(awards_music[1], win) && !strcmp(awards_music[3], win));
    puts("Team awards music for match point, timeout, spectators and ties passed");
}

static void test_solo_awards_music(void)
{
    static cvar_t limit = {.value = 1};
    for (int mode = MATCH_SURVIVAL; mode <= MATCH_ZOMBIES; ++mode)
    {
        for (int timeout = 0; timeout <= 1; ++timeout)
        {
            mode_setup(mode, false);
            g_edicts[3].client->resp.spectator = true;
            mode_step(31);
            G_Spawn()->classname = "info_player_intermission";
            edict_t *exit = G_Spawn();
            exit->classname = "target_changelevel";
            exit->map = "pp_sandbox2";
            if (timeout)
            {
                timelimit = &limit;
                level.time = 60;
            }
            else
                fraglimit = &limit;
            match_cues = 0;
            edict_t *winner = DM_IsZombie(&g_edicts[2]) ? &g_edicts[2] : &g_edicts[1];
            edict_t *victim = winner == &g_edicts[1] ? &g_edicts[2] : &g_edicts[1];
            if (mode == MATCH_ZOMBIES)
                test_round_kill(victim, winner, MOD_CLAWS);
            else
                victim->health = 0;
            CheckDMRules();
            assert(winner->client->resp.score == 1 && !victim->client->resp.score);
            assert(level.intermission_state == INTERMISSION_DM_AWARDS && !match_cues);
            assert(!strcmp(music_track, PP_DM_MUSIC_PREFIX PP_MISSION_COMPLETE_MUSIC));
        }
    }
    puts("Deciding solo Survival and Zombies rounds play only awards music");
}

static void test_ultimate_ready_cue(void)
{
    for (int mode = MATCH_DEATHMATCH; mode < MATCH_COUNT; ++mode)
    {
        mode_setup(mode, mode == MATCH_CTF);
        edict_t *player = &g_edicts[1];
        player->client->loadout.ultimate = ULT_MEDIC;
        if (mode == MATCH_ZOMBIES)
        {
            player->client->deathmatch_round.infected = true;
            player->client->loadout.zombie_ultimate = ZULT_WINGS;
        }
        /* At ten game steps per second the HUD should advance exactly
         * once every twenty steps, then stay full without another cue. */
        for (int i = 1; i <= 2010; ++i)
        {
            level.framenum++;
            DM_LoadoutFrame(player);
            DM_LoadoutStats(player);
            assert(player->client->ps.stats[STAT_DM_CHARGE] == Q_min(i / 20, 100));
            assert(DM_UltimateReady(player) == (i >= 2000));
        }
        assert(DM_UltimateReady(player) && purchase_sounds[1] == 1);
        assert(!strcmp(model_names[purchase_sound_index[1]], "misc/ultimate_ready.wav"));
        assert(!purchase_sounds[2] && !purchase_sounds[3]);
    }
    puts("Two seconds per percent and one private Ultimate Ready cue in each multiplayer mode passed");
}

static void test_flags(void)
{
    edict_t *a = &g_edicts[1], *red = &g_edicts[3];
    short *stats = a->client->ps.stats;
    mode_setup(MATCH_CTF, true);
    match_cues = 0;
    mode_step(1);
    assert(stats[STAT_OBJECTIVE_A] == -500 && stats[STAT_OBJECTIVE_B] == 500);
    VectorSet(a->s.origin, 500, 0, 24);
    VectorSet(red->s.origin, -500, 0, 24);
    mode_step(1);
    assert(stats[STAT_OBJECTIVE] & 64);
    VectorSet(a->s.origin, -500, 0, 24);
    VectorSet(red->s.origin, 200, 0, 24);
    mode_step(1);
    assert(!a->client->resp.score); /* Our flag is missing. */
    DM_ModeDeath(red, a);
    red->health = 0;
    mode_step(1);
    assert((stats[STAT_OBJECTIVE] & 3) == FLAG_DROPPED);
    VectorSet(g_edicts[2].s.origin, 200, 0, 24);
    mode_step(1);
    assert(!match_cues); /* Returning our flag alone does not score. */
    mode_step(1);
    assert(a->client->resp.score == 1 && DM_TeamScore(PP_TEAM_GREEN) == 1);
    assert(match_cues == 1 && !strcmp(model_names[match_cue_index], "misc/flag_captured.wav"));
    VectorSet(a->s.origin, 500, 0, 24);
    mode_step(1);
    VectorSet(a->s.origin, -200, 0, 24);
    DM_ModeLeave(a);
    a->inuse = false;
    mode_step(200);
    assert(stats[STAT_OBJECTIVE_B] == 500 && !(stats[STAT_OBJECTIVE] & 12));
    assert(match_cues == 1);
    puts("Flag steals, blocked capture, return, scoring cue, disconnect and auto-return passed");
}

static void test_opening_and_round_cap(void)
{
    for (int mode = MATCH_SURVIVAL; mode <= MATCH_ZOMBIES; ++mode)
    {
        mode_setup(mode, mode == MATCH_SURVIVAL);
        gi.trace = pickup_trace;
        vec3_t starts[TEST_CLIENT_CAPACITY];
        for (int i = 1; i <= game.maxclients; ++i)
        {
            PutClientInServer(&g_edicts[i]);
            assert(g_edicts[i].client->ps.pmove.pm_type == PM_FREEZE);
            assert(g_edicts[i].s.origin[2] == 24 && g_edicts[i].client->ps.pmove.origin[2] == 24 * 8);
            VectorCopy(g_edicts[i].s.origin, starts[i-1]);
        }
        assert(DM_OpeningCountdown());
        mode_step(31);
        assert(!DM_OpeningCountdown());
        for (int i = 1; i <= game.maxclients; ++i)
        {
            edict_t *p = &g_edicts[i];
            assert(p->client->life_id == 1 && !p->s.event && VectorCompare(starts[i-1], p->s.origin));
            assert(p->client->ps.pmove.pm_type == PM_NORMAL);
            if (DM_IsZombie(p))
                assert(p->health == 125 && p->client->pers.weapon == FindItem("Claws"));
        }
        gi.cvar("sv_roundlimit", "0", 0)->value = 1;
        match_cues = 0;
        mode_step(1799);
        assert(!DM_RoundLimitHit());
        mode_step(1);
        assert(DM_RoundLimitHit() && !match_cues);
        gi.cvar("sv_roundlimit", "0", 0)->value = 0;
    }
    puts("Opening positions, first infection, round cap and draw counting passed");
}

static void test_mode_tuning(void)
{
    pp_rules_t saved = pp_rules;
    edict_t *a = &g_edicts[1], *b = &g_edicts[2], *c = &g_edicts[3];
    short *stats = a->client->ps.stats;
    int *rules = pp_rules.mode_values;

    rules[MR_DM_HEALTH] = 175;
    rules[MR_DM_HEAL] = 30;
    rules[MR_DM_PENALTY] = 0;
    rules[MR_DM_FRAG] = 3;
    rules[MR_DM_RESPAWN] = 6;
    mode_setup(MATCH_DEATHMATCH, true);
    assert(a->client->pers.health == 175);
    a->health = 80;
    test_round_kill(c, a, MOD_BLASTER);
    assert(a->health == 100 && c->client->respawn_time == level.time + 6);
    test_round_kill(b, a, MOD_BLASTER | MOD_FRIENDLY_FIRE);
    assert(a->client->resp.score == 3 && DM_TeamScore(PP_TEAM_GREEN) == 3);

    rules[MR_HILL_RADIUS] = 96;
    rules[MR_HILL_INTERVAL] = 2;
    rules[MR_HILL_POINTS] = 4;
    rules[MR_HILL_FRAG] = 0;
    mode_setup(MATCH_HILL, true);
    edict_t *gun = G_Spawn();
    gun->classname = "weapon_railgun";
    gun->item = FindItem("Sniper Rifle");
    VectorSet(gun->s.origin, 1000, 0, 24);
    VectorSet(a->s.origin, 1100, 0, 24);
    mode_step(1);
    assert(stats[STAT_OBJECTIVE_B+2] == 96 && !stats[STAT_OBJECTIVE_B+1]);
    test_round_kill(c, a, MOD_BLASTER);
    a->s.origin[0] = 1095;
    mode_step(19);
    assert(stats[STAT_OBJECTIVE_B+1] && !DM_TeamScore(PP_TEAM_GREEN));
    mode_step(1);
    assert(a->client->resp.score == 4 && DM_TeamScore(PP_TEAM_GREEN) == 4);
    gi.cvar("sv_hill_starts", "-1", 0)->value = 1;
    mode_step(1);
    assert(!stats[STAT_OBJECTIVE_B] && stats[STAT_OBJECTIVE_A] <= 500);
    gi.cvar("sv_hill_starts", "-1", 0)->value = -1;

    rules[MR_CTF_AWAY] = 1;
    rules[MR_CTF_RADIUS] = 80;
    rules[MR_CTF_RETURN] = 2;
    mode_setup(MATCH_CTF, true);
    VectorSet(a->s.origin, 430, 0, 24);
    VectorSet(c->s.origin, -500, 0, 24);
    mode_step(1);
    assert(stats[STAT_OBJECTIVE] & 64);
    assert(stats[STAT_CTF_RADIUS] == 80 && stats[STAT_OBJECTIVE] & CTF_HOME_TARGET);
    assert(stats[STAT_OBJECTIVE_B] == -500);
    DM_ModeStats(c);
    assert(c->client->ps.stats[STAT_OBJECTIVE_A] == 500);
    VectorSet(c->s.origin, 180, 0, 24);
    VectorSet(a->s.origin, -500, 0, 24);
    mode_step(1);
    assert(a->client->resp.score == 1 && (stats[STAT_OBJECTIVE] & 3) == FLAG_TAKEN);
    DM_ModeDeath(c, a);
    c->health = 0;
    mode_step(19);
    assert((stats[STAT_OBJECTIVE] & 3) == FLAG_DROPPED);
    mode_step(1);
    assert((stats[STAT_OBJECTIVE] & 3) == FLAG_HOME);

    rules[MR_SURVIVAL_HEALTH] = 160;
    rules[MR_SURVIVAL_SECONDS] = 15;
    rules[MR_SURVIVAL_BREAK] = 2;
    rules[MR_SURVIVAL_SWAP] = 0;
    rules[MR_SURVIVAL_TIEBREAK] = 1;
    mode_setup(MATCH_SURVIVAL, true);
    mode_step(31);
    assert(a->health == 160 && stats[STAT_OBJECTIVE_TIME] == 15);
    float start = a->s.origin[0];
    mode_step(150);
    assert(stats[STAT_OBJECTIVE_TIME] == 2 && DM_TeamScore(PP_TEAM_GREEN) == 1);
    mode_step(20);
    assert(stats[STAT_OBJECTIVE] == ROUND_LIVE && a->s.origin[0] == start);
    a->health = b->health = 80;
    mode_step(150);
    assert(!stats[STAT_OBJECTIVE_A+2]); /* Equal health draws. */

    rules[MR_ZOMBIE_COUNT] = 32;
    rules[MR_ZOMBIE_HEALTH] = 230;
    rules[MR_ZOMBIE_SPEED] = 155;
    rules[MR_ZOMBIE_JUMP] = 200;
    rules[MR_ZOMBIE_SECONDS] = 15;
    rules[MR_ZOMBIE_BREAK] = 1;
    mode_setup(MATCH_ZOMBIES, false);
    mode_step(31);
    assert(stats[STAT_OBJECTIVE_A] == 1 && stats[STAT_OBJECTIVE_TIME] == 15);
    assert(zombie_speed == 155 && zombie_jump == 200);
    int infected = 0;
    for (int i = 1; i <= game.maxclients; ++i)
    {
        edict_t *p = &g_edicts[i];
        if (!DM_IsZombie(p)) { assert(p->health == 100); continue; }
        ++infected;
        assert(p->health == 230 && p->max_health == 230 && p->client->pers.health == 230);
        DM_ModeStats(p);
        assert(p->client->ps.stats[STAT_OBJECTIVE_B+2] != 0);
    }
    assert(infected == 2);
    gi.cvar("sv_zombie_speed", "-1", 0)->value = 90;
    mode_step(150);
    assert(zombie_speed == 155 && stats[STAT_OBJECTIVE_TIME] == 1);
    mode_step(10);
    assert(zombie_speed == 90 && DM_ModeValue(MR_ZOMBIE_SPEED) == 90);
    gi.cvar("sv_zombie_speed", "-1", 0)->value = -1;
    pp_rules = saved;
    mode_setup(MATCH_DEATHMATCH, false);
    puts("Custom mode scoring, spawns, timers, objectives and zombie round overrides passed");
}

static void test_body_and_weapon_names(void)
{
    static cvar_t gravity = {.value = 800};
    mode_setup(MATCH_DEATHMATCH, false);
    edict_t *p = &g_edicts[1], *attacker = &g_edicts[2];
    static const struct { int mod; const char *name; } weapons[] = {
        {MOD_BLASTER, "Pistol"}, {MOD_SMG, "SMG"}, {MOD_MACHINEGUN, "Rifle"},
        {MOD_CHAINGUN, "Heavy Machinegun"}, {MOD_RAILGUN, "Sniper Rifle"},
        {MOD_SSHOTGUN, "Double Barrel Shotgun"}, {MOD_FLAME_SPLASH, "M1 Flamethrower"},
        {MOD_MORTAR, "Mortar Cannon"}, {MOD_G_SPLASH, "Grenade Launcher"},
        {MOD_R_SPLASH, "Rocket Launcher"}, {MOD_AIR_SUPPORT, "Air Support"}
    };
    for (int i = 0; i < ARRLEN(weapons); ++i)
    {
        meansOfDeath = weapons[i].mod;
        ClientObituary(p, attacker, attacker);
        assert(strstr(last_broadcast, weapons[i].name));
        if (weapons[i].mod == MOD_R_SPLASH || weapons[i].mod == MOD_G_SPLASH ||
            weapons[i].mod == MOD_MORTAR || weapons[i].mod == MOD_AIR_SUPPORT)
        {
            ClientObituary(p, p, p);
            assert(strstr(last_broadcast, weapons[i].name));
        }
    }
    gi.trace = pickup_trace;
    sv_gravity = &gravity;
    edict_t *body = &g_edicts[game.maxclients+1];
    body->groundentity = g_edicts;
    p->s.modelindex = 255;
    p->client->anim_priority = ANIM_DEATH;
    p->client->anim_end = 197;
    p->mins[2] = -24;
    p->s.origin[2] = 240;
    p->velocity[2] = -20;
    CopyToBodyQue(p);
    assert(!body->groundentity && body->velocity[2] == -20 && body->s.frame == 197);
    assert(body->maxs[0] < 10);
    for (int i = 0; i < 100 && !body->groundentity; ++i) G_RunEntity(body);
    assert(body->groundentity && body->s.origin[2] == 24);
    float top = body->s.origin[2] + body->maxs[2];
    ThrowClientHead(body, 60);
    assert(!body->groundentity && body->clipmask == MASK_SOLID);
    assert(body->s.origin[2] + body->maxs[2] <= top);
    for (int i = 0; i < 200 && !body->groundentity; ++i) G_RunEntity(body);
    assert(body->groundentity && body->s.origin[2] == 4 && body->s.origin[2] + body->mins[2] == 0);
    ThrowClientHead(p, 60);
    p->s.effects = 0;
    CopyToBodyQue(p);
    ++body;
    assert(!body->groundentity && body->movetype == MOVETYPE_BOUNCE);
    for (int i = 0; i < 200 && !body->groundentity; ++i) G_RunEntity(body);
    assert(body->groundentity && body->s.origin[2] == 4 && body->s.origin[2] + body->mins[2] == 0);
    puts("Weapon names and airborne recycled bodies and parts settle on the floor");
}

static void zombie_write_vec(vec3_t point) { (void)point; }

static trace_t zombie_ramp(vec3_t start, vec3_t mins, vec3_t maxs,
                           vec3_t end, edict_t *pass, int mask)
{
    trace_t tr = {.ent = world, .fraction = .5f};
    VectorSet(tr.plane.normal, .6f, 0, .8f);
    VectorCopy(start, tr.endpos);
    tr.endpos[2] -= 32;
    return tr;
}

static void zombie_shop_pmove(pmove_t *pm)
{
    assert(!pm->cmd.forwardmove && !pm->cmd.sidemove && !pm->cmd.upmove && !pm->cmd.buttons);
}

static void test_match_shops(void)
{
    for (int mode = 0; mode < MATCH_COUNT; ++mode)
    {
        for (int teams = 0; teams <= 1; ++teams)
        {
            if ((mode == MATCH_CTF && !teams) || (mode == MATCH_ZOMBIES && teams)) continue;
            mode_setup(mode, teams);
            edict_t *p = g_edicts + 1;
            gclient_t *cl = p->client;
            cl->quartermaster.progress.sprues = 500;
            G_SetStats(p);
            assert(QM_CanShopLive(p) && PP_MatchShopAvailable(cl->ps.stats));
            QM_Shortcut(p, "open");
            QM_RespawnShopFrame(p);
            G_SetStats(p);
            assert(cl->respawn_shop && (cl->ps.stats[STAT_LAYOUTS] & LAYOUT_QUARTERMASTER));
            assert(!PP_MatchShopAvailable(cl->ps.stats));
            assert(strstr(layouts[1], "qmperks") && strstr(layouts[1], "qmlive") && strstr(layouts[1], "Close"));
            assert(!!strstr(layouts[1], "MUTATE") == (mode == MATCH_ZOMBIES));
            QM_Shortcut(p, "select");
            QM_Shortcut(p, "2");
            QM_Shortcut(p, "select");
            QM_Shortcut(p, "3");
            QM_Shortcut(p, "select");
            QM_Shortcut(p, "close");
            assert(!cl->respawn_shop && cl->gear_deferred && p->health == 100);
            assert(cl->loadout.perks && cl->loadout.ultimate && cl->quartermaster.progress.tier[QM_HEALTH]);
            assert(!DM_HasPerk(p, QM_PerkForRow(0)) && !DM_LifeLoadout(cl)->ultimate);
            PutClientInServer(p);
            assert(!cl->gear_deferred && p->health == 105 && DM_HasPerk(p, QM_PerkForRow(0)));
            assert(DM_LifeLoadout(cl)->ultimate == ULT_RESUPPLY);
        }
    }
    puts("Live shopping and next-spawn gear passed in every competitive mode and team setting");
}

static void test_zombie_shop(void)
{
    mode_setup(MATCH_ZOMBIES, false);
    edict_t *opening = g_edicts + 1;
    mode_step(1);
    assert(DM_OpeningCountdown() && QM_CanShopLive(opening));
    QM_Shortcut(opening, "open");
    QM_Shortcut(opening, "5");
    ClientBeginServerFrame(opening);
    assert(strstr(layouts[1], "qmzults") && strstr(layouts[1], "qmrules 95 "));
    QM_Shortcut(opening, "close");
    mode_step(30);
    edict_t *p = NULL, *survivor = NULL;
    for (int i = 1; i <= game.maxclients; ++i)
        if (DM_IsZombie(&g_edicts[i])) p = &g_edicts[i];
        else survivor = &g_edicts[i];
    assert(p && survivor);
    gclient_t *cl = p->client;
    int slot = p - g_edicts;
    /* A non-bot's strike sight must not clear the shared HUD word. */
    cl->claw_windup = 501;
    G_SetStats(p);
    assert(cl->ps.stats[STAT_CLIMBING_CLAW] == -6);
    cl->claw_windup = 0;
    cl->grapple_ready = level.time + 9.5f;
    G_SetStats(p);
    assert(cl->ps.stats[STAT_CLIMBING_CLAW] == 95);
    cl->loadout.mutations = 1u << MUT_TENTACLES;
    G_SetStats(p);
    assert(!cl->ps.stats[STAT_CLIMBING_CLAW]);
    cl->loadout.mutations = 0;
    cl->grapple_ready = 0;
    cl->quartermaster.progress.sprues = 500;
    cl->loadout.zombie_ultimate = ZULT_RAGE;
    cl->deathmatch_round.zombie_active = ZULT_RAGE;
    cl->deathmatch_round.ultimate_end = level.framenum + 100;
    G_SetStats(p);
    assert(PP_MatchShopAvailable(cl->ps.stats) && !QM_CanShopDead(p));
    gclient_t *human = survivor->client;
    human->quartermaster.progress.sprues = 500;
    human->loadout.ultimate = ULT_MEDIC;
    human->deathmatch_round.ultimate_end = level.framenum + 100;
    G_SetStats(survivor);
    assert(PP_MatchShopAvailable(human->ps.stats));
    QM_Shortcut(survivor, "open");
    assert(human->respawn_shop && human->quartermaster.page == QM_PAGE_PERKS);
    QM_Shortcut(survivor, "select");
    QM_Shortcut(survivor, "2");
    QM_Shortcut(survivor, "select");
    QM_Shortcut(survivor, "4");
    QM_Shortcut(survivor, "select");
    QM_Shortcut(survivor, "close");
    assert(human->loadout.perks && human->loadout.ultimate != ULT_MEDIC);
    assert(human->loadout.mutations == (1u << MUT_LUNGE));
    assert(!DM_HasPerk(survivor, QM_PerkForRow(0)) && DM_UltimateActive(survivor, ULT_MEDIC));
    QM_Shortcut(survivor, "open");
    G_SetStats(survivor);
    assert(!human->ps.stats[STAT_DM_PERKS] && human->ps.stats[STAT_DM_ULTIMATE] == ULT_MEDIC);
    QM_Shortcut(survivor, "close");
    p->svflags |= SVF_BOT;
    assert(!QM_CanShopLive(p));
    p->svflags &= ~SVF_BOT;

    QM_Shortcut(p, "open");
    ClientBeginServerFrame(p);
    G_SetStats(p);
    assert(cl->respawn_shop && cl->quartermaster.page == QM_PAGE_MUTATIONS);
    assert((cl->ps.stats[STAT_LAYOUTS] & LAYOUT_QUARTERMASTER) && p->takedamage);
    assert(strstr(layouts[slot], "qmmuts") && strstr(layouts[slot], "qmlive") &&
        strstr(layouts[slot], "Close") && !strstr(layouts[slot], "Players ready"));
    gi.Pmove = zombie_shop_pmove;
    shop_input(p, 0, 0, BUTTON_ATTACK); /* Ignore a held opener. */
    assert(cl->quartermaster.progress.sprues == 500);
    shop_input(p, -200, 0, 0);
    shop_input(p, 0, 0, BUTTON_ATTACK);
    assert(cl->loadout.mutations == (1u << MUT_LEAP) && !Z_HasMutation(p, MUT_LEAP));
    QM_Shortcut(p, "2");
    QM_Shortcut(p, "select");
    assert(cl->loadout.ultimate && Z_Active(p, ZULT_RAGE));
    int balance = cl->quartermaster.progress.sprues;
    QM_Shortcut(p, "5");
    QM_Shortcut(p, "down");
    QM_Shortcut(p, "select");
    ClientBeginServerFrame(p);
    assert(strstr(layouts[slot], "qmzults") && cl->loadout.zombie_ultimate == ZULT_VOMIT);
    assert(Z_Active(p, ZULT_RAGE) && cl->quartermaster.progress.sprues == balance - 125);
    QM_Shortcut(p, "6");
    assert(cl->quartermaster.page == QM_PAGE_ZOMBIE_UPGRADES);
    QM_Shortcut(p, "select");
    assert(cl->loadout.zombie_tier[0] == 1 && !QM_ZombieBonus(cl, QM_THICK_SKIN));
    QM_Shortcut(p, "close");
    G_SetStats(p);
    assert(!cl->respawn_shop && !cl->showscores && !cl->latched_buttons);
    assert(!cl->ps.stats[STAT_DM_PERKS] && cl->ps.stats[STAT_DM_ULTIMATE] == ZULT_RAGE);
    QM_Shortcut(p, "open");
    assert(!Z_HasMutation(p, MUT_LEAP));
    p->health = 0;
    player_die(p, survivor, survivor, 10, vec3_origin);
    level.time += 2;
    ClientBeginServerFrame(p);
    G_SetStats(p);
    assert(QM_CanShopDead(p) && cl->respawn_shop && p->deadflag && !cl->showscores);
    assert(strstr(layouts[slot], "qmspawn") && strstr(layouts[slot], "Respawn"));
    QM_Shortcut(p, "spawn");
    ClientBeginServerFrame(p);
    assert(!p->deadflag && !cl->respawn_shop && Z_HasMutation(p, MUT_LEAP));
    assert(p->max_health == DM_ModeValue(MR_ZOMBIE_HEALTH) + 5);
    DM_LoadoutStats(p);
    assert(cl->ps.stats[STAT_DM_ULTIMATE] == ZULT_VOMIT);

    /* Conversion offers both zombie tabs before the automatic respawn. */
    survivor->health = 0;
    player_die(survivor, p, p, 10, vec3_origin);
    assert(DM_IsZombie(survivor) && QM_CanShopDead(survivor));
    QM_Shortcut(survivor, "open");
    level.time += 2;
    ClientBeginServerFrame(survivor);
    assert(survivor->deadflag && survivor->client->respawn_shop);
    QM_Shortcut(survivor, "close");
    ClientBeginServerFrame(survivor);
    assert(!survivor->deadflag && Z_HasMutation(survivor, MUT_LUNGE));
    pp_rules.mutations_enabled = pp_rules.zombie_ultimates_enabled = 0;
    assert(QM_CanShopLive(p));
    QM_Shortcut(p, "open");
    assert(cl->quartermaster.page == QM_PAGE_PERKS);
    QM_Shortcut(p, "close");
    pp_rules.zombie_ultimates_enabled = 1;
    QM_Shortcut(p, "open");
    assert(cl->quartermaster.page == QM_PAGE_ZOMBIE_ULTIMATES);
    QM_Shortcut(p, "close");
    pp_rules.mutations_enabled = 1;
    gi.Pmove = dead_pmove;
    puts("Zombie Quartermaster live, conversion, deferred kit, death and automatic respawn passed");
}

static char *quick_grenade_argv(int index)
{
    return index == 0 ? "quickgrenade" : "";
}

static vec3_t rock_hit_position, rock_hit_direction;
static void rock_position(vec3_t point) { VectorCopy(point, rock_hit_position); }
static void rock_direction(vec3_t dir) { VectorCopy(dir, rock_hit_direction); }
static void rock_multicast(vec3_t origin, multicast_t to)
{
    assert(to == MULTICAST_PVS && VectorCompare(origin, rock_hit_position));
    assert(message_count == 4 && message_bytes[0] == svc_temp_entity);
    assert(message_bytes[1] == TE_SPLASH && message_bytes[2] > 0 && message_bytes[3] == SPLASH_BOULDER);
    message_count = 0;
}

static void test_zombie_combat(void)
{
    mode_setup(MATCH_ZOMBIES, false);
    mode_step(31);
    edict_t *p = &g_edicts[1], *survivor = &g_edicts[2];
    if (!DM_IsZombie(p)) p = DM_IsZombie(survivor) ? survivor : &g_edicts[3];
    if (survivor == p) survivor = &g_edicts[1];
    gclient_t *cl = p->client;
    deathmatch_round_t *r = &cl->deathmatch_round;
    dm_loadout_t *kit = &cl->loadout;
    skill = &zero;
    gi.WritePosition = gi.WriteDir = zombie_write_vec;
    gi.multicast = multicast;
    kit->mutations = (1u << MUT_CARAPACE) | (1u << MUT_VOLATILE_SPORES);
    kit->zombie_ultimate = ZULT_MONSTROSITY;
    kit->ultimate = ULT_MEDIC;
    PutClientInServer(p);
    assert(p->health == 125 && cl->pers.inventory[ITEM_INDEX(FindItem("Jacket Armor"))] == 50);
    assert(!cl->pers.inventory[ITEM_INDEX(FindItem("Knife"))] && !p->s.modelindex2);
    assert(!DM_DeathDropAllowed(cl->pers.weapon));
    int before_drop = globals.num_edicts;
    TossClientWeapon(p);
    assert(globals.num_edicts == before_drop);
    assert(!cl->pers.inventory[ITEM_INDEX(FindItem("Grappling Hook"))] && r->spores == 1);
    DM_LoadoutStats(p);
    assert(cl->ps.stats[STAT_DM_PERKS] == kit->mutations);
    assert(cl->ps.stats[STAT_DM_ULTIMATE] == ZULT_MONSTROSITY);
    assert(Z_Throw(p) && !r->spores && !Z_Throw(p));
    edict_t *spore = G_Find(NULL, FOFS(classname), "volatile_spore");
    assert(spore && spore->movetype == MOVETYPE_BOUNCE);
    spore->touch(spore, world, NULL, NULL);
    assert(spore->inuse);
    mode_step(8);
    assert(!Z_Throw(p) && !r->spores);
    VectorSet(spore->s.origin, 120, 180, 40);
    VectorSet(survivor->s.origin, 120, 180, 40);
    survivor->health = 400;
    survivor->client->spawn_protect_framenum = 0;
    spore->touch(spore, survivor, NULL, NULL);
    assert(!spore->inuse && survivor->health == 285);
    Z_ClearProjectiles(p);
    assert(!G_Find(NULL, FOFS(classname), "volatile_spore"));
    mode_step(10);
    assert(!Z_Throw(p));
    r->ultimate_charge = DM_CHARGE_FULL;
    p->health = 88;
    DM_UseUltimate(p);
    DM_LoadoutStats(p);
    assert(Z_Active(p, ZULT_MONSTROSITY) && !DM_UltimateActive(p, ULT_MEDIC));
    assert(cl->ps.stats[STAT_DM_CHARGE] == -60 && !r->ultimate_charge);
    assert(p->health == 600 && p->max_health == 600 && Z_Throw(p));
    assert(!strcmp(model_names[cl->ps.gunindex], "models/zombie/fists.md2"));
    edict_t *rock = G_Find(NULL, FOFS(classname), "zombie_boulder");
    assert(rock && rock->gravity == .5f && !Z_Throw(p));
    VectorCopy(survivor->s.origin, rock->s.origin);
    /* Halfway out to the 150-unit blast radius, a second target takes half damage. */
    edict_t *nearby = G_Spawn();
    nearby->takedamage = DAMAGE_YES;
    nearby->health = 300;
    VectorCopy(rock->s.origin, nearby->s.origin);
    nearby->s.origin[0] += 75;
    rock->touch(rock, survivor, NULL, NULL);
    assert(!rock->inuse && survivor->health == 45 && nearby->health == 180);
    G_FreeEdict(nearby);
    /* Quick Grenade refills every 2.4 s even with no spores left. */
    char *(*saved_argv)(int) = gi.argv;
    gi.argv = quick_grenade_argv;
    for (int repeat = 0; repeat < 2; ++repeat)
    {
        mode_step(23);
        G_SetStats(p);
        assert(!cl->ps.stats[STAT_GRENADES]);
        ClientCommand(p);
        assert(!G_Find(NULL, FOFS(classname), "zombie_boulder"));
        mode_step(1);
        G_SetStats(p);
        assert(cl->ps.stats[STAT_GRENADES] == 1);
        ClientCommand(p);
        rock = G_Find(NULL, FOFS(classname), "zombie_boulder");
        assert(rock && rock->owner == p && rock->style == MOD_BOULDER && !r->spores);
        assert(p->s.frame == 199 && cl->anim_end == 205 && cl->ps.gunframe == 19);
        /* Isolate the impact message from the damage effects above. */
        vec3_t hit = {1800, 1200, 500 + repeat}, up = {0, 0, 1};
        cplane_t wall = {.normal = {-1, 0, 0}};
        VectorCopy(hit, rock->s.origin);
        gi.WritePosition = rock_position;
        gi.WriteDir = rock_direction;
        gi.multicast = rock_multicast;
        rock->touch(rock, world, repeat ? NULL : &wall, NULL);
        assert(!rock->inuse && !message_count && VectorCompare(hit, rock_hit_position));
        assert(VectorCompare(rock_hit_direction, repeat ? up : wall.normal));
        gi.WritePosition = gi.WriteDir = zombie_write_vec;
        gi.multicast = multicast;
    }
    gi.argv = saved_argv;
    level.framenum = r->ultimate_end;
    DM_LoadoutFrame(p);
    assert(!Z_Active(p, ZULT_MONSTROSITY) && p->health == 88 && p->max_health == 125);
    assert(!cl->ps.gunframe && p->s.frame < 198 && !strcmp(model_names[cl->ps.gunindex], "models/zombie/claws.md2"));

    kit->mutations = (1u << MUT_FEAST) | (1u << MUT_TOXIC_FUMES);
    VectorCopy(survivor->s.origin, p->s.origin);
    p->s.origin[0] += 64;
    p->health = 40;
    level.framenum += 5 - level.framenum % 5;
    DM_LoadoutFrame(p);
    assert(survivor->health == 39 && p->health == 40);
    gi.trace = pickup_trace;
    block_pickup_trace = true;
    DM_LoadoutFrame(p);
    assert(survivor->health == 39);
    block_pickup_trace = false;
    gi.trace = clear_spawn_trace;
    DM_RewardFrag(p, survivor);
    assert(p->health == 90);
    DM_RewardFrag(p, survivor);
    assert(p->health == 125);

    kit->mutations = (1u << MUT_LEAP) | (1u << MUT_LUNGE);
    survivor->health = 500;
    cl->ps.pmove.pm_flags = PMF_ON_GROUND;
    G_SetStats(p);
    assert(cl->ps.stats[STAT_LEAP] == LEAP_READY && !cl->ps.stats[STAT_LUNGE]);
    pmove_t contact = {.numtouch = 2, .touchents = {survivor, survivor}};
    Z_MoveContacts(p, &contact);
    assert(survivor->health == 500); /* No passive damage on a walk or fall. */
    contact.leap_started = true;
    Z_MoveContacts(p, &contact);
    G_SetStats(p);
    assert(cl->ps.stats[STAT_LEAP] == LEAP_ACTIVE);
    assert(survivor->health == 455 && meansOfDeath == MOD_LEAP);
    edict_t *second = g_edicts + 1;
    while (second == p || second == survivor) ++second;
    second->health = 100;
    second->client->spawn_protect_framenum = level.framenum + 1;
    pmove_t bump = {.numtouch = 1, .touchents = {p}};
    Z_MoveContacts(second, &bump);
    assert(second->health == 100);
    second->client->spawn_protect_framenum = 0;
    kit->zombie_tier[QM_SHARP_CLAWS - QM_THICK_SKIN] = 5;
    Z_MoveContacts(second, &bump);
    kit->zombie_tier[QM_SHARP_CLAWS - QM_THICK_SKIN] = 0;
    Z_MoveContacts(second, &bump);
    assert(second->health == 50);
    contact.leap_started = false;
    contact.groundentity = survivor;
    Z_MoveContacts(p, &contact);
    assert(survivor->health == 455 && !cl->leaping);
    contact.leap_started = true;
    Z_MoveContacts(p, &contact);
    assert(survivor->health == 410 && !cl->leaping);
    cl->ps.pmove.pm_flags = PMF_ON_GROUND | PMF_JUMP_HELD;
    G_SetStats(p);
    assert(cl->ps.stats[STAT_LEAP] == LEAP_RELEASE);
    VectorClear(cl->v_angle);
    VectorClear(p->velocity);
    cl->buttons = BUTTON_ATTACK;
    Weapon_Claws(p);
    assert(!p->velocity[0]);
    G_SetStats(p);
    assert(cl->ps.stats[STAT_LUNGE] == -3);
    level.framenum += 3;
    Weapon_Claws(p);
    assert(p->velocity[0] > 700 && r->lunge_frame > level.framenum);
    /* The survivor moved into the side of the dash after the aimed trace missed. */
    pmove_t reverse = {.numtouch = 1, .touchents = {p}};
    Z_MoveContacts(survivor, &reverse);
    Z_MoveContacts(survivor, &reverse);
    assert(survivor->health == 320 && meansOfDeath == MOD_LUNGE && !r->lunge_frame);
    G_SetStats(p);
    assert(cl->ps.stats[STAT_LUNGE] == 13);
    level.framenum += 12;
    G_SetStats(p);
    assert(cl->ps.stats[STAT_LUNGE] == 1);
    ++level.framenum;
    G_SetStats(p);
    assert(!cl->ps.stats[STAT_LUNGE]);
    survivor->health = 39;
    cl->buttons = 0;
    level.framenum += 7;
    kit->mutations = 0;
    for (int id = ZULT_VOMIT; id <= ZULT_WINGS; ++id)
    {
        kit->zombie_ultimate = id;
        r->ultimate_charge = DM_CHARGE_FULL;
        DM_UseUltimate(p);
        assert(Z_Active(p, id) && r->ultimate_end == level.framenum + (id == ZULT_VOMIT ? 50 : 300));
        DM_LoadoutFrame(p);
        if (id == ZULT_VOMIT)
        {
            edict_t *flame = G_Find(NULL, FOFS(classname), "flame");
            assert(flame && flame->style == MOD_VOMIT && flame->dmg == 25);
            assert(!strcmp(model_names[flame->s.modelindex], "sprites/z_vomit.sp2"));
            /* Exercise the same probabilistic ignition as the flamethrower
             * for a full five-second stream, against a sloping floor. */
            gi.trace = zombie_ramp;
            edict_t *pool = NULL;
            for (int tick = 0; tick < 50; ++tick)
            {
                if (tick)
                {
                    ++level.framenum;
                    DM_LoadoutFrame(p);
                    flame = G_Find(NULL, FOFS(classname), "flame");
                    assert(flame);
                }
                flame->touch(flame, world, NULL, NULL);
                pool = G_Find(NULL, FOFS(classname), "fire_puddle");
                if (pool) break;
            }
            assert(pool && pool->style == MOD_VOMIT && (pool->s.renderfx & RF_ORIENTED_SPRITE));
            vec3_t forward, right;
            AngleVectors(pool->s.angles, forward, right, NULL);
            assert(fabsf(.6f * forward[0] + .8f * forward[2]) < .02f);
            assert(fabsf(.6f * right[0] + .8f * right[2]) < .02f);
            gi.trace = clear_spawn_trace;
            Z_ClearProjectiles(p);
        }
        level.framenum = r->ultimate_end;
        DM_LoadoutFrame(p);
        assert(!Z_Active(p, id) && !cl->weapon_sound);
    }
    kit->zombie_ultimate = ZULT_QUANTUM_TUNNELING;
    for (int blocked = 0; blocked < 2; ++blocked)
    {
        r->ultimate_charge = DM_CHARGE_FULL;
        DM_UseUltimate(p);
        edict_t *shot = G_Find(NULL, FOFS(classname), "quantum_spore");
        assert(shot && shot->movetype == MOVETYPE_FLYMISSILE);
        VectorSet(shot->s.origin, 400 + 100 * blocked, 0, 32);
        cplane_t wall = {.normal = {-1, 0, 0}};
        gi.trace = pickup_trace;
        block_pickup_trace = blocked;
        shot->touch(shot, world, &wall, NULL);
        assert(!shot->inuse && p->s.origin[0] == 383 && p->s.event == EV_PLAYER_TELEPORT);
        block_pickup_trace = false;
    }
    kit->mutations = 1u << MUT_BLOAT;
    survivor->health = 400;
    VectorCopy(p->s.origin, survivor->s.origin);
    p->health = 0;
    meansOfDeath = MOD_SMG;
    DM_RecordDeath(p);
    assert(survivor->health == 240 && meansOfDeath == MOD_SMG);
    puts("Zombie spawn, charges, lunge, healing, cover, bloat, projectiles and all six ultimates passed");
}

static void test_zombie_attack_poses(void)
{
    mode_setup(MATCH_ZOMBIES, false);
    mode_step(31);
    edict_t *p = NULL;
    for (int i = 1; i <= game.maxclients; ++i)
        if (DM_IsZombie(&g_edicts[i])) p = &g_edicts[i];
    assert(p);
    gclient_t *cl = p->client;
    const int forms[] = {ZULT_NONE, ZULT_RAGE, ZULT_MONSTROSITY};
    const int cuts[] = {214, 46, 206}, punches[] = {46, 206, 214};
    for (int form = 0; form < 3; ++form)
    {
        PutClientInServer(p);
        cl->loadout.mutations = 0;
        if (forms[form] != ZULT_NONE)
        {
            cl->loadout.zombie_ultimate = forms[form];
            cl->deathmatch_round.ultimate_charge = DM_CHARGE_FULL;
            DM_UseUltimate(p);
            assert(Z_Active(p, forms[form]));
        }
        /* Hold fire for two full cycles. Check what the server actually
         * sends, including the contact key of each accelerated attack. */
        cl->buttons = BUTTON_ATTACK;
        int step = forms[form] == ZULT_RAGE ? 2 : 1;
        for (int i = 0; i < 6; ++i)
        {
            int swing = i % 3;
            int base = forms[form] == ZULT_MONSTROSITY ? punches[swing] : cuts[swing];
            for (int pose = 1; pose <= 5; pose += step)
            {
                mode_step(1);
                ClientBeginServerFrame(p);
                ClientEndServerFrame(p);
                ClientSubFrame(p);
                assert(cl->ps.gunframe == swing * 6 + pose);
                assert(p->s.frame == base + pose);
            }
        }
        cl->buttons = 0;
    }
    assert(Z_Throw(p));
    for (int pose = 1; pose <= 6; ++pose)
    {
        mode_step(1);
        ClientBeginServerFrame(p);
        ClientEndServerFrame(p);
        assert(cl->ps.gunframe == 18 + pose && p->s.frame == 198 + pose);
    }
    mode_step(1);
    ClientBeginServerFrame(p);
    ClientEndServerFrame(p);
    assert(!cl->ps.gunframe && p->s.frame == 205);
    Z_ClearProjectiles(p);
    puts("Zombie cuts, Rage, punches and rock throws match in both views");
}

static trace_t low_ceiling(vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end, edict_t *pass, int mask)
{
    trace_t trace = {.fraction = 5 / 22.0f, .ent = world};
    VectorCopy(start, trace.endpos);
    trace.endpos[2] += 5;
    return trace;
}

void SV_CalcViewOffset(edict_t *ent);
static void test_zombie_death_poses(void)
{
    mode_setup(MATCH_ZOMBIES, false);
    mode_step(31);
    edict_t *p = NULL, *survivor = NULL;
    for (int i = 1; i <= game.maxclients; ++i)
        if (DM_IsZombie(&g_edicts[i])) p = &g_edicts[i];
        else survivor = &g_edicts[i];
    assert(p && survivor);
    gclient_t *cl = p->client;
    /* Three standing falls and one crouching fall per body. */
    for (int death = 0; death < 8; ++death)
    {
        qboolean monster = death < 4;
        PutClientInServer(p);
        if (monster)
        {
            cl->loadout.zombie_ultimate = ZULT_MONSTROSITY;
            cl->deathmatch_round.ultimate_charge = DM_CHARGE_FULL;
            DM_UseUltimate(p);
        }
        if (death % 4 == 3) cl->ps.pmove.pm_flags |= PMF_DUCKED;
        assert(Z_Active(p, ZULT_MONSTROSITY) == monster);
        cl->v_angle[PITCH] = 72;
        p->health = 0;
        player_die(p, survivor, survivor, 10, vec3_origin);
        assert(!Z_Active(p, ZULT_MONSTROSITY) && cl->anim_priority == ANIM_DEATH);
        int form = RF_PP_INFECTED | (monster ? RF_PP_MONSTER : 0);
        int first = p->s.frame + 1;
        ClientSubFrame(p);
        ClientSubFrame(p);
        assert(p->s.frame == first);
        for (int i = 0; i < 9; ++i)
        {
            int next = Q_min(p->s.frame + 1, cl->anim_end);
            ClientEndServerFrame(p);
            ClientSubFrame(p);
            assert(p->s.frame == next && p->s.modelindex == 255);
            assert((p->s.renderfx & (RF_PP_INFECTED | RF_PP_MONSTER)) == form);
            assert(!p->s.angles[PITCH] && !p->s.angles[ROLL]);
            /* The dead look at the killer from standing height. */
            assert(!cl->ps.viewangles[PITCH] && !cl->ps.viewangles[ROLL] && cl->ps.viewangles[YAW] == cl->killer_yaw);
            assert(cl->ps.viewoffset[2] == 22);
        }
        /* Not through a ceiling, and in the campaign as before. */
        trace_t (*open)(vec3_t, vec3_t, vec3_t, vec3_t, edict_t *, int) = gi.trace;
        gi.trace = low_ceiling;
        ClientEndServerFrame(p);
        assert(cl->ps.viewoffset[2] == 5);
        gi.trace = open;
        cvar_t coop_game = {.value = 0}, *match = deathmatch;
        deathmatch = &coop_game;
        SV_CalcViewOffset(p);
        assert(cl->ps.viewangles[ROLL] == 40 && cl->ps.viewangles[PITCH] == -15 && cl->ps.viewoffset[2] == p->viewheight);
        deathmatch = match;
        edict_t *body = &g_edicts[game.maxclients + level.body_que + 1];
        CopyToBodyQue(p);
        assert(body->s.frame == cl->anim_end && body->s.renderfx == p->s.renderfx);
    }
    puts("Monstrosity and zombie retain all four death animations through the body queue");
}

static void test_round_modes(void)
{
    edict_t *a = &g_edicts[1], *b = &g_edicts[2], *c = &g_edicts[3];
    short *stats = a->client->ps.stats;
    mode_setup(MATCH_SURVIVAL, true);
    match_cues = 0;
    mode_step(31);
    assert(stats[STAT_OBJECTIVE] == ROUND_LIVE);
    assert(a->s.origin[0] == b->s.origin[0] && a->s.origin[0] != c->s.origin[0]);
    b->health = 0;
    b->deadflag = DEAD_DEAD;
    mode_step(1);
    assert(!DM_TeamScore(PP_TEAM_GREEN));
    /* Eliminated players can prepare the next round without respawning. */
    G_SetStats(b);
    assert(PP_MatchShopAvailable(b->client->ps.stats) && QM_CanShopDead(b));
    assert(!(b->client->ps.stats[STAT_LAYOUTS] & LAYOUT_RESPAWN_SHOP));
    QM_Shortcut(b, "open");
    ClientBeginServerFrame(b);
    assert(strstr(layouts[2], "Close") && !strstr(layouts[2], "Respawn"));
    QM_Shortcut(b, "spawn");
    ClientBeginServerFrame(b);
    assert(b->deadflag && !b->client->respawn_shop && !b->client->latched_buttons);
    QM_Shortcut(b, "open");
    b->client->quartermaster.progress.sprues = 500;
    QM_Shortcut(b, "select");
    c->health = 0;
    mode_step(1);
    assert(DM_TeamScore(PP_TEAM_GREEN) == 1 && b->client->resp.score == 1);
    assert(stats[STAT_OBJECTIVE_A+2] == PP_TEAM_GREEN && stats[STAT_OBJECTIVE_TIME] == 4);
    assert(match_cues == 1 && !strcmp(model_names[match_cue_index], "misc/round_win.wav"));
    mode_step(39);
    assert(stats[STAT_OBJECTIVE] == ROUND_OVER && stats[STAT_OBJECTIVE_TIME] == 1 && match_cues == 1);
    mode_step(1);
    assert(stats[STAT_OBJECTIVE] == ROUND_LIVE);
    assert(!b->deadflag && b->health > 0 && DM_TeamScore(PP_TEAM_GREEN) == 1);
    assert(!b->client->respawn_shop && DM_HasPerk(b, QM_PerkForRow(0)));
    mode_setup(MATCH_SURVIVAL, false);
    mode_step(31);
    DM_ModeLeave(b);
    assert(DM_WaitForRound(b));
    c->health = 0;
    mode_step(1);
    assert(stats[STAT_OBJECTIVE] == ROUND_OVER && a->client->resp.score == 1);
    mode_setup(MATCH_ZOMBIES, false);
    mode_step(31);
    edict_t *z = NULL, *human = NULL, *other = NULL;
    for (int i = 1; i <= 3; ++i)
    {
        if (g_edicts[i].client->deathmatch_round.infected) z = &g_edicts[i];
        else if (!human) human = &g_edicts[i];
        else other = &g_edicts[i];
    }
    assert(z && human && other && OnSameTeam(human, other) && !OnSameTeam(human, z));
    gitem_t *claws = FindItem("Claws");
    assert(z->health == 125 && z->max_health == 125 && z->client->pers.weapon == claws);
    for (int i = 1; i < game.num_items; ++i)
        assert(z->client->pers.inventory[i] == (i == ITEM_INDEX(claws)));
    assert(!DM_CanPickup(z, FindItem("Shotgun")) && !DM_CanPickup(z, FindItem("Grenades")));
    assert(DM_CanPickup(human, FindItem("Shotgun")));
    assert(strstr(player_skins[z - g_edicts - 1], "\\soldier/gray"));
    assert(!strstr(player_skins[human - g_edicts - 1], "\\soldier/gray"));
    z->health = 1;
    PutClientInServer(z);
    assert(z->health == 125 && z->client->pers.weapon == claws);
    test_round_kill(human, z, MOD_CLAWS);
    assert(z->client->deathmatch_round.infections == 1);
    assert(DM_FragSprues(z, other) == 10 && DM_FragSprues(other, z) == 5);
    assert(z->client->resp.score == 1);
    assert(OnSameTeam(human, z));
    PutClientInServer(human);
    assert(human->health == 125 && human->max_health == 125 && human->client->pers.weapon == claws);
    assert(strstr(player_skins[human - g_edicts - 1], "\\soldier/gray"));
    human->client->loadout.perks = 1 << PERK_GRENADIER;
    assert(!DM_HasPerk(human, PERK_GRENADIER));
    VectorSet(other->s.origin, 730, -190, 250);
    mode_step(1);
    assert(stats[STAT_OBJECTIVE] == ROUND_LIVE && stats[STAT_OBJECTIVE_A] == 1 && match_cues == 2);
    DM_ModeStats(z);
    DM_ModeStats(other);
    short *hunt = z->client->ps.stats;
    assert(hunt[STAT_INFECTIONS] == 1 && hunt[STAT_OBJECTIVE_B] == 730);
    assert(hunt[STAT_OBJECTIVE_B+1] == -190 && hunt[STAT_OBJECTIVE_B+2] == 250);
    assert(!other->client->ps.stats[STAT_OBJECTIVE_B]);
    other->s.origin[0] = 840;
    mode_step(1798);
    DM_ModeStats(z);
    assert(hunt[STAT_OBJECTIVE_B] == 840 && !other->client->resp.score);
    mode_step(1);
    DM_ModeStats(z);
    assert(!hunt[STAT_OBJECTIVE_B] && stats[STAT_OBJECTIVE] == ROUND_OVER);
    /* The round break used to consume a ready zombie ultimate. */
    z->client->loadout.zombie_ultimate = ZULT_VOMIT;
    z->client->deathmatch_round.ultimate_charge = DM_CHARGE_FULL;
    assert(!DM_UltimateReady(z));
    DM_UseUltimate(z);
    assert(z->client->deathmatch_round.ultimate_charge == DM_CHARGE_FULL);
    assert(!Z_Active(z, ZULT_VOMIT));
    assert(other->client->resp.score == 5 && !human->client->resp.score && z->client->resp.score == 1);
    assert(other->client->quartermaster.progress.sprues == 25);
    assert(!human->client->quartermaster.progress.sprues && z->client->quartermaster.progress.sprues == 20);
    assert(!other->client->deathmatch_round.stats[DM_FRAGS]);
    assert(!other->client->deathmatch_round.stats[DM_SPRUES_FOUND]);
    assert(stats[STAT_OBJECTIVE_A+2] == ZOMBIE_WIN_SURVIVORS && match_cues == 3);
    assert(!strcmp(model_names[match_cue_index], "misc/zombie_round_complete.wav"));
    mode_step(40);
    assert(stats[STAT_OBJECTIVE] == ROUND_LIVE && stats[STAT_OBJECTIVE_A] == 2);
    for (int i = 1; i <= 3; ++i)
    {
        edict_t *p = &g_edicts[i];
        const char *skin = DM_IsZombie(p) ? "soldier/gray" : Info_ValueForKey(p->client->pers.userinfo, "skin");
        assert(strstr(player_skins[i - 1], skin));
        if (DM_IsZombie(p)) assert(p->health == 125 && p->client->pers.weapon == claws);
        else assert(DM_CanPickup(p, FindItem("Shotgun")) && p->client->pers.weapon != claws);
    }
    assert(!strcmp(Info_ValueForKey(c->client->pers.userinfo, "skin"), "soldier/red"));
    /* Pay both survivors once, on top of their previous scores and wallets. */
    int before[] = {0, a->client->resp.score, b->client->resp.score, c->client->resp.score};
    int wallets[4];
    for (int i = 1; i <= 3; ++i)
        wallets[i] = g_edicts[i].client->quartermaster.progress.sprues;
    mode_step(1800);
    assert(stats[STAT_OBJECTIVE_A+2] == ZOMBIE_WIN_SURVIVORS);
    mode_step(1);
    for (int i = 1; i <= 3; ++i)
    {
        edict_t *p = &g_edicts[i];
        assert(p->client->resp.score == before[i] + (DM_IsZombie(p) ? 0 : 5));
        assert(p->client->quartermaster.progress.sprues == wallets[i] + (DM_IsZombie(p) ? 0 : 25));
    }

    mode_setup(MATCH_ZOMBIES, false);
    c->client->resp.spectator = true;
    mode_step(31);
    z = DM_IsZombie(a) ? a : b;
    human = z == a ? b : a;
    DM_ModeStats(z);
    assert(z->client->ps.stats[STAT_OBJECTIVE_B] == (int)lroundf(human->s.origin[0]));
    test_round_kill(z, human, MOD_BLASTER);
    mode_step(1);
    assert(stats[STAT_OBJECTIVE] == ROUND_LIVE && human->client->resp.score == 1);
    test_round_kill(human, z, MOD_CLAWS);
    mode_step(1);
    assert(stats[STAT_OBJECTIVE] == ROUND_OVER && z->client->resp.score == 1);
    assert(human->client->resp.score == 1 && !c->client->resp.score);
    assert(match_cues == 5 && stats[STAT_OBJECTIVE_A+2] == ZOMBIE_WIN_INFECTED);
    assert(!strcmp(model_names[match_cue_index], "misc/zombie_round_complete.wav"));
    mode_setup(MATCH_SURVIVAL, false);
    mode_step(31);
    mode_step(1800);
    assert(stats[STAT_OBJECTIVE] == ROUND_OVER && !stats[STAT_OBJECTIVE_A+2]);
    assert(match_cues == 6 && !strcmp(model_names[match_cue_index], "misc/round_draw.wav"));

    /* A final-tick infection beats the timer. Only the player who got
     * both frags should win the match, even though everyone is infected. */
    mode_setup(MATCH_ZOMBIES, false);
    mode_step(31);
    z = DM_IsZombie(a) ? a : DM_IsZombie(b) ? b : c;
    human = z == a ? b : a;
    other = z == c ? b : c;
    Q_strlcpy(z->client->pers.netname, "Hunter", sizeof(z->client->pers.netname));
    test_round_kill(human, z, MOD_CLAWS);
    PutClientInServer(human);
    mode_step(1799);
    assert(stats[STAT_OBJECTIVE] == ROUND_LIVE);
    test_round_kill(other, z, MOD_CLAWS);
    mode_step(1);
    assert(stats[STAT_OBJECTIVE] == ROUND_OVER && match_cues == 7);
    assert(stats[STAT_OBJECTIVE_A+2] == ZOMBIE_WIN_INFECTED);
    assert(z->client->resp.score == 2 && !human->client->resp.score && !other->client->resp.score);
    assert(!human->client->quartermaster.progress.sprues && !other->client->quartermaster.progress.sprues);
    assert(z->client->quartermaster.progress.sprues == 20 + 10 + 1); /* First bonus, then streak. */
    DM_ChangeScore(human, 1); /* No points during the break. */
    assert(!human->client->resp.score);
    DM_AwardMatchSprues();
    DM_SendAwards(human);
    assert(strstr(layout_message, DM_WINNER_LAYOUT "1 2 \"Hunter\" \"\""));
    assert(!strcmp(PP_ScoreUnit(MATCH_ZOMBIES, 2), "POINTS"));
    mode_setup(MATCH_ZOMBIES, false);
    mode_step(31);
    z = DM_IsZombie(a) ? a : DM_IsZombie(b) ? b : c;
    human = z == a ? b : a;
    other = z == c ? b : c;
    human->client->loadout.zombie_tier[QM_REANIMATION - QM_THICK_SKIN] = 5;
    test_round_kill(human, world, MOD_CRUSH);
    assert(DM_IsZombie(human) && fabsf(human->client->respawn_time - level.time - 1) < .001f);
    assert(DM_FragSprues(z, other) == 20 && DM_FragSprues(human, other) == 10);
    PutClientInServer(human);
    test_round_kill(human, other, MOD_BLASTER);
    assert(fabsf(human->client->respawn_time - level.time - .8f) < .001f);
    test_round_kill(other, z, MOD_CLAWS);
    assert(z->client->quartermaster.progress.sprues == 20 + 2); /* Plus the bounty on the survivor. */
    puts("Individual zombie frags, survivor points and Sprues, and match winner passed");
    puts("Round winners, countdown and one reliable cue per win or draw passed");
    puts("Survival squads, Zombies timeouts, final survivor tracking and last infections passed");
}

static void mark_bots(void)
{
    for (int i = 1; i <= 3; ++i)
        g_edicts[i].svflags |= SVF_BOT;
    BotOrders_Frame();
}

static void test_bot_orders(void)
{
    edict_t *a = &g_edicts[1], *b = &g_edicts[2], *c = &g_edicts[3];
    const bot_order_t *first = BotOrders_Get(a), *second = BotOrders_Get(b), *third = BotOrders_Get(c);
    mode_setup(MATCH_DEATHMATCH, true);
    VectorSet(a->s.origin, 0, 0, 24);
    VectorSet(b->s.origin, 500, 0, 24);
    b->svflags |= SVF_BOT;
    BotOrders_Hit(a, c);
    BotOrders_Frame();
    assert(second->role == BOT_ASSIST && second->point[0] == 0 && second->threat == 3);
    level.framenum += 25;
    BotOrders_Frame();
    assert(second->role == BOT_REGROUP && second->ally == 1 && !second->threat);
    a->svflags |= SVF_BOT;
    BotOrders_Hit(a, c);
    level.framenum += 5;
    BotOrders_Frame();
    assert(second->role == BOT_ASSIST);
    BotOrders_Forget(c);
    BotOrders_Frame();
    assert(!second->threat && second->role == BOT_REGROUP && second->ally == 1);

    mode_setup(MATCH_CTF, true);
    VectorSet(a->s.origin, 100, 0, 24);
    VectorSet(b->s.origin, -100, 0, 24);
    mode_step(1);
    mark_bots();
    assert(first->role == BOT_STEAL && first->point[0] == 500 && first->radius < 48);
    assert(second->role == BOT_DEFEND && third->role == BOT_STEAL);
    BotOrders_Hit(a, c);
    level.framenum += 5;
    BotOrders_Frame();
    assert(second->threat == 3 && second->role == BOT_DEFEND && first->role == BOT_STEAL);
    a->s.origin[0] = 500;
    mode_step(5);
    BotOrders_Frame();
    assert(first->role == BOT_RETURN && first->point[0] == -500);
    assert(second->role == BOT_ESCORT && third->role == BOT_INTERCEPT && third->focus == 1);
    a->s.origin[0] = 200;
    DM_ModeDeath(a, c);
    a->health = 0;
    mode_step(1);
    BotOrders_Frame();
    assert(first->role == BOT_FREE && third->role == BOT_RECOVER && third->point[0] == 200);

    mode_setup(MATCH_HILL, true);
    mode_step(1);
    int x = a->client->ps.stats[STAT_OBJECTIVE_A];
    VectorSet(a->s.origin, x, 0, 24);
    VectorSet(b->s.origin, x + 500, 0, 24);
    VectorSet(c->s.origin, x - 500, 0, 24);
    mode_step(1);
    mark_bots();
    assert(first->role == BOT_TAKE_HILL && second->role == BOT_GUARD_HILL);
    BotOrders_Hit(a, c);
    level.framenum += 5;
    BotOrders_Frame();
    assert(first->role == BOT_TAKE_HILL && second->threat == 3 && second->role == BOT_GUARD_HILL);
    VectorCopy(a->s.origin, c->s.origin);
    mode_step(5);
    BotOrders_Frame();
    assert(second->role == BOT_TAKE_HILL && third->role == BOT_TAKE_HILL);
    mode_step(600);
    BotOrders_Frame();
    assert(third->point[0] != x && third->point[0] == a->client->ps.stats[STAT_OBJECTIVE_A]);

    mode_setup(MATCH_HILL, false);
    gi.cvar("sv_hill_radius", "-1", 0)->value = 64;
    mode_step(1);
    mark_bots();
    assert(first->role == BOT_TAKE_HILL && first->radius < 64);
    gi.cvar("sv_hill_radius", "-1", 0)->value = -1;

    mode_setup(MATCH_SURVIVAL, true);
    mode_step(31);
    VectorSet(a->s.origin, 0, 0, 24);
    VectorSet(b->s.origin, 600, 0, 24);
    b->health = 30;
    mark_bots();
    assert(second->role == BOT_REGROUP && second->point[0] == 0);
    assert(!first->cautious && second->cautious && third->cautious);
    mode_setup(MATCH_SURVIVAL, false);
    mode_step(31);
    c->health = 0;
    mark_bots();
    assert(first->cautious && second->cautious && !third->cautious);
    /* The last two still search after the opening supply run. */
    VectorSet(a->s.origin, 0, 0, 24);
    VectorSet(b->s.origin, 140, 0, 24);
    mode_step(45);
    BotOrders_Frame();
    assert(first->role == BOT_SWEEP && second->role == BOT_SWEEP);
    assert(!first->focus && !second->focus && third->role == BOT_FREE);
    assert(first->point[0] != b->s.origin[0] && second->point[0] != a->s.origin[0]);

    mode_setup(MATCH_ZOMBIES, false);
    mode_step(31);
    a->client->deathmatch_round.infected = true;
    b->client->deathmatch_round.infected = c->client->deathmatch_round.infected = false;
    VectorSet(a->s.origin, 0, 0, 24);
    VectorSet(b->s.origin, 600, 0, 24);
    VectorSet(c->s.origin, 1600, 0, 24);
    mark_bots();
    assert(first->role == BOT_HUNT && first->focus == 2 && second->role == BOT_FREE);
    assert(third->role == BOT_REGROUP && third->ally == 2 && third->point[0] == 600);
    /* A player takes the lead even if their client slot comes last. */
    c->svflags &= ~SVF_BOT;
    level.framenum += 5;
    BotOrders_Frame();
    assert(second->role == BOT_REGROUP && second->ally == 3 && second->point[0] == 1600);
    c->svflags |= SVF_BOT;
    b->s.origin[0] = 800;
    mode_step(5);
    BotOrders_Frame();
    assert(first->point[0] == 600); /* unsighted movement does not update the trail */
    BotOrders_Sighting(a, 2);
    mode_step(5);
    BotOrders_Frame();
    assert(first->point[0] == 800);
    b->s.origin[0] = 900;
    mode_step(25);
    BotOrders_Frame();
    assert(first->point[0] == 900); /* a hidden human leaves a new trail */
    c->s.origin[0] = 820;
    mode_step(35);
    BotOrders_Frame();
    assert(third->role == BOT_FREE && third->ally == 2); /* close enough to forage */
    assert(first->focus == 2); /* keep the chase despite a slightly closer trail */
    BotOrders_Sighting(a, 3);
    mode_step(5);
    BotOrders_Frame();
    assert(first->focus == 3); /* a new sighting outweighs the old trail */
    c->s.origin[0] = 1600;
    BotOrders_Sighting(a, 3);
    b->client->resp.spectator = true;
    level.framenum += 5;
    BotOrders_Frame();
    assert(first->focus == 3);
    b->client->resp.spectator = false;
    DM_ModeDeath(b, a);
    BotOrders_Frame();
    assert(first->focus == 3 && second->focus == 3 && second->role == BOT_FLANK);
    c->s.origin[0] = 1750;
    level.framenum += 5;
    BotOrders_Frame();
    assert(first->point[0] == 1750); /* the waypoint follows even an unseen survivor */
    a->s.origin[0] = 1680;
    level.framenum += 25;
    BotOrders_Frame();
    assert(first->role == BOT_HUNT && first->point[0] == 1750);
    BotOrders_Reset();
    assert(first->role == BOT_FREE && !second->focus);
    puts("Bot flag roles, hill support, Survival regrouping and zombie pursuit passed");
}

static char base_command[128];
static void capture_base_command(char *command)
{
    Q_strlcpy(base_command, command, sizeof(base_command));
}

static void test_base_route(void)
{
    reset();
    strcpy(level.mapname, BASE_MAP);
    edict_t *first = &g_edicts[1], *locker = G_Spawn();
    locker->classname = "misc_base_station";
    VectorSet(first->s.origin, -536, -794, 25);
    VectorSet(locker->s.origin, -476, -758, 30);
    Base_Frame(first);
    assert(strstr(layouts[1], "Meet the General") && strstr(layouts[1], "turn right"));
    assert(strstr(layouts[1], "Shop with Sprues") && !layouts[2][0]);
    layouts[1][0] = 0;
    Base_Frame(first);
    assert(!layouts[1][0]); /* No reliable message spam. */
    first->s.origin[1] = -320;
    Base_Frame(first);
    assert(strstr(layouts[1], "left to train") && !strstr(layouts[1], "Shop"));
    first->s.origin[0] = -300;
    Base_Frame(first);
    assert(strstr(layouts[1], "gold line"));
    VectorSet(first->s.origin, 0, -170, 25);
    Base_Frame(first);
    assert(strstr(layouts[1], "map table"));
    first->client->showhelp = true;
    Base_Frame(first);
    assert(!first->client->base.hint[0]);

    reset();
    strcpy(level.mapname, "pp_swing_extraction");
    G_Spawn()->classname = "info_player_intermission";
    edict_t *scene = G_Spawn();
    scene->classname = "target_platoon_intermission";
    scene->map = "*" PP_DEMO_END_CARD; /* Also handle the previous BSP in a save. */
    scene->count = 12;
    SP_target_platoon_intermission(scene);
    scene->use(scene, first, first);
    assert(!strcmp(level.changemap, BASE_RETURN) && level.intermissiontime == 22);
    assert(level.intermission_state == INTERMISSION_RETURN_TO_BASE && !QM_IsOpen());
    game_import_t imports = gi;
    imports.AddCommandString = capture_base_command;
    game_export_t *api = GetGameAPI(&imports);
    level.framenum = 219;
    /* Only exercise the server transition, without rendering mock clients. */
    g_edicts[1].inuse = g_edicts[2].inuse = false;
    api->RunFrame();
    assert(!strcmp(base_command, "gamemap \"" BASE_RETURN "\"\n"));

    reset();
    strcpy(level.mapname, BASE_MAP);
    strcpy(game.spawnpoint, "debrief");
    edict_t *spawn = G_Spawn(), *guest = G_Spawn(), *start = G_Spawn(), *door = G_Spawn(), *exit = G_Spawn();
    spawn->classname = "info_player_start";
    guest->classname = "info_player_coop";
    start->classname = "trigger_once";
    start->target = "briefing_start";
    door->classname = "trigger_relay";
    door->targetname = "briefing_complete";
    door->target = "deployment_door";
    exit->classname = "target_changelevel";
    exit->targetname = "start_garden_infiltration";
    exit->map = "pp_garden_infiltration";
    Base_Init();
    assert(!strcmp(spawn->targetname, "debrief") && !strcmp(guest->targetname, "debrief"));
    assert(!start->inuse && !strcmp(door->targetname, "briefing_arrival"));
    assert(!strcmp(exit->map, "*" PP_DEMO_END_CARD));
    Base_Frame(first);
    assert(strstr(layouts[1], "Operation complete") && strstr(layouts[1], "end the demo"));
    BeginIntermission(exit);
    assert(level.intermission_state == INTERMISSION_EXIT);
    g_edicts[1].inuse = g_edicts[2].inuse = false;
    api->RunFrame();
    assert(!strcmp(base_command, "gamemap \"*" PP_DEMO_END_CARD "\"\n"));
    gi.AddCommandString = NULL;
    game.spawnpoint[0] = 0;
    puts("Barracks directions, timed extraction, return and final Deploy passed");
}

static void test_training(void)
{
    reset();
    coop->value = 1;
    Q_strlcpy(level.mapname, "pp_sandstorm_briefing", sizeof(level.mapname));
    edict_t *first = &g_edicts[1], *second = &g_edicts[2];
    gclient_t *cl = first->client;
    usercmd_t use = {.buttons = BUTTON_USE};
    edict_t *locker = G_Spawn();
    locker->classname = "misc_base_station";
    VectorCopy(first->s.origin, locker->s.origin);
    SP_misc_base_station(locker);
    cl->quartermaster.progress.sprues = 100;
    assert(Base_Input(first, &use));
    assert(cl->base.mode == BASE_LOCKER && second->client->base.mode == BASE_IDLE);
    assert(!QM_IsOpen() && !level.intermissiontime && strstr(layouts[1], "BARRACKS"));
    QM_Shortcut(first, "select");
    assert(cl->quartermaster.progress.sprues == 0);
    assert(cl->quartermaster.progress.tier[QM_HEALTH] == 1);
    QM_Shortcut(first, "close");
    assert(cl->base.mode == BASE_IDLE);
    assert(Base_Input(second, &use));
    assert(second->client->base.mode == BASE_LOCKER);

    edict_t *station = G_Spawn();
    station->classname = "misc_base_station";
    station->message = "weapon_shotgun";
    station->count = 260;
    VectorSet(station->s.origin, 400, 300, 28);
    SP_misc_base_station(station);
    edict_t *plate = station->target_ent;
    assert(plate && plate->solid == SOLID_NOT && !(station->s.effects & EF_ROTATE));
    VectorCopy(station->s.origin, first->s.origin);
    Q_strlcpy(cl->pers.netname, "Green \"Ace\"", sizeof(cl->pers.netname));
    cl->pers.weapon = FindItem("Pistol");
    cl->pers.inventory[ITEM_INDEX(FindItem("Shells"))] = 7;
    cl->buttons = 0;
    assert(Base_Input(first, &use));
    assert(cl->base.mode == BASE_MENU && strstr(layouts[1], "No qualifying"));
    assert(strstr(layouts[1], "GOLD +25 SPRUES\" -1 -1 -1"));
    assert(strstr(layouts[1], "EASY") && strstr(layouts[1], "MEDIUM") && strstr(layouts[1], "HARD"));
    Base_Navigate(first, "select");
    assert(cl->base.mode == BASE_RUN && cl->pers.weapon == FindItem("Shotgun"));
    assert(cl->pers.inventory[cl->ammo_index] > 7);
    base_session_t *b = &cl->base;
    level.framenum = b->start;
    Base_Frame(first);
    assert(plate->solid == SOLID_BBOX);
    Range_Shot(first);
    Range_Hit(plate, second, plate->s.origin, MOD_SHOTGUN);
    assert(!b->hits);
    vec3_t edge;
    VectorCopy(plate->s.origin, edge);
    edge[0] += 22;
    Range_Hit(plate, first, edge, MOD_SHOTGUN);
    assert(b->points == 50);
    Range_Hit(plate, first, plate->s.origin, MOD_SHOTGUN);
    assert(b->points == 100 && b->hits == 1);
    for (int i = 1; i < 4; ++i)
    {
        level.framenum += 12;
        Base_Frame(first);
        Range_Shot(first);
        Range_Hit(plate, first, plate->s.origin, MOD_SHOTGUN);
    }
    Base_Frame(first);
    assert(b->mode == BASE_MENU && b->showing_award && strstr(layouts[1], "3.6s"));
    assert(strstr(layouts[1], "rangeaward 2 977 1 25 25 ") && strstr(layouts[1], "100%"));
    assert(strstr(layouts[1], "Unlocked SMG, Rifle & Double Barrel"));
    assert(!strcmp(model_names[purchase_sound_index[1]], "briefing/range_award.wav"));
    assert(!purchase_sounds[2] && !second->client->quartermaster.progress.sprues);
    assert(cl->quartermaster.progress.sprues == 25);
    Base_Navigate(first, "down");
    assert(b->showing_award && b->difficulty == 0);
    Base_Navigate(first, "select");
    assert(!b->showing_award && b->mode == BASE_MENU && strstr(layouts[1], "GOLD"));
    assert(strstr(layouts[1], "GOLD CLAIMED\" 2 -1 -1"));
    assert(strstr(layouts[1], "Green _Ace_") && strstr(layouts[1], "977 PTS"));
    assert(cl->pers.weapon == FindItem("Pistol") && !cl->pers.inventory[ITEM_INDEX(FindItem("Shotgun"))]);
    assert(cl->pers.inventory[ITEM_INDEX(FindItem("Shells"))] == 7);

    /* Lower finishes after gold must neither pay nor demote the badge. */
    const int shots[] = {4, 8, 8, 20, 20};
    for (int i = 0; i < ARRLEN(shots); i++)
    {
        Base_Navigate(first, "select");
        level.framenum = b->start + 36;
        b->hits = 4;
        b->points = 400;
        b->shots = shots[i];
        Base_Frame(first);
        assert(b->showing_award && cl->quartermaster.progress.sprues == 25);
        assert(strstr(layouts[1], "GOLD CLAIMED"));
        assert(!strstr(layouts[1], "Unlocked"));
        if (!i) assert(strstr(layouts[1], "rangeaward 2 977 0 0 25 "));
        Base_Navigate(first, "select");
        assert(strstr(layouts[1], "GOLD CLAIMED\" 2 -1 -1"));
    }
    assert(cl->range_progress.earned[ITEM_INDEX(b->item)][0] == 7);
    int sounds = purchase_sounds[1];
    Base_Navigate(first, "down");
    assert(strstr(layouts[1], "YOUR BEST  NONE") && !strstr(layouts[1], "657 PTS"));
    assert(strstr(layouts[1], "Silver 670"));
    Base_Navigate(first, "select");
    assert(b->difficulty == 1 && b->limit < 320 && b->goal == 5);
    level.framenum = b->start;
    Base_Frame(first);
    float z = plate->s.origin[2];
    level.framenum += 4;
    Base_Frame(first);
    assert(z != plate->s.origin[2]);
    Range_Shot(first);
    Base_Frame(first);
    assert(strstr(layouts[1], "1 MISS"));
    level.framenum = b->start+b->limit;
    Base_Frame(first);
    assert(strstr(layouts[1], "TIME UP") && strstr(layouts[1], "977 PTS"));
    assert(!b->showing_award && cl->quartermaster.progress.sprues == 25 && purchase_sounds[1] == sounds);
    assert(strstr(layouts[1], "GOLD +25 SPRUES\" 2 -1 -1"));
    /* Earn bronze, silver, then gold on Medium. Only gold pays. */
    const int attempts[] = {25, 10, 5};
    for (int i = 0; i < ARRLEN(attempts); i++)
    {
        Base_Navigate(first, "select");
        level.framenum = b->start + 36;
        b->hits = b->goal;
        b->points = 100*b->goal;
        b->shots = attempts[i];
        Base_Frame(first);
        assert(b->showing_award && cl->quartermaster.progress.sprues == (i == 2 ? 50 : 25));
        if (i < 2) assert(strstr(layouts[1], "PTS TO GOLD"));
        Base_Navigate(first, "select");
        assert(strstr(layouts[1], va("\" 2 %d -1", i)));
    }
    Base_Navigate(first, "down");
    Base_Navigate(first, "select");
    assert(b->difficulty == 2 && b->goal == 6);
    level.framenum = b->start;
    Base_Frame(first);
    assert(!plate->takedamage);
    level.framenum += 3;
    Base_Frame(first);
    assert(plate->takedamage);
    assert(second->client->base.mode == BASE_LOCKER);
    Base_CloseAll();
    assert(plate->solid == SOLID_NOT && cl->pers.weapon == FindItem("Pistol"));
    assert(cl->base.mode == BASE_IDLE && second->client->base.mode == BASE_IDLE);
    coop->value = 0;
    puts("Independent lockers, timed drills, pellet scoring, records and loan cleanup passed");
}

/* Exercise all three timers with the production item table. Impacts here
 * are synthetic so that the score assertions do not depend on spread. */
static void test_training_roster(void)
{
    int bays = 0;
    for (int i = 1; i < game.num_items; ++i)
    {
        gitem_t *item = &itemlist[i];
        if (!(item->flags & IT_WEAPON) && (!(item->flags & IT_AMMO) ||
            (item->tag != AMMO_GRENADES && item->tag != AMMO_PROX_MINES)))
            continue;
        ++bays;
        reset();
        Q_strlcpy(level.mapname, "pp_sandstorm_briefing", sizeof(level.mapname));
        edict_t *player = &g_edicts[1], *other = &g_edicts[2], *station = G_Spawn();
        gclient_t *cl = player->client;
        cl->pers.weapon = FindItem("Pistol");
        Q_strlcpy(cl->pers.netname, "Recruit", sizeof(cl->pers.netname));
        station->classname = "misc_base_station";
        station->message = item->classname;
        station->count = 300;
        VectorCopy(player->s.origin, station->s.origin);
        SP_misc_base_station(station);
        edict_t *plate = station->target_ent;
        usercmd_t use = {.buttons = BUTTON_USE};
        /* One personal gold in each earlier group, on any difficulty.
         * Exhaust all bays at every gate before running their normal drills. */
        int group = item->weapmodel == WEAP_BLASTER || item->weapmodel == WEAP_KNIFE ||
            item->weapmodel == WEAP_SHOTGUN ? 0 :
            item->weapmodel == WEAP_MACHINEGUN || item->weapmodel == WEAP_SMG ||
            item->weapmodel == WEAP_SUPERSHOTGUN ? 1 :
            item->weapmodel == WEAP_THUNDERHEAD || item->weapmodel == WEAP_CHAINGUN ||
            item->weapmodel == WEAP_HYPERBLASTER || item->tag == AMMO_PROX_MINES ? 2 : 3;
        const char *qualifiers[] = {"weapon_knife", "weapon_smg", "ammo_prox_mines"};
        for (int g = 0; g < group; ++g)
        {
            int id = ITEM_INDEX(FindItemByClassname(qualifiers[g]));
            cl->range_progress.earned[id][g] = 3; /* bronze + silver */
            Base_Frame(player);
            assert(strstr(layouts[1], "LOCKED") && strstr(layouts[1], item->pickup_name));
            cl->buttons = 0;
            assert(Base_Input(player, &use));
            assert(cl->base.mode == BASE_IDLE && !cl->base.item && cl->pers.weapon == FindItem("Pistol"));
            cl->range_progress.earned[id][g] |= 4;
        }
        if (group)
        {
            Base_Frame(other);
            assert(strstr(layouts[2], "LOCKED") && !other->client->base.item);
            other->client->range_progress = cl->range_progress;
            cl->buttons = 0;
        }
        assert(Base_Input(player, &use));
        assert(Base_Input(other, &use));
        int limit = 1000, goal = 0;
        for (int tier = 0; tier < 3; ++tier)
        {
            base_session_t *b = &cl->base;
            Base_Navigate(player, "select");
            assert(b->mode == BASE_RUN && b->difficulty == tier && b->item == item);
            Base_Navigate(other, "select");
            assert(other->client->base.mode == BASE_MENU && strstr(layouts[2], "Bay in use"));
            assert(b->limit < limit && b->goal > goal);
            goal = b->goal;
            limit = b->limit;
            assert((item->flags & IT_AMMO) ? PP_SelectedThrowable(cl) == item : cl->pers.weapon == item);
            level.framenum = b->start;
            for (int j = 0; j < goal; ++j)
            {
                level.framenum += 5;
                Base_Frame(player);
                assert(plate->takedamage && plate->solid == SOLID_BBOX);
                Range_Shot(player);
                Range_Hit(plate, player, plate->s.origin, MOD_BLASTER);
            }
            Base_Frame(player);
            assert(b->mode == BASE_MENU && b->showing_award && strstr(layouts[1], "rangeaward 2 "));
            assert((strstr(layouts[1], "Unlocked") != NULL) == (tier == 0 && group < 3));
            assert(cl->quartermaster.progress.sprues == 25*(tier+1));
            assert(cl->range_progress.earned[i][tier] == 4);
            Base_Navigate(player, "select");
            assert(cl->pers.weapon == FindItem("Pistol") && !cl->pers.inventory[i]);
            Base_Navigate(player, "down");
        }
        Base_Navigate(other, "select");
        base_session_t *second = &other->client->base;
        assert(second->mode == BASE_RUN);
        assert(!other->client->range_progress.earned[i][0]);
        level.framenum = second->start + 5;
        second->hits = second->shots = second->goal;
        second->points = 100*second->goal;
        Base_Frame(other);
        assert(second->showing_award && other->client->quartermaster.progress.sprues == 25);
        assert(cl->quartermaster.progress.sprues == 75);
        Base_CloseAll();
    }
    assert(bays == 15);
    puts("All 15 training bays and 45 drill timers, lane ownership and medals passed");
}

#include "campaign_shop.inc"
#include "campaign_hook.inc"
#include "campaign_radio.inc"
#include "campaign_progress.inc"

int main(int argc, char **argv)
{
    assert(argc == 2);
    gi.linkentity = link_entity; gi.unlinkentity = unlink_entity;
    gi.setmodel = set_model; gi.modelindex = gi.soundindex = gi.imageindex = model_index;
    gi.trace = pickup_trace; gi.pointcontents = empty_contents; gi.BoxEdicts = no_triggers;
    gi.sound = play_sound;
    gi.configstring = config_string;
    gi.TagMalloc = allocate; gi.FreeTags = free_tags;
    gi.dprintf = print; gi.error = error;
    gi.cvar = cvar;
    gi.WriteByte = write_byte; gi.WriteString = write_string; gi.unicast = unicast;
    gi.centerprintf = center_print;
    gi.cprintf = client_print;
    game.maxclients = 2; game.maxentities = 96;
    clients.value = 2; maxclients = &clients;
    entities.value = 96; maxentities = &entities;
    deathmatch = &zero; coop = &cooperative;
    static cvar_t velocity = {.value = 2000};
    sv_maxvelocity = &velocity;
    game.clients = allocate(TEST_CLIENT_CAPACITY * sizeof(*game.clients), TAG_GAME);
    g_edicts = allocate(game.maxentities * sizeof(*g_edicts), TAG_GAME);
    InitItems();
    SetItemNames();
    test_extraction(); test_dropship_spawn_contract(); test_flight_vector_speed(); test_flight(); test_savegame(argv[1]);
    test_sandbox_extraction(argv[1]);
    test_dropship_turn(argv[1]);
    test_legacy_dropship_media_restore(argv[1]);
    test_outbound_flight_and_camera(argv[1]);
    test_sprue_pickups(argv[1]);
    test_base_route();
    test_training();
    test_training_roster();
    test_quartermaster(argv[1]);
    test_quartermaster_weapons(argv[1]);
    test_quartermaster_resupply();
    test_campaign_purchase_hint();
    test_campaign_shop();
    test_campaign_hook();
    test_campaign_radio();
    test_campaign_effects();
    test_campaign_saves(argv[1]);
    test_solo_purchase_sounds();
    test_deathmatch_rewards();
    test_deathmatch_upgrades();
    test_unlock_prices(true);
    test_unlock_prices(false);
    test_deathmatch_loadout();
    test_respawn_shop();
    test_deathmatch_bot_shop();
    test_deathmatch_items();
    test_team_match_scores();
    test_match_comments();
    test_death_words();
    test_map_playlist();
    test_team_awards_music();
    test_solo_awards_music();
    test_mode_tuning();
    test_match_shops();
    test_hills(); test_ultimate_ready_cue(); test_flags(); test_opening_and_round_cap(); test_round_modes(); test_zombie_shop(); test_zombie_combat();
    test_zombie_attack_poses();
    test_zombie_death_poses();
    test_bot_orders();
    test_body_and_weapon_names();
    puts("Sandstorm extraction, cinematic camera, Quartermaster purchases, co-op ready and save/load passed");
    puts("Deathmatch frags, pickups, tied awards and Quartermaster purchases passed");
    free_tags(TAG_LEVEL);
    free_tags(TAG_GAME);
    assert(!tag_blocks);
    return 0;
}
