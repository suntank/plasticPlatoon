/* The rate a server holds a client to (sv_rate.h). */
#include "../../src/server/header/sv_rate.h"
#include <assert.h>
#include <stdio.h>

int
main(void)
{
	/* the old 8000 default is raised to the floor */
	assert(SV_ClientRate("8000", 20000, 40000) == 20000);
	/* inside the limits: as asked */
	assert(SV_ClientRate("25000", 20000, 40000) == 25000);
	/* above the ceiling: held to it */
	assert(SV_ClientRate("100000", 20000, 40000) == 40000);
	/* no rate in userinfo: 5000, then the floor */
	assert(SV_ClientRate("", 20000, 40000) == 20000);
	assert(SV_ClientRate(NULL, 0, 0) == 5000);
	/* floor 0 keeps the old minimum of 100; ceiling 0 means none */
	assert(SV_ClientRate("50", 0, 0) == 100);
	assert(SV_ClientRate("90000", 0, 0) == 90000);
	/* a 40 Hz scaled minrate/maxrate still clamps client rate */
	assert(SV_ClientRate("25000", 80000, 160000) == 80000);
	assert(SV_ClientRate("200000", 80000, 160000) == 160000);
	puts("Client rates are held between sv_minrate and sv_maxrate");
	return 0;
}
