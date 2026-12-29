/*
 * The server menu ("servermenu" or "rconmenu" at the console): votes for
 * every player, and for admins the maps, limits, players, game mode, bots and
 * the server itself. Included by menu.c.
 *
 * The game sends its state back as "ppm_*" stufftext commands; requests go
 * out as "cmd ppmenu ...", "cmd callvote ..." and "cmd vote ...".
 */

/* ------------------------------------------------------------------------
 * What the server told us
 * ---------------------------------------------------------------------- */

typedef struct
{
	char key[32], value[128];
} sm_kv_t;

typedef struct
{
	int slot, score, ping, bot;
	char name[32], team[16], personality[16], skill[8];
} sm_player_t;

typedef struct
{
	char name[16], color[16], personality[16], skill[8];
	int present;
} sm_roster_t;

typedef struct
{
	char name[16], description[96];
	char ranking[13][20];
	int ranks;
} sm_pers_t;

typedef struct
{
	char key[24], label[48], group[16];
	float value, min, max, step;
	int boolean;
} sm_trait_t;

#define SM_MAX_KV (64 + MR_COUNT)
#define SM_MAX_MAPS 48
#define SM_MAX_PLAYERS 32
#define SM_MAX_ROSTER 24
#define SM_MAX_PERS 16
#define SM_MAX_TRAITS 32

static struct
{
	qboolean received, fresh, admin, local, tried_login;
	sm_kv_t kv[SM_MAX_KV];
	int kv_count;
	char maps[SM_MAX_MAPS][32], stage_maps[SM_MAX_MAPS][32];
	int map_count, stage_map_count;
	sm_player_t players[SM_MAX_PLAYERS], stage_players[SM_MAX_PLAYERS];
	int player_count, stage_player_count;
	sm_roster_t roster[SM_MAX_ROSTER], stage_roster[SM_MAX_ROSTER];
	int roster_count, stage_roster_count;
	sm_pers_t pers[SM_MAX_PERS];
	int pers_count;
	char weapon_ids[13][20], weapon_names[13][32];
	int weapon_count;
	char traits_for[16];
	sm_trait_t traits[SM_MAX_TRAITS], stage_traits[SM_MAX_TRAITS];
	int trait_count, stage_trait_count;
	int vote_active, vote_yes, vote_no, vote_needed, vote_mine, vote_can_call;
	char vote_text[128];
	float vote_ends;
	char text_title[32], text[PP_MENU_TEXT_LINES][128];
	int text_count;
	char toast[160];
	int toast_time, last_request, last_server;
} sm;

static const char *
SM_Get(const char *key)
{
	for (int i = 0; i < sm.kv_count; i++)
	{
		if (!strcmp(sm.kv[i].key, key))
			return sm.kv[i].value;
	}
	return "";
}

static int
SM_GetInt(const char *key)
{
	return atoi(SM_Get(key));
}

static void
SM_Request(const char *what)
{
	char line[256];
	if (cls.state != ca_active)
		return;
	Com_sprintf(line, sizeof(line), "cmd ppmenu %s\n", what);
	Cbuf_AddText(line);
	sm.last_request = Sys_Milliseconds();
}

static void
SM_Toast(const char *text)
{
	Q_strlcpy(sm.toast, text, sizeof(sm.toast));
	sm.toast_time = Sys_Milliseconds();
}

static void SM_Cmd_Begin(void) { sm.stage_player_count = sm.player_count; }

static void
SM_Cmd_Auth(void)
{
	sm.admin = atoi(Cmd_Argv(1)) != 0;
	sm.local = atoi(Cmd_Argv(2)) != 0;
	sm.fresh = !sm.received; /* the page so far was the "waiting" one */
	sm.received = true;
	sm.last_server = Sys_Milliseconds();
	if (cls.state == ca_active && sm.last_request && !sm.admin && !sm.tried_login &&
		*Cvar_VariableString("rcon_password") && !strpbrk(Cvar_VariableString("rcon_password"), "\";\n\r$") &&
		*Cvar_VariableString("rcon_address") && !Q_stricmp(Cvar_VariableString("rcon_address"), cls.servername))
	{
		/* The rcon password logs in on its own, once per connection, but only to the server rcon_address
		 * names: any other server would learn it. */
		sm.tried_login = true;
		Cbuf_AddText(va("cmd ppmenu login \"%s\"\n", Cvar_VariableString("rcon_password")));
	}
}

static void
SM_Cmd_Kv(void)
{
	const char *key = Cmd_Argv(1);
	int i;
	for (i = 0; i < sm.kv_count && strcmp(sm.kv[i].key, key); i++)
		;
	if (i == sm.kv_count)
	{
		if (sm.kv_count >= SM_MAX_KV)
			return;
		sm.kv_count++;
		Q_strlcpy(sm.kv[i].key, key, sizeof(sm.kv[i].key));
	}
	Q_strlcpy(sm.kv[i].value, Cmd_Argv(2), sizeof(sm.kv[i].value));
}

static void SM_Cmd_MapsClear(void) { sm.stage_map_count = 0; }

static void
SM_Cmd_Map(void)
{
	if (sm.stage_map_count < SM_MAX_MAPS)
		Q_strlcpy(sm.stage_maps[sm.stage_map_count++], Cmd_Argv(1), 32);
}

static void SM_Cmd_PlayersClear(void) { sm.stage_player_count = 0; }

static void
SM_Cmd_Player(void)
{
	sm_player_t *p;
	if (sm.stage_player_count >= SM_MAX_PLAYERS)
		return;
	p = &sm.stage_players[sm.stage_player_count++];
	p->slot = atoi(Cmd_Argv(1));
	p->score = atoi(Cmd_Argv(2));
	p->ping = atoi(Cmd_Argv(3));
	p->bot = atoi(Cmd_Argv(4));
	Q_strlcpy(p->name, Cmd_Argv(5), sizeof(p->name));
	Q_strlcpy(p->team, Cmd_Argv(6), sizeof(p->team));
	Q_strlcpy(p->personality, Cmd_Argv(7), sizeof(p->personality));
	Q_strlcpy(p->skill, Cmd_Argv(8), sizeof(p->skill));
}

static void SM_Cmd_RosterClear(void) { sm.stage_roster_count = 0; }

static void
SM_Cmd_Roster(void)
{
	sm_roster_t *r;
	if (sm.stage_roster_count >= SM_MAX_ROSTER)
		return;
	r = &sm.stage_roster[sm.stage_roster_count++];
	Q_strlcpy(r->name, Cmd_Argv(2), sizeof(r->name));
	Q_strlcpy(r->color, Cmd_Argv(3), sizeof(r->color));
	Q_strlcpy(r->personality, Cmd_Argv(4), sizeof(r->personality));
	Q_strlcpy(r->skill, Cmd_Argv(5), sizeof(r->skill));
	r->present = atoi(Cmd_Argv(6));
}

static void SM_Cmd_PersClear(void) { sm.pers_count = 0; sm.weapon_count = 0; }

static void
SM_Cmd_Pers(void)
{
	const char *name = Cmd_Argv(1);
	char ranking[512], *token, *save = NULL;
	sm_pers_t *p = NULL;
	for (int i = 0; i < sm.pers_count; i++)
	{
		if (!strcmp(sm.pers[i].name, name))
			p = &sm.pers[i];
	}
	if (!p)
	{
		if (sm.pers_count >= SM_MAX_PERS)
			return;
		p = &sm.pers[sm.pers_count++];
	}
	Q_strlcpy(p->name, name, sizeof(p->name));
	Q_strlcpy(p->description, Cmd_Argv(2), sizeof(p->description));
	Q_strlcpy(ranking, Cmd_Argv(3), sizeof(ranking));
	p->ranks = 0;
	for (token = Q_strtok(ranking, " ", &save); token && p->ranks < 13; token = Q_strtok(NULL, " ", &save))
		Q_strlcpy(p->ranking[p->ranks++], token, sizeof(p->ranking[0]));
}

static void
SM_Cmd_Weapon(void)
{
	if (sm.weapon_count >= 13)
		return;
	Q_strlcpy(sm.weapon_ids[sm.weapon_count], Cmd_Argv(1), sizeof(sm.weapon_ids[0]));
	Q_strlcpy(sm.weapon_names[sm.weapon_count++], Cmd_Argv(2), sizeof(sm.weapon_names[0]));
}

static const char *
SM_WeaponName(const char *id)
{
	for (int i = 0; i < sm.weapon_count; i++)
	{
		if (!strcmp(sm.weapon_ids[i], id))
			return sm.weapon_names[i];
	}
	return id;
}

static void
SM_Cmd_Vote(void)
{
	sm.vote_active = atoi(Cmd_Argv(1));
	Q_strlcpy(sm.vote_text, Cmd_Argv(2), sizeof(sm.vote_text));
	sm.vote_yes = atoi(Cmd_Argv(3));
	sm.vote_no = atoi(Cmd_Argv(4));
	sm.vote_needed = atoi(Cmd_Argv(5));
	sm.vote_ends = cls.realtime + atoi(Cmd_Argv(6)) * 1000.0f;
	sm.vote_mine = atoi(Cmd_Argv(7));
	sm.vote_can_call = atoi(Cmd_Argv(8));
}

static void
SM_Cmd_End(void)
{
	memcpy(sm.maps, sm.stage_maps, sizeof(sm.maps));
	sm.map_count = sm.stage_map_count;
	memcpy(sm.players, sm.stage_players, sizeof(sm.players));
	sm.player_count = sm.stage_player_count;
	memcpy(sm.roster, sm.stage_roster, sizeof(sm.roster));
	sm.roster_count = sm.stage_roster_count;
	sm.last_server = Sys_Milliseconds();
}

static void
SM_Cmd_Msg(void)
{
	SM_Toast(Cmd_Argv(1));
	if (cls.key_dest != key_menu)
		Com_Printf("%s\n", Cmd_Argv(1));
}

static void SM_Cmd_TraitsClear(void) { sm.stage_trait_count = 0; }

