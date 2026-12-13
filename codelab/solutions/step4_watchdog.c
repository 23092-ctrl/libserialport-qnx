/*
 * Codelab step 4, solution: step 3 plus a watchdog. Instead of reading byte by byte, the
 * program waits for data with sp_wait() and a 1 s timeout; if the timeout passes with no
 * data, the receiver has gone silent (cable unplugged, receiver dead) and it says so once,
 * then once again when data comes back.
 *
 *   ./step4_watchdog [/dev/ser2] [seconds]
 */
#include <libserialport.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_s(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

/* True if "$BODY*HH" carries the right checksum: XOR of the bytes between $ and *. */
static int checksum_ok(const char *s)
{
	const char *star = strchr(s, '*');
	unsigned sum = 0;

	if (s[0] != '$' || !star || strlen(star) < 3)
		return 0;
	for (const char *p = s + 1; p < star; p++)
		sum ^= (unsigned char)*p;
	return sum == strtoul(star + 1, NULL, 16);
}

/* Field i (0 = sentence name) of a comma-separated sentence, copied into out. */
static void field(const char *s, int i, char *out, size_t len)
{
	while (i-- > 0 && (s = strchr(s, ',')))
		s++;
	if (!s) {
		out[0] = '\0';
		return;
	}
	size_t n = strcspn(s, ",*");
	if (n >= len)
		n = len - 1;
	memcpy(out, s, n);
	out[n] = '\0';
}

/* Called for every complete line received. */
static void on_sentence(const char *s, double t)
{
	char status[4], knots[16];

	if (!checksum_ok(s)) {
		printf("[%5.1f s] bad checksum: %s\n", t, s);
		return;
	}
	if (strncmp(s, "$GPRMC,", 7))
		return;
	field(s, 2, status, sizeof(status));
	field(s, 7, knots, sizeof(knots));
	printf("[%5.1f s] RMC  fix %s  speed %s kn\n", t, status[0] == 'A' ? "valid" : "LOST ",
	       knots);
}

int main(int argc, char **argv)
{
	const char *name = argc > 1 ? argv[1] : "/dev/ser2";
	double seconds = argc > 2 ? atof(argv[2]) : 10;
	struct sp_port *port;
	char line[128];
	size_t len = 0;

	if (sp_get_port_by_name(name, &port) != SP_OK || sp_open(port, SP_MODE_READ_WRITE) != SP_OK) {
		fprintf(stderr, "cannot open %s: %s\n", name, sp_last_error_message());
		return 1;
	}
	sp_set_baudrate(port, 9600);
	sp_set_bits(port, 8);
	sp_set_parity(port, SP_PARITY_NONE);
	sp_set_stopbits(port, 1);
	sp_flush(port, SP_BUF_INPUT);

	struct sp_event_set *events;
	sp_new_event_set(&events);
	sp_add_port_events(events, port, SP_EVENT_RX_READY);

	enum { SILENCE_MS = 1000 };
	int silent = 0;
	double t0 = now_s();
	while (now_s() - t0 < seconds) {
		char buf[256];
		/* Sleep until bytes arrive, or SILENCE_MS pass: no polling, no busy loop. */
		if (sp_wait(events, SILENCE_MS) != SP_OK)
			break;
		int n = sp_nonblocking_read(port, buf, sizeof(buf));
		if (n < 0)
			break;
		if (n == 0) {
			if (!silent)
				printf("[%5.1f s] GPS SILENT: no data for %d ms\n", now_s() - t0, SILENCE_MS);
			silent = 1;
			continue;
		}
		if (silent)
			printf("[%5.1f s] GPS back\n", now_s() - t0);
		silent = 0;
		for (int i = 0; i < n; i++) {
			char c = buf[i];
			if (c == '$')
				len = 0;
			if (c == '\r' || c == '\n') {
				if (len) {
					line[len] = '\0';
					on_sentence(line, now_s() - t0);
				}
				len = 0;
			} else if (len < sizeof(line) - 1) {
				line[len++] = c;
			}
		}
	}
	sp_free_event_set(events);
	sp_close(port);
	sp_free_port(port);
	return 0;
}
