/*
 * verify.c - tests used to check the AI reviewer's claims
 *
 * Build (from the repository root):
 *   gcc -std=gnu99 -Wno-format *.c review_tests/verify.c -o verify
 * Run:
 *   ./verify compare          compare _printf with glibc printf
 *   ./verify trail_mine       "abc%" with _printf  (prints abc, returns -1)
 *   ./verify trail_libc       "abc%" with printf   (prints nothing, returns -1)
 *   strace -e trace=write ./verify hello     count write() calls (13)
 *   strace -e trace=write ./verify intmin    count write() calls (11)
 *   ./verify bench > /tmp/out ; ./verify bench | cat > /dev/null
 */
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <time.h>
#include "../main.h"

#define T(...) do { int a, b; fflush(stdout); a = _printf(__VA_ARGS__); \
	fflush(stdout); printf(" | "); b = printf(__VA_ARGS__); \
	printf("  => _printf=%d printf=%d %s\n", a, b, a == b ? "OK" : "DIFF"); \
} while (0)

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (t.tv_sec + t.tv_nsec / 1e9);
}

int main(int ac, char **av)
{
	const char *m = ac > 1 ? av[1] : "compare";
	double t0, t1, t2;
	int i, r;

	if (!strcmp(m, "compare"))
	{
		T("Hello %s, %c%c%c 100%%", "Holberton", 'S', 'A', '!');
		T("%d %i", INT_MIN, INT_MAX);
		T("[%s]", (char *)NULL);
		T("%r");
		T("%c", '\0');
		T("%5d", 42);
		printf("NULL format: _printf=%d\n", _printf(NULL));
	}
	else if (!strcmp(m, "hello"))
		_printf("Hello, World\n");
	else if (!strcmp(m, "intmin"))
		_printf("%d", INT_MIN);
	else if (!strcmp(m, "trail_mine"))
	{
		r = _printf("abc%");
		fprintf(stderr, "[ret %d]\n", r);
	}
	else if (!strcmp(m, "trail_libc"))
	{
		r = printf("abc%");
		fflush(stdout);
		fprintf(stderr, "[ret %d]\n", r);
	}
	else if (!strcmp(m, "bench"))
	{
		t0 = now();
		for (i = 0; i < 100000; i++)
			_printf("Line %d: %s %c\n", i, "Holberton", 'X');
		t1 = now();
		for (i = 0; i < 100000; i++)
			printf("Line %d: %s %c\n", i, "Holberton", 'X');
		fflush(stdout);
		t2 = now();
		fprintf(stderr, "_printf %.3fs  printf %.3fs  x%.0f\n",
			t1 - t0, t2 - t1, (t1 - t0) / (t2 - t1));
	}
	return (0);
}