static void
SM_Cmd_Trait(void)
{
	sm_trait_t *t;
	char info[160], *field[7], *save = NULL;
	int n = 0;
	if (sm.stage_trait_count >= SM_MAX_TRAITS)
		return;
	Q_strlcpy(info, Cmd_Argv(3), sizeof(info));
	for (char *token = Q_strtok(info, "|", &save); token && n < 7; token = Q_strtok(NULL, "|", &save))
		field[n++] = token;
	if (n < 7)
		return;
	t = &sm.stage_traits[sm.stage_trait_count++];
	Q_strlcpy(t->key, Cmd_Argv(2), sizeof(t->key));
	Q_strlcpy(t->label, field[0], sizeof(t->label));
	Q_strlcpy(t->group, field[1], sizeof(t->group));
	t->value = (float)atof(field[2]);
	t->min = (float)atof(field[3]);
	t->max = (float)atof(field[4]);
	t->step = (float)atof(field[5]);
	t->boolean = atoi(field[6]);
}

static void
SM_Cmd_TraitsEnd(void)
{
	Q_strlcpy(sm.traits_for, Cmd_Argv(1), sizeof(sm.traits_for));
	memcpy(sm.traits, sm.stage_traits, sizeof(sm.traits));
	sm.trait_count = sm.stage_trait_count;
}

static void
SM_Cmd_TextClear(void)
{
	sm.text_count = 0;
	Q_strlcpy(sm.text_title, Cmd_Argv(1), sizeof(sm.text_title));
}

static void
SM_Cmd_Text(void)
{
	if (sm.text_count < PP_MENU_TEXT_LINES)
		Q_strlcpy(sm.text[sm.text_count++], Cmd_Argv(1), sizeof(sm.text[0]));
}

static void SM_Cmd_TextEnd(void) {}

/* ------------------------------------------------------------------------
 * Pages and rows
 * ---------------------------------------------------------------------- */

typedef enum
{
	P_MAIN, P_VOTE, P_VOTE_MAP, P_VOTE_KICK, P_MAPS, P_CHANGE_MAP, P_ROTATION, P_LIMITS, P_PLAYERS,
	P_PLAYER, P_MODES, P_BOTS, P_ROSTER, P_BOT, P_ADDBOT, P_PERSONALITIES, P_PERSONALITY, P_RANKING,
	P_MEMORY, P_SERVER
} sm_page_t;

static const char *page_titles[] = {
	"Server", "Vote", "Vote: map", "Vote: kick", "Maps", "Change map", "Rotation", "Limits", "Players",
	"Player", "Game mode", "Bots", "Roster", "Bot", "Add a bot", "Personalities", "Personality",
	"Weapon ranking", "What it learned", "Server settings"
};

typedef struct
{
	sm_page_t page;
	int cursor, top;
	char arg[32];
} sm_frame_t;

enum { R_HEADER, R_ACTION, R_VALUE, R_TOGGLE, R_SLIDER, R_INFO, R_SPACER };

typedef struct
{
	int type;
	char label[64], value[64], hint[128];
	char enter[160], left[160], right[160];
	float fraction; /* slider fill, 0..1 */
	qboolean locked, on, accent;
} sm_row_t;

#define SM_MAX_ROWS 96
static sm_frame_t sm_stack[12];
static int sm_depth;
static sm_row_t sm_rows[SM_MAX_ROWS];
static int sm_row_count;
static menuframework_s s_server_menu;

/* local choices on the vote page */
static int vote_frag = 4, vote_time = 3, vote_bots = 6, vote_skill = 1, vote_mode;

/* confirm and text input overlays */
static struct
{
	qboolean active;
	char text[128], command[192];
} sm_confirm;

static struct
{
	qboolean active, mask, numeric;
	char prompt[64], template_[192], buffer[64];
} sm_input;

static sm_row_t *
SM_Row(int type, const char *label)
{
	sm_row_t *r;
	if (sm_row_count >= SM_MAX_ROWS)
		return &sm_rows[SM_MAX_ROWS - 1];
	r = &sm_rows[sm_row_count++];
	memset(r, 0, sizeof(*r));
	r->type = type;
	r->fraction = -1;
	Q_strlcpy(r->label, label, sizeof(r->label));
	return r;
}

static void
SM_Header(const char *label)
{
	if (sm_row_count)
		SM_Row(R_SPACER, "");
	SM_Row(R_HEADER, label);
}

static sm_row_t *
SM_Link(const char *label, sm_page_t page, const char *arg, const char *hint, qboolean admin_only)
{
	sm_row_t *r = SM_Row(R_ACTION, label);
	Com_sprintf(r->enter, sizeof(r->enter), "@%d %s", page, arg ? arg : "");
	Q_strlcpy(r->value, ">", sizeof(r->value));
	Q_strlcpy(r->hint, hint ? hint : "", sizeof(r->hint));
	r->locked = admin_only && !sm.admin;
	return r;
}

static sm_row_t *
SM_Action(const char *label, const char *command, const char *hint, qboolean admin_only)
{
	sm_row_t *r = SM_Row(R_ACTION, label);
	Q_strlcpy(r->enter, command, sizeof(r->enter));
	Q_strlcpy(r->hint, hint ? hint : "", sizeof(r->hint));
	r->locked = admin_only && !sm.admin;
	return r;
}

static void
SM_Info(const char *label, const char *value)
{
	sm_row_t *r = SM_Row(R_INFO, label);
	Q_strlcpy(r->value, value, sizeof(r->value));
}

/* A setting that steps through a list of values on left and right. */
static sm_row_t *
SM_Choice(const char *label, const char *current, const char *const *values, const char *const *shown, int count,
	const char *command_prefix, const char *hint)
{
	sm_row_t *r = SM_Row(R_VALUE, label);
	int at = -1;
	for (int i = 0; i < count; i++)
	{
		if (!Q_stricmp(values[i], current) || (at < 0 && atof(values[i]) == atof(current) && *current &&
			(isdigit((unsigned char)*current) || *current == '-')))
			at = i;
	}
	Q_strlcpy(r->value, at >= 0 ? (shown ? shown[at] : values[at]) : (*current ? current : "-"), sizeof(r->value));
	Com_sprintf(r->left, sizeof(r->left), "%s %s", command_prefix, values[at > 0 ? at - 1 : (at < 0 ? 0 : count - 1)]);
	Com_sprintf(r->right, sizeof(r->right), "%s %s", command_prefix, values[at >= 0 && at < count - 1 ? at + 1 : 0]);
	Q_strlcpy(r->enter, r->right, sizeof(r->enter));
	Q_strlcpy(r->hint, hint ? hint : "", sizeof(r->hint));
	r->locked = !sm.admin;
	return r;
}

static sm_row_t *
SM_Toggle(const char *label, qboolean on, const char *command_prefix, const char *hint)
{
	sm_row_t *r = SM_Row(R_TOGGLE, label);
	r->on = on;
	Com_sprintf(r->enter, sizeof(r->enter), "%s %s", command_prefix, on ? "0" : "1");
	Q_strlcpy(r->left, r->enter, sizeof(r->left));
	Q_strlcpy(r->right, r->enter, sizeof(r->right));
	Q_strlcpy(r->hint, hint ? hint : "", sizeof(r->hint));
	r->locked = !sm.admin;
	return r;
}

static sm_row_t *
SM_TextSetting(const char *label, const char *shown, const char *prompt, const char *template_, qboolean mask,
	const char *hint)
{
	sm_row_t *r = SM_Row(R_VALUE, label);
	Q_strlcpy(r->value, shown, sizeof(r->value));
	Com_sprintf(r->enter, sizeof(r->enter), "?%s|%s|%d", prompt, template_, mask);
	Q_strlcpy(r->hint, hint ? hint : "", sizeof(r->hint));
	r->locked = !sm.admin;
	return r;
}

static const char *const skill_values[] = {"match", "easy", "normal", "hard", "brutal", "-1", "+1"};
static const char *const skill_shown[] = {"Match", "Easy", "Normal", "Hard", "Brutal", "One easier", "One harder"};
static const char *const colors[] = {"blue", "gray", "green", "orange", "pink", "purple", "red", "skin", "tan", "white"};
static const char *const difficulty_values[] = {"easy", "normal", "hard", "brutal"};
static const char *const difficulty_shown[] = {"Easy", "Normal", "Hard", "Brutal"};

static const char *
SM_SkillShown(const char *skill)
{
	for (int i = 0; i < ARRLEN(skill_values); i++)
	{
		if (!Q_stricmp(skill_values[i], skill))
			return skill_shown[i];
	}
	return *skill ? skill : "Match";
}

static const char *
SM_MapTitle(const char *map)
{
	for (int i = 0; i < ARRLEN(playlist_maps); i++)
		if (!Q_stricmp(playlist_maps[i].map, map))
			return playlist_maps[i].title;
	return map;
}

static const sm_player_t *
SM_Player(int slot)
{
	for (int i = 0; i < sm.player_count; i++)
	{
		if (sm.players[i].slot == slot)
			return &sm.players[i];
	}
	return NULL;
}

static const sm_roster_t *
SM_RosterEntry(const char *name)
{
	for (int i = 0; i < sm.roster_count; i++)
	{
		if (!Q_stricmp(sm.roster[i].name, name))
			return &sm.roster[i];
	}
	return NULL;
}

static const sm_pers_t *
SM_Pers(const char *name)
{
	for (int i = 0; i < sm.pers_count; i++)
	{
		if (!Q_stricmp(sm.pers[i].name, name))
			return &sm.pers[i];
	}
	return NULL;
}

static int
SM_PlayerOrder(const void *a, const void *b)
{
	const sm_player_t *x = a, *y = b;
	if (x->score != y->score)
		return y->score - x->score;
	return Q_stricmp(x->name, y->name);
}

static const char *const vote_frags[] = {"0", "1", "2", "3", "5", "10", "15", "20", "25", "30", "40", "50", "75", "100"};
static const char *const vote_times[] = {"0", "5", "10", "15", "20", "30", "45", "60"};

