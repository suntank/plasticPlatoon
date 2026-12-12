/*
 * sv_enforcetime: a client may run no more usercmd time than real time has
 * passed. Credit is earned from the wall clock at the moment a command
 * arrives, so a server hitch cannot make honest clients look fast, and up to
 * CMD_CREDIT_MAX is banked, so packets that were delayed and arrive together
 * are still honoured.
 *
 * GPL version 2 or later.
 */

#ifndef SV_CMDTIME_H
#define SV_CMDTIME_H

#define CMD_CREDIT_MAX 1000

/* Earns the time since *clock, then spends what a command of `msec` may run:
 * all of it, or the credit left when it costs more (0: drop the command). */
static inline int
SV_SpendCommandTime(int *credit, int *clock, int now, int msec)
{
	int elapsed = *clock ? (int)((unsigned int)now - (unsigned int)*clock) : 0;

	*clock = now ? now : 1;
	*credit += elapsed > 0 ? elapsed : 0;

	if (*credit > CMD_CREDIT_MAX)
	{
		*credit = CMD_CREDIT_MAX;
	}

	if (msec > *credit)
	{
		msec = *credit > 0 ? *credit : 0;
	}

	*credit -= msec;
	return msec;
}

#endif
