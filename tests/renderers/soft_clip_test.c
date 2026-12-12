/* Exercise software 2D pic clipping across negative, partial, scaled, and offscreen bounds. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/client/refresh/soft/sw_draw.c"

pixel_t *vid_buffer;
int vid_buffer_width = 64;
int vid_buffer_height = 48;
refimport_t ri;

static int bad_coord_prints;
static byte test_pixels[16 * 16];

void VID_DamageBuffer(int u, int v)
{
	assert(u >= 0 && u <= vid_buffer_width);
	assert(v >= 0 && v <= vid_buffer_height);
}

byte *Get_BestImageSize(const image_t *image, int *req_width, int *req_height)
{
	*req_width = image->width;
	*req_height = image->height;
	return image->pixels[0];
}

struct image_s *R_FindPic(const char *name, findimage_t find_image)
{
	(void)name;
	(void)find_image;
	return NULL;
}

image_t *R_FindImage(const char *name, imagetype_t type)
{
	(void)name;
	(void)type;
	return NULL;
}

void Com_Printf(const char *fmt, ...)
{
	char msg[256];
	va_list args;

	va_start(args, fmt);
	vsnprintf(msg, sizeof(msg), fmt, args);
	va_end(args);
	if (strstr(msg, "bad coordinates"))
	{
		bad_coord_prints++;
	}
}

void Com_VPrintf(int print_level, const char *fmt, va_list argptr)
{
	(void)print_level;
	(void)fmt;
	(void)argptr;
}

void Sys_Error(const char *error, ...)
{
	(void)error;
	abort();
}

int main(void)
{
	image_t pic = {0};

	vid_buffer = malloc((size_t)(vid_buffer_width * vid_buffer_height));
	assert(vid_buffer != NULL);
	memset(test_pixels, 42, sizeof(test_pixels));
	test_pixels[0] = TRANSPARENT_COLOR;
	pic.width = pic.asset_width = 16;
	pic.height = pic.asset_height = 16;
	pic.pixels[0] = test_pixels;

	for (int transparent = 0; transparent <= 1; transparent++)
	{
		pic.transparent = transparent;
		for (int opacity = 8; opacity <= 16; opacity += 8)
		{
			ui_opacity = opacity;
			memset(vid_buffer, 0, (size_t)(vid_buffer_width * vid_buffer_height));

			/* Top-left negative overflow, 1:1 and scaled */
			RE_Draw_StretchPicImplementation(-8, -8, 16, 16, &pic);
			RE_Draw_StretchPicImplementation(-10, -6, 32, 24, &pic);

			/* Bottom-right overflow, 1:1 and scaled */
			RE_Draw_StretchPicImplementation(56, 40, 16, 16, &pic);
			RE_Draw_StretchPicImplementation(48, 32, 32, 32, &pic);

			/* Completely off-screen and degenerate sizes */
			RE_Draw_StretchPicImplementation(-32, 0, 16, 16, &pic);
			RE_Draw_StretchPicImplementation(64, 48, 16, 16, &pic);
			RE_Draw_StretchPicImplementation(0, 0, 0, 16, &pic);
			RE_Draw_StretchPicImplementation(0, 0, 16, -4, &pic);
			RE_Draw_StretchPicImplementation(0, 0, 16, 16, NULL);
		}
	}

	/* Verify bottom-right 1:1 clipped draw actually wrote inside visible pixels. */
	memset(vid_buffer, 0, (size_t)(vid_buffer_width * vid_buffer_height));
	pic.transparent = false;
	ui_opacity = 16;
	RE_Draw_StretchPicImplementation(56, 40, 16, 16, &pic);
	assert(vid_buffer[47 * vid_buffer_width + 63] == 42);
	assert(bad_coord_prints == 0);

	free(vid_buffer);
	puts("ref_soft 2D clipping passed");
	return 0;
}