/* The vote page's choices start at what the server has now. */
static void
SM_SeedVote(void)
{
	int bots = 0;
	for (int i = 0; i < ARRLEN(vote_frags); i++)
	{
		if (atoi(vote_frags[i]) == SM_GetInt("fraglimit"))
			vote_frag = i;
	}
	for (int i = 0; i < ARRLEN(vote_times); i++)
	{
		if (atoi(vote_times[i]) == SM_GetInt("timelimit"))
			vote_time = i;
	}
	for (int i = 0; i < ARRLEN(difficulty_values); i++)
	{
		if (!Q_stricmp(difficulty_values[i], SM_Get("bot_difficulty")))
			vote_skill = i;
	}
	for (int i = 0; i < sm.player_count; i++)
		bots += sm.players[i].bot;
	vote_bots = bots;
	vote_mode = !strcmp(SM_Get("mode"), "team") ? 0 : 1; /* offer the other mode */
}

static void
SM_BuildVote(void)
{
	const char *const *frags = vote_frags, *const *times = vote_times;
	static const char *const modes[] = {"ffa", "team"};
	static const char *const mode_shown[] = {"No", "Yes"};
	sm_row_t *r;
	char text[64];

	SM_Header("Current vote");
	if (sm.vote_active)
	{
		int left = (int)Q_max(0, (sm.vote_ends - cls.realtime) / 1000);
		SM_Info(sm.vote_text, va("%ds", left));
		SM_Info("Yes / no", va("%d / %d   (need %d)", sm.vote_yes, sm.vote_no, sm.vote_needed));
		r = SM_Action(sm.vote_mine > 0 ? "Vote yes  (your vote)" : "Vote yes", "cmd vote yes", "Agree.", false);
		r->accent = sm.vote_mine > 0;
		r = SM_Action(sm.vote_mine < 0 ? "Vote no  (your vote)" : "Vote no", "cmd vote no", "Disagree.", false);
		r->accent = sm.vote_mine < 0;
	}
	else
		SM_Info("No vote is running", "");

	SM_Header("Call a vote");
	if (!sm.vote_can_call)
		SM_Info(SM_GetInt("vote_allow") ? "You can call another vote soon" : "Voting is off on this server", "");
	SM_Link("Change the map", P_VOTE_MAP, "", "Pick a map to vote on.", false);
	SM_Action("Go to the next map", "!Vote to end this round?|cmd callvote nextmap", "Ends the round now.", false);
	SM_Action("Restart this map", "!Vote to restart the map?|cmd callvote restart", "Starts the round over.", false);

	r = SM_Row(R_VALUE, "Score limit");
	Q_strlcpy(r->value, frags[vote_frag], sizeof(r->value));
	Q_strlcpy(r->left, "&vf-", sizeof(r->left));
	Q_strlcpy(r->right, "&vf+", sizeof(r->right));
	Com_sprintf(r->enter, sizeof(r->enter), "!Vote for a score limit of %s?|cmd callvote fraglimit %s",
		frags[vote_frag], frags[vote_frag]);
	Q_strlcpy(r->hint, "Left and right choose, ENTER calls the vote. 0 = no limit.", sizeof(r->hint));

	r = SM_Row(R_VALUE, "Time limit (minutes)");
	Q_strlcpy(r->value, times[vote_time], sizeof(r->value));
	Q_strlcpy(r->left, "&vt-", sizeof(r->left));
	Q_strlcpy(r->right, "&vt+", sizeof(r->right));
	Com_sprintf(r->enter, sizeof(r->enter), "!Vote for a %s minute limit?|cmd callvote timelimit %s",
		times[vote_time], times[vote_time]);
	Q_strlcpy(r->hint, "Left and right choose, ENTER calls the vote. 0 = no limit.", sizeof(r->hint));

	r = SM_Row(R_VALUE, "Number of bots");
	Q_strlcpy(r->value, va("%d", vote_bots), sizeof(r->value));
	Q_strlcpy(r->left, "&vb-", sizeof(r->left));
	Q_strlcpy(r->right, "&vb+", sizeof(r->right));
	Com_sprintf(r->enter, sizeof(r->enter), "!Vote for %d bots?|cmd callvote bots %d", vote_bots, vote_bots);
	Q_strlcpy(r->hint, "Left and right choose, ENTER calls the vote.", sizeof(r->hint));

	r = SM_Row(R_VALUE, "Bot difficulty");
	Q_strlcpy(r->value, difficulty_shown[vote_skill], sizeof(r->value));
	Q_strlcpy(r->left, "&vs-", sizeof(r->left));
	Q_strlcpy(r->right, "&vs+", sizeof(r->right));
	Com_sprintf(r->enter, sizeof(r->enter), "!Vote to make bots %s?|cmd callvote difficulty %s",
		difficulty_values[vote_skill], difficulty_values[vote_skill]);
	Q_strlcpy(r->hint, "Left and right choose, ENTER calls the vote.", sizeof(r->hint));

	r = SM_Row(R_VALUE, "Teams");
	Q_strlcpy(r->value, mode_shown[vote_mode], sizeof(r->value));
	Q_strlcpy(r->left, "&vm", sizeof(r->left));
	Q_strlcpy(r->right, "&vm", sizeof(r->right));
	Com_sprintf(text, sizeof(text), "%s", modes[vote_mode]);
	Com_sprintf(r->enter, sizeof(r->enter), "!Teams: %s? The map restarts.|cmd callvote mode %s",
		mode_shown[vote_mode], text);
	Q_strlcpy(r->hint, "Left and right choose, ENTER calls the vote.", sizeof(r->hint));

	SM_Link("Kick a player", P_VOTE_KICK, "", "Vote someone off the server.", false);
}

static void
SM_BuildMain(void)
{
	char line[64];
	SM_Header("Everyone");
	if (sm.vote_active)
		SM_Link(va("Vote now: %s", sm.vote_text), P_VOTE, "", "A vote is running.", false)->accent = true;
	else
		SM_Link("Vote", P_VOTE, "", "Call a vote on the map, limits, bots or mode.", false);

	SM_Header(sm.admin ? "Server control" : "Server control  (admin)");
	SM_Link("Maps", P_MAPS, "", "Change the map, restart, edit the rotation.", true);
	SM_Link("Limits", P_LIMITS, "", "Score limit, time limit, player slots.", true);
	Com_sprintf(line, sizeof(line), "Players  (%d)", sm.player_count);
	SM_Link(line, P_PLAYERS, "", "Kick, ban, change teams, look at bots.", true);
	SM_Link("Game mode and rules", P_MODES, "", "Free for all or teams, weapons stay, friendly fire...", true);
	SM_Link("Bots", P_BOTS, "", "How many, how hard, the roster and their personalities.", true);
	SM_Link("Server", P_SERVER, "", "Name, password, voting, save settings, console.", true);

	SM_Header("Account");
	if (sm.admin)
	{
		SM_Info(sm.local ? "Admin (this is your server)" : "Logged in as admin", "");
		if (!sm.local)
			SM_Action("Log out", "cmd ppmenu logout", "Drop admin rights for this connection.", false);
	}
	else
		SM_Action("Log in as admin", "?Admin password|cmd ppmenu login \"%s\"|1",
			"The server's admin_password, or its rcon_password.", false);
	SM_Action("Close", "&close", "Back to the game.", false);
}

static void
SM_BuildMapList(qboolean voting)
{
	SM_Header(voting ? "Vote for a map" : "Change the map now");
	for (int i = 0; i < sm.map_count; i++)
	{
		sm_row_t *r = SM_Row(R_ACTION, SM_MapTitle(sm.maps[i]));
		Q_strlcpy(r->value, !Q_stricmp(sm.maps[i], SM_Get("mapname")) ? "playing" : sm.maps[i], sizeof(r->value));
		if (voting)
			Com_sprintf(r->enter, sizeof(r->enter), "!Vote to play %s?|cmd callvote map %s", SM_MapTitle(sm.maps[i]),
				sm.maps[i]);
		else
		{
			Com_sprintf(r->enter, sizeof(r->enter), "!Change the map to %s now?|cmd ppmenu do map %s",
				SM_MapTitle(sm.maps[i]), sm.maps[i]);
			r->locked = !sm.admin;
		}
		r->accent = !Q_stricmp(sm.maps[i], SM_Get("mapname"));
	}
}

static void
SM_BuildMaps(void)
{
	char rotation[160];
	SM_Header("This round");
	SM_Info("Map", va("%s  (%s)", SM_MapTitle(SM_Get("mapname")), SM_Get("mapname")));
	SM_Link("Change the map", P_CHANGE_MAP, "", "Switch to another map now.", true);
	SM_Action("Go to the next map", "!End this round and go to the next map?|cmd ppmenu do nextmap",
		"Ends the round; the rotation picks the next map.", true);
	SM_Action("Restart this map", "!Restart the map? Scores reset.|cmd ppmenu do restart", "Starts the round over.", true);
	SM_Header("Rotation");
	Q_strlcpy(rotation, *SM_Get("maplist") ? SM_Get("maplist") : "(none: the map repeats)", sizeof(rotation));
	SM_Info("Playlist", rotation);
	SM_Toggle("Repeat current map", SM_GetInt("flag_same_map"), "cmd ppmenu do flag same_map",
		"Stay on this map after each match.");
	if (!SM_GetInt("flag_same_map"))
		SM_Toggle("Random order", SM_GetInt("sv_maprandom"), "cmd ppmenu do set sv_maprandom",
			"Skip the last map when possible.");
	SM_Link("Edit the rotation", P_ROTATION, "", "Which maps follow each other at the frag or time limit.", true);
}

static int
SM_RotationIndex(const char *map)
{
	char list[256], *token, *save = NULL;
	int i = 0;
	Q_strlcpy(list, SM_Get("maplist"), sizeof(list));
	for (token = Q_strtok(list, " ,", &save); token; token = Q_strtok(NULL, " ,", &save), i++)
	{
		if (!Q_stricmp(token, map))
			return i;
	}
	return -1;
}

