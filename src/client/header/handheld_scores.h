#ifndef CL_HANDHELD_SCORES_H
#define CL_HANDHELD_SCORES_H

typedef struct
{
	const char *name;
	int score, ping, minutes;
	int local; /* -1 remote, 0 you, 1..4 split-screen player */
} handheld_score_t;

qboolean SCR_UseHandheldScores(int width, int height);
void SCR_DrawHandheldScores(const handheld_score_t *rows, int count, int x, int y, int width, int height);

#endif
