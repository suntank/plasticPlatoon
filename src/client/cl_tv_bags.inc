/* TV collection pages use one row of the server's grid and a large preview.
 * Up/down changes the row and left/right moves the focus within it. Never
 * shrink the original 320-pixel sheet into a half-height player viewport. */
static void
SCR_TVBags(int x, int y, int w, int h, int row, int series, int balance, int pellets,
	const int *owned, const int *equipped, const byte *guns, unsigned available, unsigned style,
	const char *other, const char *receipt, qboolean pad, int seconds, int field, int total,
	const int *count)
{
	const int unit = w >= 512 && h >= 380 ? 2 : 1;
	const int margin = 6 * unit, inner = w - 2 * margin;
	const int end = y + h;
	const char *confirm = pad ? "A" : "Enter";
	const char *heading = "Collection", *name = "", *action = "";
	const char *keys = pad ? "X Unlocks  Y Bags" : "C Unlocks  B Bags";
	const char *shortcuts = pad ? "RS Series  LT Guns  LS Style" : "R Series  G Guns  V Style";
	char meter[32], category[64], detail[64], status[64], tier[48], picture[MAX_QPATH] = "";
	char tiles[BAG_DROPS][MAX_QPATH] = {{0}};
	int columns = 0, focus = -1, checked = -1;
	int slot = -1, paint = 0;
	qboolean reveal = false;
	const int per = series ? BAG_SECOND : BAG_COUNT;
	Com_sprintf(meter, sizeof(meter), "S%d %d/%d", series + 1, total, per * BAG_SLOTS);

	if (row == 0 || row == BAG_DONE)
	{
		heading = "Blind bags";
		Com_sprintf(category, sizeof(category), "Series %02d   %d pellets", series + 1, pellets);
		name = row == BAG_DONE ? "Finished?" : "Blind bag";
		Com_sprintf(detail, sizeof(detail), "%d Sprues", balance);
		Com_sprintf(status, sizeof(status), "%s%s", field && field < FIELD_USED ?
			"Next spawn: " : "", Bag_FieldName(field));
		action = row == BAG_DONE ? (seconds == -2 ? "Close" : seconds == -1 ? "Respawn" : "Ready") :
			total == per * BAG_SLOTS && field ? "Series complete" :
			balance < BAG_PRICE ? "Need 25 Sprues" : "Open for 25 Sprues";
		keys = pad ? "X Skins  RS Series" : "C Skins  R Series";
		shortcuts = pad ? "LT Guns  LS Style  Y Bags" : "G Guns  V Style  B Bags";
	}
	else if (row >= BAG_STYLE)
	{
		if (strlen(other) != BAG_OTHER || strspn(other, "0123") != BAG_OTHER) return;
		int selected = row - BAG_STYLE;
		const int skins = Bag_SkinCount(owned, BAG_ALL_DROPS);
		const int classic = Bag_SkinCount(owned, BAG_MASK);
		const unsigned flag = 1u << selected;
		heading = "Style";
		name = style_names[selected];
		Com_sprintf(meter, sizeof(meter), "%d/%d skins", skins, BAG_SLOTS * BAG_DROPS);
		Com_sprintf(category, sizeof(category), "%s   %d/%d", selected < 3 ? "Soldier" :
			selected < 6 ? "Effect" : "Scoreboard", selected + 1, BAG_STYLES);
		Q_strlcpy(detail, style_details[selected], sizeof(detail));
		if (selected == 7)
		{
			int wall = classic, possible = BAG_TOTAL;
			for (int i = 0; i < BAG_OTHER; ++i)
			{
				if (other[i] != '0') ++possible;
				if (other[i] >= '2') ++wall;
			}
			Com_sprintf(status, sizeof(status), "Original wall   %d/%d", wall, possible);
		}
		else if (selected == 6)
			Com_sprintf(status, sizeof(status), "Series 01   %d/%d", classic, BAG_TOTAL);
		else
			Com_sprintf(status, sizeof(status), "Skins   %d/%d", skins, (selected + 1)*4);
		if (available & flag)
			Q_strlcpy(status, style & flag ? "Equipped" : "Unlocked", sizeof(status));
		action = !(available & flag) ? "Milestone locked" : style & flag ? "Remove" : "Equip";
		keys = pad ? "X Skins  Y Bags" : "C Skins  B Bags";
		shortcuts = pad ? "LS Skins  LT Guns" : "V Skins  G Guns";
		Q_strlcpy(picture, available & flag ? va("bags/style%d.png", selected) :
			"bags/locked.png", sizeof(picture));
		/* Style uses two groups of four. Horizontal input swaps the group. */
		columns = BAG_STYLES;
		focus = selected;
		for (int i = 0; i < columns; ++i)
			Q_strlcpy(tiles[i], available & (1u << i) ? va("bags/style%d.png", i) :
				"bags/locked.png", sizeof(tiles[i]));
	}
	else if (row >= BAG_ARMORY)
	{
		int gun = (row - BAG_ARMORY) / BAG_GUN_COLS;
		int shared = equipped[BAG_WEAPON];
		columns = BAG_GUN_COLS;
		focus = (row - BAG_ARMORY) % columns;
		int choice = Bag_ColumnPaint(series, focus);
		int finish = Bag_GunPaint(shared, choice);
		qboolean locked = !Bag_CanEquip(owned[BAG_WEAPON], choice);
		heading = "Armory";
		Com_sprintf(category, sizeof(category), "Gun %d/%d   Series %02d", gun+1, BAG_GUNS, series+1);
		name = gun_names[gun];
		Q_strlcpy(detail, locked ? "Locked finish" : bag_names[finish], sizeof(detail));
		Com_sprintf(status, sizeof(status), "%s%s", locked ? "Unlock the weapon skin" :
			!choice ? "Follows weapon default" : choice == BAG_ORIGINAL ?
			"Always use original" : "Only this weapon", guns[gun] == choice ? " / Equipped" : "");
		action = locked ? "Weapon skin locked" : choice && choice != guns[gun] ? "Equip" : "Use default";
		keys = pad ? "LT Skins  Y Bags" : "G Skins  B Bags";
		shortcuts = pad ? "RS Series  LS Style" : "R Series  V Style";
		Q_strlcpy(picture, locked ? "bags/locked.png" :
			va("bags/armory/%d_%d.png", gun, finish), sizeof(picture));
		for (int i = 0; i < columns; ++i)
		{
			int id = Bag_ColumnPaint(series, i), n = Bag_GunPaint(shared, id);
			Q_strlcpy(tiles[i], !Bag_CanEquip(owned[BAG_WEAPON], id) ? "bags/locked.png" :
				n ? va("bags/armory/t%d_%d.png", gun, n) :
				va("bags/armory/%d_0.png", gun), sizeof(tiles[i]));
			if (guns[gun] == id) checked = i;
		}
	}
	else if (row >= BAG_WALL)
	{
		if (strlen(other) != BAG_OTHER || strspn(other, "0123") != BAG_OTHER) return;
		int group = Bag_Group(row, &focus), page = Bag_GroupPage(group);
		int found = Bag_SkinCount(owned, BAG_ALL_DROPS), possible = BAG_DROPS * BAG_SLOTS;
		for (int i = 0; i < BAG_OTHER; ++i)
		{
			if (other[i] != '0') ++possible;
			if (other[i] >= '2') ++found;
		}
		heading = "Unlocks";
		Com_sprintf(meter, sizeof(meter), "%d/%d", found, possible);
		columns = Bag_GroupSize(group);
		Com_sprintf(category, sizeof(category), "%s   %d/%d", group_names[group], focus+1, columns);
		Com_sprintf(status, sizeof(status), "Group %d of %d", group+1, BAG_GROUPS);
		for (int i = 0; i < columns; ++i)
		{
			char state = group < BAG_SLOTS ? (equipped[group] == i+1 ? '3' :
				owned[group] & (1 << i) ? '2' : '1') :
				other[row - focus + i - BAG_WALL - BAG_SLOTS * BAG_DROPS];
			const char *art = "bags/locked.png";
			if (state >= '2')
			{
				if (page == QM_PAGE_BAGS) art = va("bags/tile%d_%d.png", group, i+1);
				else if (page == QM_PAGE_UPGRADES) art = SCR_QMArtName(true, group-BAG_GEAR, i+1);
				else art = SCR_QMUnlockArt(page, i)->icon;
			}
			Q_strlcpy(tiles[i], art, sizeof(tiles[i]));
			if (state == '3') checked = i;
			if (i != focus) continue;
			Q_strlcpy(picture, state >= '2' && QM_UnlockRows(page) ?
				SCR_QMUnlockArt(page, i)->portrait : art, sizeof(picture));
			Q_strlcpy(detail, state == '0' ? "Disabled" : state == '1' ? "Locked" :
				state == '3' ? "Equipped" : "Owned", sizeof(detail));
			if (state < '2') name = "Unknown";
			else if (page == QM_PAGE_BAGS) name = bag_names[i+1];
			else if (page == QM_PAGE_UPGRADES)
			{
				Com_sprintf(tier, sizeof(tier), "%s Tier %d", pp_upgrades[group-BAG_GEAR].name, i+1);
				name = tier;
			}
			else name = PP_OfferCatalog(page)[Bag_OfferId(page, i)].name;
		}
		action = "View";
		keys = pad ? "X Skins  Y Bags" : "C Skins  B Bags";
		shortcuts = pad ? "D-pad Move" : "Arrows Move";
	}
	else
	{
		reveal = row > BAG_TOTAL;
		slot = ((row - 1) % BAG_TOTAL) / BAG_COUNT;
		focus = (row-1) % BAG_COUNT;
		paint = focus + 1 + series*BAG_COUNT;
		qboolean locked = !(owned[slot] & (1 << (paint-1)));
		qboolean reward = paint > BAG_DROPS;
		if (locked && reveal) return;
		columns = BAG_COUNT;
		Com_sprintf(category, sizeof(category), "%s  %d/%d  #%02d", group_names[slot], count[slot], per, paint);
		name = locked ? "Unknown" : bag_names[paint];
		Q_strlcpy(detail, locked && reward ? "Milestone reward" : locked ? "Locked" :
			equipped[slot] == paint ? "Equipped" : reveal ? "Revealed" : "Preview", sizeof(detail));
		if (locked && reward)
			Q_strlcpy(status, paint == BAG_HOLO ? "Finish Series 01" : "Finish original wall", sizeof(status));
		else Com_sprintf(status, sizeof(status), "%d pellets", pellets);
		action = locked && reward ? "View milestone" : locked ?
			(pellets >= BAG_CRAFT ? "Craft for 5 pellets" : "Need 5 pellets") :
			equipped[slot] != paint ? "Equip" : reveal ? "View collection" : "Unequip";
		if (locked && reward) confirm = pad ? "LS" : "V";
		if (locked) Q_strlcpy(picture, "bags/locked.png", sizeof(picture));
		for (int i = 0; i < columns; ++i)
		{
			int id = i+1+series*BAG_COUNT;
			Q_strlcpy(tiles[i], owned[slot] & (1 << (id-1)) ?
				va("bags/tile%d_%d.png", slot, id) : "bags/locked.png", sizeof(tiles[i]));
			if (equipped[slot] == id) checked = i;
		}
	}

	Draw_Fill(x, y, w, h, PP_UI_SURFACE);
	Draw_Fill(x, y, w, 24*unit, PP_UI_FOCUS);
	SCR_TVText(x+margin, y+12*unit-8, inner, heading, 2, true);
	int mw = strlen(meter)*8*unit;
	SCR_TVText(x+w-margin-mw, y+8*unit, mw, meter, unit, false);

	const int band = end - 72*unit;
	const int top = y + 28*unit;
	int stride = columns ? Q_min(inner/columns, (band-top)/3) : 0;
	int size = Q_min(w/3, band-top-stride-4*unit);
	int tx = x + size + 2*margin, tw = x + w - margin - tx;
	int art_y = top + (band-top-stride-size)/2;
	if (*picture) SCR_TVArt(x+margin, art_y, size, size, picture);
	else if (slot >= 0)
	{
		quartermaster_canvas_t c = {x+margin, art_y, 1, 1, false};
		SCR_QMBagPreview(&c, 0, 0, size, slot, paint, equipped, guns, reveal);
	}
	else
	{
		int foil = size*137/183;
		int fx = x+margin+(size-foil)/2;
		SCR_TVArt(fx, art_y, foil, size, "bags/foil.png");
		if (series) SCR_TVArt(fx, art_y, foil, size, "bags/foil2.png");
	}
	/* Keep the full name when a long weapon or perk spans two lines.
	 * A long word needs a native 8px cell if it cannot fit in two 16px rows. */
	int length;
	const char *second = SCR_CenterLine(name, tw/16, &length);
	int name_scale = (int)strlen(second) <= tw/16 ? 2 : 1;
	int lines = (int)strlen(name)*8*name_scale > tw ? 2 : 1;
	int name_height = (8*name_scale + 2)*lines - 2;
	int body = top + (band-top-stride-22*unit-name_height)/2;
	SCR_TVText(tx, body, tw, category, unit, true);
	SCR_TVWrap(tx, body+11*unit, tw, name, name_scale, lines, false);
	SCR_TVText(tx, body+14*unit+name_height, tw, detail, unit, true);
	for (int i = 0; i < columns; ++i)
	{
		int left = x + (w - columns*stride)/2 + i*stride;
		int ty = band - stride;
		Draw_Fill(left, ty, stride, stride, focus == i ? PP_UI_BRASS : PP_UI_ROW);
		SCR_TVArt(left+2*unit, ty+2*unit, stride-4*unit, stride-4*unit, tiles[i]);
		if (checked == i || (row >= BAG_STYLE && row < BAG_DONE && (style & (1u << i))))
			SCR_TVArt(left+stride/2, ty+stride/2, stride/2, stride/2, "bags/check.png");
	}
	SCR_TVWrap(x+margin, band+unit, inner, *receipt ? receipt : status, unit, 2, true);
	const char *button = va("[%s] %s", confirm, action);
	qboolean large = (int)strlen(button)*16 <= inner;
	Draw_Fill(x, end-51*unit, w, 23*unit, PP_UI_FOCUS);
	Draw_Fill(x, end-51*unit, 3*unit, 23*unit, PP_UI_BRASS);
	SCR_TVText(x+margin, end-40*unit-(large ? 8 : 4), inner, button, large ? 2 : 1, true);
	SCR_TVText(x+margin, end-25*unit, inner, shortcuts, unit, false);
	SCR_TVText(x+margin, end-13*unit, inner, keys, unit, false);
	const char *back = pad ? "B Back" : "Esc Back";
	SCR_TVText(x+w-margin-(int)strlen(back)*8*unit, end-13*unit, 8*8*unit, back, unit, true);
	if (seconds >= 0)
	{
		const char *timer = va("%ds", seconds);
		int timer_width = strlen(timer)*8*unit;
		if (timer_width + (int)strlen(shortcuts)*8*unit + 4 <= inner)
			SCR_TVText(x+w-margin-timer_width, end-25*unit, timer_width, timer, unit, true);
	}
}