static void
SM_BuildRotation(void)
{
	SM_Header("Maps in the rotation   ENTER in/out   LEFT/RIGHT order");
	for (int pass = 0; pass < 2; pass++)
	{
		for (int i = 0; i < sm.map_count; i++)
		{
			int at = SM_RotationIndex(sm.maps[i]);
			sm_row_t *r;
			if ((pass == 0) != (at >= 0))
				continue;
			r = SM_Row(R_TOGGLE, at >= 0 ? va("%d. %s", at + 1, SM_MapTitle(sm.maps[i])) : SM_MapTitle(sm.maps[i]));
			r->on = at >= 0;
			Com_sprintf(r->enter, sizeof(r->enter), "cmd ppmenu do rotation_%s %s", at >= 0 ? "remove" : "add", sm.maps[i]);
			if (at >= 0)
			{
				Com_sprintf(r->left, sizeof(r->left), "cmd ppmenu do rotation_move %s -1", sm.maps[i]);
				Com_sprintf(r->right, sizeof(r->right), "cmd ppmenu do rotation_move %s 1", sm.maps[i]);
			}
			Q_strlcpy(r->hint, at >= 0 ? "ENTER takes it out; LEFT/RIGHT moves it earlier or later." :
				"ENTER adds it to the end of the rotation.", sizeof(r->hint));
			r->locked = !sm.admin;
		}
	}
}

static void
SM_BuildLimits(void)
{
	static const char *const frags[] = {"0", "1", "2", "3", "5", "10", "15", "20", "25", "30", "40", "50", "75", "100"};
	static const char *const times[] = {"0", "5", "10", "15", "20", "30", "45", "60", "90"};
	static const char *const slots[] = {"4", "6", "8", "10", "12", "14", "16", "20", "24", "32"};
	SM_Header("Round");
	SM_Choice("Score limit", SM_Get("fraglimit"), frags, NULL, ARRLEN(frags), "cmd ppmenu do set fraglimit",
		"Frags, points, captures or round wins. 0 = no limit.");
	SM_Choice("Time limit (minutes)", SM_Get("timelimit"), times, NULL, ARRLEN(times), "cmd ppmenu do set timelimit",
		"The match ends after this long. 0 = no limit.");
	int mode = SM_GetInt("matchmode");
	if (mode == MATCH_SURVIVAL || mode == MATCH_ZOMBIES)
		SM_Choice("Round limit", SM_Get("sv_roundlimit"), frags, NULL, ARRLEN(frags), "cmd ppmenu do set sv_roundlimit",
			"Total rounds including draws. 0 = no limit.");
	else if (mode == MATCH_HILL)
		SM_Choice("Hill time (seconds)", SM_Get("sv_hilltime"), times, NULL, ARRLEN(times), "cmd ppmenu do set sv_hilltime",
			"Seconds between moves. 0 = fixed hill.");
	SM_Header("Server");
	SM_Choice("Player slots", SM_Get("maxclients"), slots, NULL, ARRLEN(slots), "cmd ppmenu do set maxclients",
		"Humans and bots together. Takes effect on the next map.");
}

static void
SM_BuildPlayers(qboolean voting)
{
	sm_player_t list[SM_MAX_PLAYERS];
	int count = sm.player_count;
	memcpy(list, sm.players, sizeof(list));
	qsort(list, count, sizeof(list[0]), SM_PlayerOrder);
	SM_Header(voting ? "Vote to kick" : "Players   (frags)");
	for (int i = 0; i < count; i++)
	{
		const sm_player_t *p = &list[i];
		sm_row_t *r = SM_Row(R_ACTION, p->name);
		if (p->bot)
			Com_sprintf(r->value, sizeof(r->value), "%3d  bot %s", p->score, p->personality);
		else
			Com_sprintf(r->value, sizeof(r->value), "%3d  %dms", p->score, p->ping);
		if (*p->team && !strcmp(SM_Get("mode"), "team"))
			Q_strlcat(r->value, va("  %s", p->team), sizeof(r->value));
		if (voting)
			Com_sprintf(r->enter, sizeof(r->enter), "!Vote to kick %s?|cmd callvote kick %d", p->name, p->slot);
		else
		{
			Com_sprintf(r->enter, sizeof(r->enter), "@%d %d", P_PLAYER, p->slot);
			r->locked = !sm.admin;
		}
		r->accent = p->bot == 0;
	}
	if (!count)
		SM_Info("Nobody is here", "");
}

static void
SM_BuildPlayer(int slot)
{
	const sm_player_t *p = SM_Player(slot);
	if (!p)
	{
		SM_Info("That player left", "");
		return;
	}
	SM_Header(p->name);
	SM_Info("Frags", va("%d", p->score));
	if (p->bot)
		SM_Info("Bot", va("%s, %s", p->personality, SM_SkillShown(p->skill)));
	else
		SM_Info("Ping", va("%d ms", p->ping));
	if (!strcmp(SM_Get("mode"), "team"))
	{
		SM_Info("Team", *p->team ? p->team : "-");
		SM_Action("Move to green", va("cmd ppmenu do team %d green", slot), "Switch team.", true);
		SM_Action("Move to red", va("cmd ppmenu do team %d red", slot), "Switch team.", true);
	}
	SM_Header("Actions");
	if (p->bot)
	{
		SM_Link("Bot settings", P_BOT, p->name, "Personality, skill and colour.", true);
		SM_Action("What it learned", va("cmd ppmenu do memory %s", p->name), "Its grudges, the places it fears, its weapons.", true);
		SM_Action("Take it out of the match", va("!Take %s out of the match?|cmd ppmenu do removebot %d", p->name, slot),
			"One fewer bot plays; it stays on the roster.", true);
	}
	else
	{
		SM_Action("Kick", va("!Kick %s?|cmd ppmenu do kick %d", p->name, slot), "Disconnects them; they can rejoin.", true);
		SM_Action("Ban", va("!Ban %s by address?|cmd ppmenu do ban %d", p->name, slot),
			"Kicks them and refuses their address until the server restarts.", true);
	}
}

static void
SM_ZombieRules(void)
{
	if (SM_GetInt("matchmode") != MATCH_ZOMBIES || !*SM_Get("sv_zombie_mutations"))
		return;
	static const char *const values[] = {"1", "2", "0"};
	static const char *const labels[] = {"Use ruleset", "No bots", "Off"};
	SM_Header("Zombies   Next round");
	SM_Choice("Mutations", SM_Get("sv_zombie_mutations"), values, labels, ARRLEN(values),
		"cmd ppmenu do set sv_zombie_mutations", "Restrict mutations for bots or everyone next round.");
	SM_Choice("Zombie ultimates", SM_Get("sv_zombie_ultimates"), values, labels, ARRLEN(values),
		"cmd ppmenu do set sv_zombie_ultimates", "Restrict zombie ultimates for bots or everyone next round.");
}

static void
SM_ModeSettings(int mode)
{
	qboolean found = false;
	for (int i = 0; i < MR_COUNT; ++i)
	{
		const pp_mode_rule_t *rule = &pp_mode_rules[i];
		if ((int)rule->mode != mode || !*SM_Get(rule->cvar)) continue;
		if (!found)
		{
			SM_Header(mode == MATCH_ZOMBIES || mode == MATCH_SURVIVAL ?
				"Rules for next round" : "Mode settings");
			found = true;
		}
		int value = Q_clamp(SM_GetInt(rule->cvar), rule->min, rule->max);
		char command[64];
		Com_sprintf(command, sizeof(command), "cmd ppmenu do set %s", rule->cvar);
		if (rule->max == 1)
		{
			SM_Toggle(i == MR_CTF_AWAY ? "Flag can be away" : rule->label, value, command, rule->help);
			continue;
		}
		sm_row_t *r = SM_Row(R_VALUE, rule->label);
		Com_sprintf(r->value, sizeof(r->value), "%d%s", value, rule->suffix);
		if (viddef.width < 520 * SCR_GetMenuScale())
			Q_strlcpy(r->hint, rule->help, sizeof(r->hint));
		else
			Com_sprintf(r->hint, sizeof(r->hint), "%s. Select to enter %d to %d.", rule->help, rule->min, rule->max);
		Com_sprintf(r->left, sizeof(r->left), "%s %d", command, Q_max(rule->min, value - rule->step));
		Com_sprintf(r->right, sizeof(r->right), "%s %d", command, Q_min(rule->max, value + rule->step));
		Com_sprintf(r->enter, sizeof(r->enter), "?%s (%d-%d)|%s %%s|2", rule->label, rule->min, rule->max, command);
		r->locked = !sm.admin;
	}
	if (found)
		SM_Action("Restore mode rules", "!Restore this mode from the ruleset?|cmd ppmenu do reset_mode",
			"Clear overrides for this mode. Match flags and gear restrictions stay as set.", true);
}

