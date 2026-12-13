/*
 * Codelab step 3: read a GPS receiver. Collects NMEA 0183 sentences from the port, checks
 * each checksum, and prints position status and speed from $GPRMC.
 * The far end must be a GPS (scripts/gps_sim.py on the host).
 *
 *   ./step3_nmea [/dev/ser2] [seconds]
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

	double t0 = now_s();
	while (now_s() - t0 < seconds) {
		char c;
		/* One byte at a time, waiting at most 500 ms: simple, and fine at 9600 baud. */
		int n = sp_blocking_read(port, &c, 1, 500);
		if (n < 0)
			break;
		if (n == 0)
			continue;
		if (c == '$')
			len = 0; /* a sentence starts: drop any partial one */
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
	sp_close(port);
	sp_free_port(port);
	return 0;
}
