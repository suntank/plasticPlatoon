/* sv_enforcetime's usercmd credit (sv_cmdtime.h): an honest client always
 * runs, a client sending more command time than real time is held to real
 * time, and a burst of delayed packets is still honoured. */
#include "../../src/server/header/sv_cmdtime.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>

/* Usercmd msec run in `seconds` by a client sending a command of `msec`
 * every `every` ms of wall clock, starting with a full bank. */
static int
Run(int seconds, int every, int msec)
{
	int credit = CMD_CREDIT_MAX, clock = 0, ran = 0;

	for (int now = 1; now <= seconds * 1000; now += every)
	{
		ran += SV_SpendCommandTime(&credit, &clock, now, msec);
	}

	return ran;
}

int
main(void)
{
	/* honest: 16 ms commands every 16 ms, all of them run */
	assert(Run(60, 16, 16) == (60000 + 15) / 16 * 16);

	/* a speed hack sending 2x real time is held to real time plus the bank */
	{
		int ran = Run(60, 16, 32);

		printf("  2x speed: %d ms of commands run in 60 s\n", ran);
		assert(ran <= 60000 + CMD_CREDIT_MAX);
		assert(ran >= 60000 - 100);
	}

	/* 255 ms commands as fast as possible: still real time */
	assert(Run(10, 1, 255) <= 10000 + CMD_CREDIT_MAX);

	/* a 500 ms hitch: the queued commands arrive together and all run */
	{
		int credit = CMD_CREDIT_MAX, clock = 0, ran = 0;

		for (int now = 1; now <= 5000; now += 16)
		{
			ran += SV_SpendCommandTime(&credit, &clock, now, 16);
		}
		for (int i = 0; i < 500 / 16; i++)
		{
			ran += SV_SpendCommandTime(&credit, &clock, 5500, 16);
		}
		assert(ran == (5000 + 15) / 16 * 16 + 500 / 16 * 16);
	}

	/* a command larger than the credit is shortened, not dropped */
	{
		int credit = 10, clock = 0;

		assert(SV_SpendCommandTime(&credit, &clock, 100, 50) == 10);
		assert(credit == 0);
		assert(SV_SpendCommandTime(&credit, &clock, 100, 50) == 0);
	}

	/* unsigned wraparound across INT_MAX -> INT_MIN does not stall credit */
	{
		int credit = 0, clock = INT_MAX - 10;

		assert(SV_SpendCommandTime(&credit, &clock, INT_MIN + 5, 16) == 16);
		assert(clock == INT_MIN + 5);
		clock = -10;
		assert(SV_SpendCommandTime(&credit, &clock, 0, 10) == 10);
		assert(clock == 1);
	}

	puts("Usercmd time is held to real time, bursts are honoured");
	return 0;
}