static void
SM_BuildModes(void)
{
	static const struct { const char *key, *label, *hint; } rules[] = {
		{"weapons_stay", "Weapons stay", "Weapon pickups stay when taken."},
		{"infinite_ammo", "Infinite ammo", "Nobody runs dry."},
		{"falling_damage", "Falling damage", "Long falls hurt."},
		{"spawn_farthest", "Spawn far away", "Respawn far from opponents."},
		{"force_respawn", "Force respawn", "The dead come back on their own."},
		{"friendly_fire", "Friendly fire", "Teammates can hurt each other."},
		{"health", "Health pickups", "Health on the map."},
		{"armor", "Armor pickups", "Armor on the map."},
		{"same_map", "Stay on this map", "Ignore the rotation."},
	};
	if (SM_GetInt("coop"))
	{
		SM_Header("Co-op rescue");
		for (int i = 0; i < ARRLEN(rescue_settings); ++i)
		{
			const char *name = rescue_settings[i].cvar;
			int count = 0;
			while (rescue_settings[i].choices[count]) ++count;
			SM_Choice(rescue_settings[i].label, SM_Get(name), rescue_settings[i].choices, NULL,
				count, va("cmd ppmenu do set %s", name), rescue_settings[i].hint);
		}
		SM_Toggle("Friendly fire", SM_GetInt("flag_friendly_fire"), "cmd ppmenu do flag friendly_fire",
			"Teammates can hurt each other.");
		return;
	}
	qboolean teams = !strcmp(SM_Get("mode"), "team");
	int current = SM_GetInt("matchmode");
	int choices[] = {MATCH_DEATHMATCH, MATCH_HILL, MATCH_SURVIVAL, teams ? MATCH_CTF : MATCH_ZOMBIES};
	int at = 0;
	for (int i = 0; i < ARRLEN(choices); ++i)
		if (choices[i] == current) at = i;
	SM_Header("Game mode");
	sm_row_t *r = SM_Row(R_VALUE, "Teams");
	Q_strlcpy(r->value, teams ? "Yes" : "No", sizeof(r->value));
	Com_sprintf(r->enter, sizeof(r->enter), "!Turn teams %s? The map restarts.|cmd ppmenu do mode %s",
		teams ? "off" : "on", teams ? "ffa" : "team");
	Q_strlcpy(r->left, r->enter, sizeof(r->left));
	Q_strlcpy(r->right, r->enter, sizeof(r->right));
	Q_strlcpy(r->hint, "Changing teams resets exclusive modes to Deathmatch.", sizeof(r->hint));
	r->locked = !sm.admin;
	r = SM_Row(R_VALUE, "Mode");
	Q_strlcpy(r->value, PP_MatchName(current), sizeof(r->value));
	int left = choices[(at + ARRLEN(choices) - 1) % ARRLEN(choices)];
	int right = choices[(at + 1) % ARRLEN(choices)];
	const char *prompt = "!Play %s? The map restarts.|cmd ppmenu do matchmode %d";
	Com_sprintf(r->left, sizeof(r->left), prompt, PP_MatchName(left), left);
	Com_sprintf(r->right, sizeof(r->right), prompt, PP_MatchName(right), right);
	Q_strlcpy(r->enter, r->right, sizeof(r->enter));
	Q_strlcpy(r->hint, "Left or right changes mode. Check the score limit after switching.", sizeof(r->hint));
	r->locked = !sm.admin;
	SM_ModeSettings(current);
	SM_ZombieRules();
	SM_Header("Match rules");
	for (int i = 0; i < ARRLEN(rules); i++)
	{
		char key[32], format[96];
		Com_sprintf(key, sizeof(key), "flag_%s", rules[i].key);
		Com_sprintf(format, sizeof(format), "cmd ppmenu do flag %s", rules[i].key);
		SM_Toggle(rules[i].label, SM_GetInt(key), format, rules[i].hint);
	}
}

static void
SM_BuildBots(void)
{
	static const char *const counts[] = {"-1", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12",
		"14", "16", "20", "24"};
	static const char *const counts_shown[] = {"All bots", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10",
		"11", "12", "14", "16", "20", "24"};
	static const char *const free_slots[] = {"0", "1", "2", "3", "4"};
	static const char *const grudges[] = {"0", "0.5", "1", "1.5", "2"};
	static const char *const grudges_shown[] = {"Off", "Mild", "Normal", "Strong", "Fierce"};
	char line[64];

	SM_Header("Population");
	SM_Toggle("Auto-fill bots", SM_GetInt("bot_fill"), "cmd ppmenu do set bot_fill",
		"The server adds and removes roster bots by itself.");
	SM_Choice("Bot count", SM_Get("bot_count"), counts, counts_shown, ARRLEN(counts),
		"cmd ppmenu do set bot_count", "How many roster bots play, while room is left.");
	SM_Choice("Free human slots", SM_Get("bot_free_slots"), free_slots, NULL, ARRLEN(free_slots),
		"cmd ppmenu do set bot_free_slots", "Bots leave to make room when people join.");
	SM_Choice("Difficulty", SM_Get("bot_difficulty"), difficulty_values, difficulty_shown, ARRLEN(difficulty_values),
		"cmd ppmenu do set bot_difficulty", "Reaction, aim and turning speed for every bot.");

	SM_ZombieRules();
	SM_Header("Behaviour");
	SM_Toggle("Learning", SM_GetInt("bot_learning"), "cmd ppmenu do set bot_learning",
		"Bots remember where they died, who beat them, which weapons work.");
	SM_Choice("Grudges", SM_Get("bot_grudges"), grudges, grudges_shown, ARRLEN(grudges),
		"cmd ppmenu do set bot_grudges", "How hard bots go after whoever keeps beating them, or the leader.");
	SM_Toggle("Chat lines", SM_GetInt("bot_chat"), "cmd ppmenu do set bot_chat",
		"\"You again.\" and \"Payback.\" now and then.");
	Com_sprintf(line, sizeof(line), "High ground  (%d spots here)", SM_GetInt("zones"));
	SM_Toggle(line, SM_GetInt("bot_zones"), "cmd ppmenu do set bot_zones",
		"Bots climb to strong spots on the map with a gun that reaches.");

	SM_Header("Bots");
	Com_sprintf(line, sizeof(line), "Roster  (%d)", sm.roster_count);
	SM_Link(line, P_ROSTER, "", "Every bot this server fields: personality, skill, colour.", true);
	SM_Link("Add a bot", P_ADDBOT, "", "A new bot on the roster, in the match at once.", true);
	SM_Link("Personalities", P_PERSONALITIES, "", "Edit how each kind of bot plays.", true);
	SM_Action("Take every bot out", "!Remove every bot from the match?|cmd ppmenu do removebots", "Sets the bot count to 0.", true);
	SM_Action("Forget everything learned", "!Make every bot forget what it learned?|cmd ppmenu do forget all",
		"Grudges, places and weapons start over.", true);

	SM_Header("File");
	SM_Action("Save personalities and roster", "cmd ppmenu do pers_save", "Writes bots.json on the server.", true);
	SM_Action("Reload from the file", "!Reload bots.json? Unsaved changes are lost.|cmd ppmenu do pers_reload",
		"Undo every change since the last save.", true);
}

static void
SM_BuildRoster(void)
{
	SM_Header("Roster   (plays from the top)");
	for (int i = 0; i < sm.roster_count; i++)
	{
		const sm_roster_t *r = &sm.roster[i];
		sm_row_t *row = SM_Row(R_ACTION, va("%2d. %s", i + 1, r->name));
		Com_sprintf(row->value, sizeof(row->value), "%s  %s  %s", r->personality, SM_SkillShown(r->skill),
			r->present ? "playing" : "");
		Com_sprintf(row->enter, sizeof(row->enter), "@%d %s", P_BOT, r->name);
		Com_sprintf(row->left, sizeof(row->left), "cmd ppmenu do roster_move %s -1", r->name);
		Com_sprintf(row->right, sizeof(row->right), "cmd ppmenu do roster_move %s 1", r->name);
		Q_strlcpy(row->hint, "ENTER edits; LEFT/RIGHT moves it up or down the roster.", sizeof(row->hint));
		row->accent = r->present;
		row->locked = !sm.admin;
	}
	SM_Link("Add a bot", P_ADDBOT, "", "", true);
}

static void
SM_PersonalityChoice(const char *label, const char *current, const char *format, const char *hint)
{
	const char *names[SM_MAX_PERS];
	for (int i = 0; i < sm.pers_count; i++)
		names[i] = sm.pers[i].name;
	if (sm.pers_count)
		SM_Choice(label, current, names, NULL, sm.pers_count, format, hint);
}

static void
SM_BuildBot(const char *name)
{
	const sm_roster_t *r = SM_RosterEntry(name);
	const sm_pers_t *p;
	if (!r)
	{
		SM_Info("Not on the roster", name);
		return;
	}
	p = SM_Pers(r->personality);
	SM_Header(r->name);
	SM_Info("In the match", r->present ? "yes" : "no");
	SM_PersonalityChoice("Personality", r->personality, va("cmd ppmenu do botset %s personality", r->name),
		p ? p->description : "");
	SM_Choice("Skill", *r->skill ? r->skill : "match", skill_values, skill_shown, ARRLEN(skill_values),
		va("cmd ppmenu do botset %s skill", r->name), "Match follows the server's bot difficulty.");
	SM_Choice("Colour", r->color, colors, NULL, ARRLEN(colors), va("cmd ppmenu do botset %s color", r->name),
		"Its soldier's colour (teams use green and red).");
	SM_Header("Actions");
	SM_Action("What it learned", va("cmd ppmenu do memory %s", r->name), "Its grudges, the places it fears, its weapons.", true);
	SM_Action("Forget what it learned", va("!Make %s forget everything?|cmd ppmenu do forget %s", r->name, r->name),
		"", true);
	SM_Action("Move up the roster", va("cmd ppmenu do roster_move %s -1", r->name), "Bots near the top play first.", true);
	SM_Action("Move down the roster", va("cmd ppmenu do roster_move %s 1", r->name), "", true);
	SM_Action("Remove from the roster", va("!Remove %s from the roster?|cmd ppmenu do roster_remove %s", r->name, r->name),
		"It leaves the match and is not added again.", true);
}

static char addbot_name[16];
static int addbot_pers, addbot_skill, addbot_color = 2;

static void
SM_BuildAddBot(void)
{
	sm_row_t *r;
	SM_Header("New bot");
	r = SM_Row(R_VALUE, "Name");
	Q_strlcpy(r->value, *addbot_name ? addbot_name : "(automatic)", sizeof(r->value));
	Q_strlcpy(r->enter, "?Bot name (15, no spaces)|&addbot_name %s|0", sizeof(r->enter));
	Q_strlcpy(r->hint, "ENTER to type a name; leave it empty for an automatic one.", sizeof(r->hint));
	r = SM_Row(R_VALUE, "Personality");
	Q_strlcpy(r->value, sm.pers_count ? sm.pers[addbot_pers % sm.pers_count].name : "regular", sizeof(r->value));
	Q_strlcpy(r->left, "&ap-", sizeof(r->left));
	Q_strlcpy(r->right, "&ap+", sizeof(r->right));
	Q_strlcpy(r->enter, "&ap+", sizeof(r->enter));
	Q_strlcpy(r->hint, sm.pers_count ? sm.pers[addbot_pers % sm.pers_count].description : "", sizeof(r->hint));
	r = SM_Row(R_VALUE, "Skill");
	Q_strlcpy(r->value, skill_shown[addbot_skill], sizeof(r->value));
	Q_strlcpy(r->left, "&as-", sizeof(r->left));
	Q_strlcpy(r->right, "&as+", sizeof(r->right));
	Q_strlcpy(r->enter, "&as+", sizeof(r->enter));
	r = SM_Row(R_VALUE, "Colour");
	Q_strlcpy(r->value, colors[addbot_color], sizeof(r->value));
	Q_strlcpy(r->left, "&ac-", sizeof(r->left));
	Q_strlcpy(r->right, "&ac+", sizeof(r->right));
	Q_strlcpy(r->enter, "&ac+", sizeof(r->enter));
	SM_Row(R_SPACER, "");
	r = SM_Action("Add to the match", "&addbot", "Adds it to the roster and the match.", true);
	r->accent = true;
}

