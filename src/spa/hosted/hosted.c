/* spa-gg: what spa's runtime asks of a hosted C library besides SDCC's (src/spa/hosted/stdio.h, stdlib.h;
   docs/spa_decomp_notes.md, 10). The runtime reaches these only on its fault paths, after its host's fault (the
   board's spa_stop, which never comes back): they write nothing, and _Exit stops where it is */
#include <stdio.h>
#include <stdlib.h>

struct spa_gg_file
{
	char none;
};

static struct spa_gg_file no_file;
FILE *const stderr = &no_file;
FILE *const stdout = &no_file;

int fprintf(FILE *file, const char *format, ...)
{
	(void)file;
	(void)format;
	return 0;
}

int snprintf(char *text, size_t size, const char *format, ...)
{
	(void)format;
	if (size)
		text[0] = '\0';
	return 0;
}

int fflush(FILE *file)
{
	(void)file;
	return 0;
}

void _Exit(int status)
{
	(void)status;
	for (;;)
		;
}