static void
SM_BuildPersonalities(void)
{
	SM_Header("Personalities");
	for (int i = 0; i < sm.pers_count; i++)
	{
		sm_row_t *r = SM_Link(sm.pers[i].name, P_PERSONALITY, sm.pers[i].name, sm.pers[i].description, true);
		Q_strlcpy(r->value, sm.pers[i].ranks ? SM_WeaponName(sm.pers[i].ranking[0]) : "", sizeof(r->value));
	}
	SM_Header("File");
	SM_Action("Save to the server", "cmd ppmenu do pers_save", "Writes bots.json, so changes survive a restart.", true);
}

static void
SM_BuildPersonality(const char *name)
{
	const sm_pers_t *p = SM_Pers(name);
	const char *group = "";
	if (!p)
	{
		SM_Info("Unknown personality", name);
		return;
	}
	SM_Header(p->name);
	SM_Info(p->description, "");
	SM_Link("Weapon ranking", P_RANKING, p->name, "Which weapons it wants, best first.", true)->accent = true;
	if (Q_stricmp(sm.traits_for, name))
	{
		SM_Info("Loading traits...", "");
		return;
	}
	for (int i = 0; i < sm.trait_count; i++)
	{
		const sm_trait_t *t = &sm.traits[i];
		sm_row_t *r;
		if (strcmp(group, t->group))
		{
			char title[32];
			Q_strlcpy(title, t->group, sizeof(title));
			title[0] = toupper((unsigned char)title[0]);
			SM_Header(title);
			group = t->group;
		}
		if (t->boolean)
		{
			SM_Toggle(t->label, t->value >= 0.5f, va("cmd ppmenu do trait %s %s", p->name, t->key), "");
			continue;
		}
		r = SM_Row(R_SLIDER, t->label);
		Com_sprintf(r->value, sizeof(r->value), "%.*f", t->step >= 1 ? 0 : (t->step >= 0.1f ? 1 : 2), t->value);
		r->fraction = t->max > t->min ? (t->value - t->min) / (t->max - t->min) : 0;
		Com_sprintf(r->left, sizeof(r->left), "cmd ppmenu do trait %s %s %g", p->name, t->key,
			Q_max(t->min, t->value - t->step));
		Com_sprintf(r->right, sizeof(r->right), "cmd ppmenu do trait %s %s %g", p->name, t->key,
			Q_min(t->max, t->value + t->step));
		Com_sprintf(r->hint, sizeof(r->hint), "LEFT/RIGHT by %g, from %g to %g.", t->step, t->min, t->max);
		r->locked = !sm.admin;
	}
	SM_Header("File");
	SM_Action("Back to built-in values", va("!Reset %s to its built-in values?|cmd ppmenu do pers_reset %s", p->name, p->name),
		"", true);
	SM_Action("Save to the server", "cmd ppmenu do pers_save", "Writes bots.json.", true);
}

static void
SM_BuildRanking(const char *name)
{
	const sm_pers_t *p = SM_Pers(name);
	if (!p)
		return;
	SM_Header(va("%s wants, best first   LEFT up   RIGHT down", p->name));
	for (int i = 0; i < p->ranks; i++)
	{
		sm_row_t *r = SM_Row(R_ACTION, va("%2d. %s", i + 1, SM_WeaponName(p->ranking[i])));
		Com_sprintf(r->left, sizeof(r->left), "cmd ppmenu do rank %s %s -1", p->name, p->ranking[i]);
		Com_sprintf(r->right, sizeof(r->right), "cmd ppmenu do rank %s %s 1", p->name, p->ranking[i]);
		Q_strlcpy(r->enter, r->left, sizeof(r->enter));
		Q_strlcpy(r->hint, "Each rank is worth the same for every personality; only the order differs.",
			sizeof(r->hint));
		r->locked = !sm.admin;
		r->accent = i < 3;
	}
}

static void
SM_BuildMemory(void)
{
	SM_Header(sm.text_title);
	if (!sm.text_count)
		SM_Info("Asking the server...", "");
	for (int i = 0; i < sm.text_count; i++)
		SM_Info(sm.text[i], "");
}

static void
SM_BuildServer(void)
{
	static const char *const times[] = {"15", "20", "30", "45", "60"};
	SM_Header("Server");
	SM_TextSetting("Name", SM_Get("hostname"), "Server name", "cmd ppmenu do set hostname \"%s\"", false,
		"What the server browser shows.");
	SM_TextSetting("Join password", SM_GetInt("password_set") ? "set" : "none", "Join password (or blank)",
		"cmd ppmenu do set password \"%s\"", true, "People need it to connect.");
	SM_Header("Voting");
	SM_Toggle("Players can vote", SM_GetInt("vote_allow"), "cmd ppmenu do set vote_allow",
		"Map, limits, bots, difficulty, mode and kick votes.");
	SM_Choice("Vote time (seconds)", SM_Get("vote_time"), times, NULL, ARRLEN(times), "cmd ppmenu do set vote_time", "");
	SM_Header("Tools");
	SM_TextSetting("Message everyone", "", "Message", "cmd ppmenu do say %s", false, "Shows in everyone's chat.");
	SM_TextSetting("Run a console command", "", "Server console command", "cmd ppmenu do exec %s", false,
		"Anything rcon could do.");
	SM_Action("Save settings as the defaults", "cmd ppmenu do savecfg",
		"Writes admin.cfg; server.cfg runs it with: exec admin.cfg", true);
}

static void
SM_Build(void)
{
	sm_frame_t *f = &sm_stack[sm_depth - 1];
	sm_row_count = 0;
	if (cls.state != ca_active)
	{
		SM_Header("Not connected");
		SM_Info("Join or start a server first.", "");
		SM_Action("Close", "&close", "", false);
		return;
	}
	if (!sm.received)
	{
		SM_Header("Connecting");
		SM_Info("Waiting for the server...", "");
		SM_Info("A server without this menu never answers.", "");
		SM_Action("Close", "&close", "", false);
		return;
	}
	switch (f->page)
	{
		case P_MAIN: SM_BuildMain(); break;
		case P_VOTE: SM_BuildVote(); break;
		case P_VOTE_MAP: SM_BuildMapList(true); break;
		case P_VOTE_KICK: SM_BuildPlayers(true); break;
		case P_MAPS: SM_BuildMaps(); break;
		case P_CHANGE_MAP: SM_BuildMapList(false); break;
		case P_ROTATION: SM_BuildRotation(); break;
		case P_LIMITS: SM_BuildLimits(); break;
		case P_PLAYERS: SM_BuildPlayers(false); break;
		case P_PLAYER: SM_BuildPlayer(atoi(f->arg)); break;
		case P_MODES: SM_BuildModes(); break;
		case P_BOTS: SM_BuildBots(); break;
		case P_ROSTER: SM_BuildRoster(); break;
		case P_BOT: SM_BuildBot(f->arg); break;
		case P_ADDBOT: SM_BuildAddBot(); break;
		case P_PERSONALITIES: SM_BuildPersonalities(); break;
		case P_PERSONALITY: SM_BuildPersonality(f->arg); break;
		case P_RANKING: SM_BuildRanking(f->arg); break;
		case P_MEMORY: SM_BuildMemory(); break;
		case P_SERVER: SM_BuildServer(); break;
	}
}

static qboolean
SM_Selectable(const sm_row_t *r)
{
	return r->type == R_ACTION || r->type == R_VALUE || r->type == R_TOGGLE || r->type == R_SLIDER;
}

/* ------------------------------------------------------------------------
 * Acting on a row
 * ---------------------------------------------------------------------- */

static void
SM_Push(sm_page_t page, const char *arg)
{
	if (sm_depth >= ARRLEN(sm_stack))
		return;
	memset(&sm_stack[sm_depth], 0, sizeof(sm_stack[0]));
	sm_stack[sm_depth].page = page;
	Q_strlcpy(sm_stack[sm_depth].arg, arg ? arg : "", sizeof(sm_stack[0].arg));
	sm_depth++;
	if (page == P_PERSONALITY)
	{
		char what[64];
		Com_sprintf(what, sizeof(what), "traits %s", arg);
		SM_Request(what);
	}
	if (page == P_VOTE)
		SM_SeedVote();
}

static void SM_Run(const char *command);

static void
SM_Local(const char *what)
{
	int step = what[2] == '-' ? -1 : 1;
	if (!strcmp(what, "close"))
	{
		M_PopMenu();
		return;
	}
	if (!strncmp(what, "vf", 2))
		vote_frag = (vote_frag + step + ARRLEN(vote_frags)) % ARRLEN(vote_frags);
	else if (!strncmp(what, "vt", 2))
		vote_time = (vote_time + step + 8) % 8;
	else if (!strncmp(what, "vb", 2))
		vote_bots = Q_clamp(vote_bots + step, 0, 24);
	else if (!strncmp(what, "vs", 2))
		vote_skill = (vote_skill + step + 4) % 4;
	else if (!strncmp(what, "vm", 2))
		vote_mode ^= 1;
	else if (!strncmp(what, "ap", 2) && sm.pers_count)
		addbot_pers = (addbot_pers + step + sm.pers_count) % sm.pers_count;
	else if (!strncmp(what, "as", 2))
		addbot_skill = (addbot_skill + step + ARRLEN(skill_values)) % ARRLEN(skill_values);
	else if (!strncmp(what, "ac", 2))
		addbot_color = (addbot_color + step + ARRLEN(colors)) % ARRLEN(colors);
	else if (!strncmp(what, "addbot_name ", 12))
	{
		Q_strlcpy(addbot_name, what + 12, sizeof(addbot_name));
		for (char *c = addbot_name; *c; c++)
		{
			if (*c == ' ')
				*c = '_';
		}
	}
	else if (!strcmp(what, "addbot"))
	{
		SM_Run(va("cmd ppmenu do addbot \"%s\" %s %s %s", addbot_name,
			sm.pers_count ? sm.pers[addbot_pers % sm.pers_count].name : "regular",
			skill_values[addbot_skill], colors[addbot_color]));
		addbot_name[0] = 0;
		if (sm_depth > 1)
			sm_depth--;
	}
}

static void
SM_Run(const char *command)
{
	if (!*command)
		return;
	if (command[0] == '@')
	{
		char arg[32] = "";
		const char *space = strchr(command, ' ');
		if (space)
			Q_strlcpy(arg, space + 1, sizeof(arg));
		SM_Push((sm_page_t)atoi(command + 1), arg);
		return;
	}
	if (command[0] == '!')
	{
		const char *bar = strrchr(command, '|');
		if (!bar)
			return;
		sm_confirm.active = true;
		Q_strlcpy(sm_confirm.text, command + 1, Q_min(sizeof(sm_confirm.text), (size_t)(bar - command)));
		Q_strlcpy(sm_confirm.command, bar + 1, sizeof(sm_confirm.command));
		return;
	}
	if (command[0] == '?')
	{
		char copy[256], *prompt = copy + 1, *template_, *mask;
		Q_strlcpy(copy, command, sizeof(copy));
		template_ = strchr(prompt, '|');
		if (!template_)
			return;
		*template_++ = 0;
		mask = strrchr(template_, '|');
		if (mask)
			*mask++ = 0;
		memset(&sm_input, 0, sizeof(sm_input));
		sm_input.active = true;
		sm_input.mask = mask && *mask == '1';
		sm_input.numeric = mask && *mask == '2';
		Q_strlcpy(sm_input.prompt, prompt, sizeof(sm_input.prompt));
		Q_strlcpy(sm_input.template_, template_, sizeof(sm_input.template_));
		return;
	}
	if (command[0] == '&')
	{
		SM_Local(command + 1);
		return;
	}
	if (!strncmp(command, "cmd ppmenu do memory ", 21))
	{
		sm.text_count = 0;
		Q_strlcpy(sm.text_title, command + 21, sizeof(sm.text_title));
		SM_Push(P_MEMORY, command + 21);
	}
	{
		char line[300];
		Com_sprintf(line, sizeof(line), "%s\n", command);
		Cbuf_AddText(line);
	}
	if (!strncmp(command, "cmd vote", 8) || !strncmp(command, "cmd callvote", 12))
		SM_Request("state");
}

/* ------------------------------------------------------------------------
 * Drawing
 * ---------------------------------------------------------------------- */

static float sm_scale;

static void
SM_Fill(int x, int y, int w, int h, int c)
{
	Draw_Fill((int)(x * sm_scale), (int)(y * sm_scale), (int)ceilf(w * sm_scale), (int)ceilf(h * sm_scale), c);
}

/* Text in 8-pixel glyphs; accent uses the second (brass) half of the font. */
static int
SM_Text(int x, int y, const char *text, qboolean accent, int maxchars, float size)
{
	int n = 0;
	for (; text && *text && n < maxchars; text++, n++)
	{
		int ch = (unsigned char)*text & 127;
		if (maxchars < 1000 && n == maxchars - 1 && text[1])
			ch = '.';
		Draw_CharScaled((int)((x + n * 8 * size) * sm_scale), (int)(y * sm_scale), ch + (accent ? 128 : 0), sm_scale * size);
	}
	return (int)(n * 8 * size);
}

static int
SM_TextRight(int right, int y, const char *text, qboolean accent, int maxchars)
{
	int n = Q_min((int)strlen(text), maxchars);
	SM_Text(right - n * 8, y, text, accent, maxchars, 1);
	return n * 8;
}

static void
SM_Box(int x, int y, int w, int h, int fill, int edge)
{
	SM_Fill(x, y, w, h, fill);
	SM_Fill(x, y, w, 1, edge);
	SM_Fill(x, y + h - 1, w, 1, edge);
	SM_Fill(x, y, 1, h, edge);
	SM_Fill(x + w - 1, y, 1, h, edge);
}

static void
SM_Draw(void)
{
	sm_frame_t *f = &sm_stack[sm_depth - 1];
	int vw, vh, w, h, x, y, top, bottom, visible, row_h = 14, chars;
	char crumbs[160] = "", line[160];
	const sm_row_t *focus = NULL;

	/* Refresh while open. */
	if (cls.state == ca_active && Sys_Milliseconds() - sm.last_request > 2000)
		SM_Request(sm.received ? "state" : "hello");

	sm_scale = SCR_GetMenuScale();
	vw = (int)(viddef.width / sm_scale);
	vh = (int)(viddef.height / sm_scale);
	w = Q_min(vw - 16, 600);
	h = Q_min(vh - 16, 440);
	x = (vw - w) / 2;
	y = (vh - h) / 2;
	chars = (w - 48) / 8;

	if (sm.fresh)
	{
		sm.fresh = false;
		f->cursor = f->top = 0;
	}
	SM_Build();
	/* the cursor sits on something it can use */
	if (f->cursor >= sm_row_count)
		f->cursor = sm_row_count - 1;
	if (f->cursor < 0)
		f->cursor = 0;
	for (int tries = 0; tries < sm_row_count && sm_row_count && !SM_Selectable(&sm_rows[f->cursor]); tries++)
		f->cursor = (f->cursor + 1) % sm_row_count;

	/* panel, with a shadow and a brass edge on top */
	SM_Fill(x + 4, y + 4, w, h, 0);
	SM_Box(x, y, w, h, PP_UI_SURFACE, PP_UI_EDGE);
	SM_Fill(x, y, w, 3, PP_UI_BRASS);

	/* header */
	SM_Fill(x + 1, y + 3, w - 2, 44, PP_UI_ROW);
	SM_Fill(x + 12, y + 11, 3, 28, PP_UI_BRASS);
	SM_Text(x + 22, y + 10, "SERVER CONTROL", false, 30, w < 360 ? 1 : 2);
	if (sm.received)
	{
		Com_sprintf(line, sizeof(line), "%s  -  %s  -  %s  -  %d player%s", SM_Get("hostname"),
			SM_MapTitle(SM_Get("mapname")), PP_MatchName(SM_GetInt("matchmode")),
			sm.player_count, sm.player_count == 1 ? "" : "s");
		SM_Text(x + 22, y + 32, line, true, (w - 36) / 8, 1);
	}
	{
		const char *badge = sm.admin ? "ADMIN" : "PLAYER";
		int bw = (int)strlen(badge) * 8 + 16;
		SM_Box(x + w - bw - 12, y + 14, bw, 18, sm.admin ? PP_UI_FOCUS : PP_UI_SURFACE, sm.admin ? PP_UI_BRASS : PP_UI_EDGE);
		SM_Text(x + w - bw - 4, y + 19, badge, sm.admin, 10, 1);
	}

	/* breadcrumbs */
	for (int i = 0; i < sm_depth; i++)
	{
		Q_strlcat(crumbs, i ? "  >  " : "", sizeof(crumbs));
		Q_strlcat(crumbs, page_titles[sm_stack[i].page], sizeof(crumbs));
		if ((sm_stack[i].page == P_BOT || sm_stack[i].page == P_PERSONALITY || sm_stack[i].page == P_RANKING) &&
			*sm_stack[i].arg)
			Q_strlcat(crumbs, va(": %s", sm_stack[i].arg), sizeof(crumbs));
	}
	SM_Text(x + 16, y + 54, crumbs, false, chars + 2, 1);
	top = y + 68;

	/* a running vote is news on every page */
	if (sm.vote_active && cls.state == ca_active)
	{
		int left = (int)Q_max(0, (sm.vote_ends - cls.realtime) / 1000);
		SM_Box(x + 12, top, w - 24, 16, PP_UI_FOCUS, PP_UI_BRASS);
		Com_sprintf(line, sizeof(line), "VOTE: %s   yes %d  no %d  (need %d)  %ds", sm.vote_text, sm.vote_yes,
			sm.vote_no, sm.vote_needed, left);
		SM_Text(x + 18, top + 4, line, true, (w - 36) / 8, 1);
		top += 22;
	}

	/* rows, scrolled so the cursor stays in view */
	bottom = y + h - 46;
	visible = Q_max(1, (bottom - top) / row_h);
	if (f->cursor < f->top)
		f->top = f->cursor;
	if (f->cursor >= f->top + visible)
		f->top = f->cursor - visible + 1;
	if (f->top > 0 && f->top > sm_row_count - visible)
		f->top = Q_max(0, sm_row_count - visible);
	for (int i = f->top; i < sm_row_count && i < f->top + visible; i++)
	{
		const sm_row_t *r = &sm_rows[i];
		int ry = top + (i - f->top) * row_h, valx = x + w - 28;
		qboolean focused = i == f->cursor && SM_Selectable(r);
		if (r->type == R_SPACER)
			continue;
		if (r->type == R_HEADER)
		{
			SM_Text(x + 16, ry + 4, r->label, true, chars, 1);
			SM_Fill(x + 16, ry + 13, w - 44, 1, PP_UI_EDGE);
			continue;
		}
		if (focused)
		{
			focus = r;
			SM_Fill(x + 12, ry, w - 36, row_h - 1, PP_UI_FOCUS);
			SM_Fill(x + 12, ry, 3, row_h - 1, PP_UI_BRASS);
		}
		/* The arrow pair takes 22 pixels. Include the gap in the 24-pixel allowance. */
		int slider_width = w < 360 ? 32 : 96;
		int value_chars = r->locked ? 6 : r->type == R_TOGGLE ? 5 :
			r->type == R_SLIDER ? slider_width / 8 + 7 :
			Q_min((int)strlen(r->value), chars / 2) + (focused && *r->left ? 3 : 1);
		SM_Text(x + 24, ry + 3, r->label, r->type == R_INFO || r->locked || (r->accent && !focused),
			Q_max(1, (valx - x - 24) / 8 - value_chars), 1);
		if (r->locked)
		{
			SM_TextRight(valx, ry + 3, "admin", true, 8);
			continue;
		}
		switch (r->type)
		{
			case R_TOGGLE:
			{
				int pw = 32;
				SM_Box(valx - pw, ry + 1, pw, row_h - 3, r->on ? PP_UI_FOCUS : PP_UI_SURFACE, r->on ? PP_UI_BRASS : PP_UI_EDGE);
				if (r->on)
					SM_Fill(valx - pw + 3, ry + 4, 3, row_h - 9, PP_UI_BRASS);
				SM_Text(valx - pw + (r->on ? 12 : 4), ry + 3, r->on ? "ON" : "OFF", r->on, 3, 1);
				break;
			}
			case R_SLIDER:
			{
				int bw = slider_width, bx = valx - bw - 48;
				SM_Fill(bx, ry + 5, bw, 4, PP_UI_ROW);
				SM_Fill(bx, ry + 5, (int)(bw * Q_clamp(r->fraction, 0.0f, 1.0f)), 4, PP_UI_BRASS);
				SM_Fill(bx + (int)((bw - 2) * Q_clamp(r->fraction, 0.0f, 1.0f)), ry + 2, 3, 10, PP_UI_EDGE);
				SM_TextRight(valx, ry + 3, r->value, false, 6);
				break;
			}
			case R_VALUE:
				if (focused && *r->left)
				{
					int n = SM_TextRight(valx - 10, ry + 3, r->value, false, chars / 2 - 2);
					SM_Text(valx - n - 22, ry + 3, "<", true, 1, 1);
					SM_Text(valx - 6, ry + 3, ">", true, 1, 1);
				}
				else
					SM_TextRight(valx, ry + 3, r->value, false, chars / 2 - 2);
				break;
			default:
				if (*r->value)
					SM_TextRight(valx, ry + 3, r->value, r->type == R_INFO, chars / 2 - 2);
				break;
		}
	}
	/* scrollbar */
	if (sm_row_count > visible)
	{
		int track = bottom - top, thumb = Q_max(12, track * visible / sm_row_count);
		int pos = (track - thumb) * f->top / Q_max(1, sm_row_count - visible);
		SM_Fill(x + w - 14, top, 3, track, PP_UI_ROW);
		SM_Fill(x + w - 14, top + pos, 3, thumb, PP_UI_BRASS);
	}

	/* the focused row's help, then the keys and the last message */
	SM_Fill(x + 12, y + h - 42, w - 24, 1, PP_UI_EDGE);
	if (focus)
		SM_Text(x + 16, y + h - 36, focus->locked ? "Log in as admin to change this (Server > Log in)." : focus->hint,
			false, chars + 2, 1);
	SM_Fill(x + 1, y + h - 20, w - 2, 19, PP_UI_ROW);
	if (sm.toast[0] && Sys_Milliseconds() - sm.toast_time < 5000)
		SM_Text(x + 12, y + h - 14, sm.toast, true, chars + 2, 1);
	else
		SM_Text(x + 12, y + h - 14, chars < 32 ? "< > CHANGE   A SELECT" :
			"UP/DOWN select   LEFT/RIGHT change   ENTER open   ESC back", true, chars + 2, 1);

	/* overlays */
	if (sm_confirm.active || sm_input.active)
	{
		int bw = Q_min(w - 60, 440), bh = 70, bx = (vw - bw) / 2, by = (vh - bh) / 2;
		SM_Fill(bx + 4, by + 4, bw, bh, 0);
		SM_Box(bx, by, bw, bh, PP_UI_ROW, PP_UI_BRASS);
		SM_Fill(bx, by, bw, 3, PP_UI_BRASS);
		if (sm_confirm.active)
		{
			SM_Text(bx + 14, by + 16, sm_confirm.text, false, (bw - 28) / 8, 1);
			SM_Text(bx + 14, by + 46, "ENTER: yes      ESC: no", true, (bw - 28) / 8, 1);
		}
		else
		{
			char shown[72];
			int n = (int)strlen(sm_input.buffer);
			SM_Text(bx + 14, by + 12, sm_input.prompt, true, (bw - 28) / 8, 1);
			SM_Box(bx + 12, by + 28, bw - 24, 16, PP_UI_SURFACE, PP_UI_EDGE);
			if (sm_input.mask)
			{
				memset(shown, '*', Q_min(n, (int)sizeof(shown) - 1));
				shown[Q_min(n, (int)sizeof(shown) - 1)] = 0;
			}
			else
				Q_strlcpy(shown, sm_input.buffer, sizeof(shown));
			n = SM_Text(bx + 16, by + 32, shown, false, (bw - 40) / 8, 1);
			if ((Sys_Milliseconds() / 300) & 1)
				SM_Fill(bx + 17 + n, by + 31, 7, 10, PP_UI_BRASS);
			SM_Text(bx + 14, by + 52, "ENTER: done      ESC: cancel", true, (bw - 28) / 8, 1);
		}
	}
}

/* ------------------------------------------------------------------------
 * Keys
 * ---------------------------------------------------------------------- */

static void
SM_SubmitInput(const char *value)
{
	char command[256];
	Com_sprintf(command, sizeof(command), sm_input.template_, value);
	memset(&sm_input, 0, sizeof(sm_input));
	SM_Run(command);
}

static const char *
SM_Key(int key)
{
	sm_frame_t *f = &sm_stack[sm_depth - 1];
	int menu_key = Key_GetMenuKey(key);
	sm_row_t *r;

	if (sm_confirm.active)
	{
		if (menu_key == K_ENTER || key == 'y' || key == 'Y')
		{
			sm_confirm.active = false;
			SM_Run(sm_confirm.command);
			return menu_in_sound;
		}
		if (menu_key == K_ESCAPE || key == 'n' || key == 'N')
		{
			sm_confirm.active = false;
			return menu_out_sound;
		}
		return NULL;
	}
	if (sm_input.active)
	{
		int n = (int)strlen(sm_input.buffer);
		if (menu_key == K_ENTER)
		{
			SM_SubmitInput(sm_input.buffer);
			return menu_in_sound;
		}
		if (menu_key == K_ESCAPE)
		{
			memset(&sm_input, 0, sizeof(sm_input));
			return menu_out_sound;
		}
		if (menu_key == K_BACKSPACE && n)
			sm_input.buffer[n - 1] = 0;
		else if (sm_input.numeric ? key >= '0' && key <= '9' && n < 4 :
			Keyboard_CommandChar(key) && n < (int)sizeof(sm_input.buffer) - 1)
		{
			sm_input.buffer[n] = (char)key;
			sm_input.buffer[n + 1] = 0;
		}
		return NULL;
	}

	SM_Build();
	r = f->cursor >= 0 && f->cursor < sm_row_count ? &sm_rows[f->cursor] : NULL;
	switch (key)
	{
		case K_PGUP:
		case K_MWHEELUP:
			for (int i = 0; i < (key == K_PGUP ? 10 : 3); i++)
			{
				int c = f->cursor - 1;
				while (c >= 0 && !SM_Selectable(&sm_rows[c]))
					c--;
				if (c >= 0)
					f->cursor = c;
			}
			return menu_move_sound;
		case K_PGDN:
		case K_MWHEELDOWN:
			for (int i = 0; i < (key == K_PGDN ? 10 : 3); i++)
			{
				int c = f->cursor + 1;
				while (c < sm_row_count && !SM_Selectable(&sm_rows[c]))
					c++;
				if (c < sm_row_count)
					f->cursor = c;
			}
			return menu_move_sound;
	}
	switch (menu_key)
	{
		case K_ESCAPE:
		case K_BACKSPACE:
			if (sm_depth > 1)
			{
				sm_depth--;
				return menu_out_sound;
			}
			M_PopMenu();
			return menu_out_sound;
		case K_UPARROW:
		case K_DOWNARROW:
		{
			int dir = menu_key == K_UPARROW ? -1 : 1, c = f->cursor;
			for (int i = 0; i < sm_row_count; i++)
			{
				c = (c + dir + sm_row_count) % sm_row_count;
				if (SM_Selectable(&sm_rows[c]))
					break;
			}
			f->cursor = c;
			return menu_move_sound;
		}
		case K_LEFTARROW:
		case K_RIGHTARROW:
			if (!r || !SM_Selectable(r))
				return NULL;
			if (r->locked)
			{
				SM_Toast("Admins only. Log in from the first page.");
				return NULL;
			}
			SM_Run(menu_key == K_LEFTARROW ? r->left : r->right);
			return menu_move_sound;
		case K_ENTER:
			if (!r || !SM_Selectable(r))
				return NULL;
			SM_Run(r->locked ? "?Admin password|cmd ppmenu login \"%s\"|1" : r->enter);
			if (sm_input.active && Keyboard_Wanted(key))
			{
				sm_input.active = false;
				Keyboard_Open(sm_input.prompt, "", sm_input.numeric ? 5 : sizeof(sm_input.buffer),
					sm_input.numeric ? KB_NUMBER : KB_COMMAND, sm_input.mask, SM_SubmitInput);
				return NULL;
			}
			return menu_in_sound;
	}
	return NULL;
}

static void
M_Menu_Server_f(void)
{
	static float connection = -1;
	if (cls.state == ca_active && connection != cls.connect_time)
	{
		/* a new connection: nothing we knew still holds */
		memset(&sm, 0, sizeof(sm));
		connection = cls.connect_time;
	}
	sm_depth = 1;
	memset(&sm_stack[0], 0, sizeof(sm_stack[0]));
	sm_confirm.active = sm_input.active = false;
	s_server_menu.draw = SM_Draw;
	s_server_menu.key = SM_Key;
	SM_Request("hello");
	M_PushMenu(&s_server_menu);
}

static void
SM_RegisterCommands(void)
{
	Cmd_AddCommand("servermenu", M_Menu_Server_f);
	Cmd_AddCommand("rconmenu", M_Menu_Server_f);
#define SERVER_REPLY(name, handler) Cmd_AddCommand(name, handler);
#include "server_replies.inc"
#undef SERVER_REPLY
}
