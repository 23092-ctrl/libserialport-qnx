/*
 * gps_monitor: reads a marine GPS receiver on QNX 8.0 through libserialport.
 *
 *   gps_monitor [-p port] [-t seconds]      (default: first /dev/ser port that is not ser1)
 *
 * Opens the port at 9600 8N1, asks the receiver for 5 fixes per second ($PMTK220,200), then
 * reads NMEA sentences: checks each checksum, decodes $GPRMC (position, speed, course) and
 * $GPGGA (fix quality, satellites), prints the position once a second, and reports what a
 * navigation stack must not miss: corrupted sentences, a lost fix, and a silent receiver.
 */
#include <libserialport.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define SILENT_MS 1000 /* no valid sentence for this long: the receiver is gone */

static double now_s(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

/* Splits an NMEA body in place at commas. Returns the number of fields. */
static int fields(char *body, char **f, int max)
{
	int n = 0;
	f[n++] = body;
	for (char *p = body; *p && n < max; p++)
		if (*p == ',') {
			*p = '\0';
			f[n++] = p + 1;
		}
	return n;
}

/* "ddmm.mmmm","N" -> signed degrees. */
static double degrees(const char *v, const char *hemi, int deg_digits)
{
	if (!*v)
		return 0;
	char d[4] = {0};
	memcpy(d, v, deg_digits);
	double x = atoi(d) + atof(v + deg_digits) / 60.0;
	return (*hemi == 'S' || *hemi == 'W') ? -x : x;
}

/* True if "$body*HH" has a valid checksum; leaves body NUL-terminated at '*'. */
static bool valid(char *line, char **body)
{
	char *star = strrchr(line, '*');
	if (line[0] != '$' || !star || strlen(star) < 3)
		return false;
	unsigned c = 0;
	for (char *p = line + 1; p < star; p++)
		c ^= (unsigned char)*p;
	*star = '\0';
	*body = line + 1;
	return (unsigned)strtoul(star + 1, NULL, 16) == c;
}

static void send_cmd(struct sp_port *port, const char *body)
{
	unsigned c = 0;
	for (const char *p = body; *p; p++)
		c ^= (unsigned char)*p;
	char line[96];
	int n = snprintf(line, sizeof line, "$%s*%02X\r\n", body, c);
	sp_blocking_write(port, line, n, 1000);
	printf("-> %s", line);
}

int main(int argc, char **argv)
{
	const char *name = NULL;
	double duration = 24;
	for (int c; (c = getopt(argc, argv, "p:t:")) != -1;) {
		if (c == 'p') name = optarg;
		else if (c == 't') duration = atof(optarg);
	}

	struct sp_port **list, *port = NULL;
	if (!name) { /* pick the first serial port that is not the console */
		sp_list_ports(&list);
		for (int i = 0; list && list[i]; i++) {
			printf("found %s: %s\n", sp_get_port_name(list[i]), sp_get_port_description(list[i]));
			if (!name && strcmp(sp_get_port_name(list[i]), "/dev/ser1"))
				name = strdup(sp_get_port_name(list[i]));
		}
		sp_free_port_list(list);
	}
	if (!name || sp_get_port_by_name(name, &port) != SP_OK || sp_open(port, SP_MODE_READ_WRITE) != SP_OK) {
		fprintf(stderr, "cannot open %s: %s\n", name ? name : "a serial port", sp_last_error_message());
		return 1;
	}
	sp_set_baudrate(port, 9600);
	sp_set_bits(port, 8);
	sp_set_parity(port, SP_PARITY_NONE);
	sp_set_stopbits(port, 1);
	sp_set_flowcontrol(port, SP_FLOWCONTROL_NONE);
	sp_flush(port, SP_BUF_INPUT); /* drop whatever arrived before we were ready */
	printf("GPS on %s, 9600 8N1\n", name);
	send_cmd(port, "PMTK220,200"); /* 5 fixes per second */

	char buf[256], line[128];
	size_t len = 0;
	unsigned ok = 0, bad = 0, rmc_n = 0;
	double start = now_s(), last_valid = start, last_print = 0;
	bool fix = false, have_fix_state = false, silent = false;
	bool synced = false; /* we may start reading in the middle of a sentence */
	double lat = 0, lon = 0, knots = 0, course = 0;
	int sats = 0, quality = 0;

	while (now_s() - start < duration) {
		int n = sp_blocking_read_next(port, buf, sizeof buf, 100);
		double t = now_s() - start;
		if (n < 0)
			break;
		if (!silent && now_s() - last_valid > SILENT_MS / 1000.0) {
			silent = true;
			printf("[%5.1f s] GPS SILENT: no valid sentence for %d ms\n", t, SILENT_MS);
		}
		for (int i = 0; i < n; i++) {
			char ch = buf[i];
			if (!synced && ch != '$')
				continue; /* skip to the start of the next sentence */
			synced = true;
			if (ch == '\r')
				continue;
			if (ch != '\n') {
				if (len < sizeof line - 1)
					line[len++] = ch;
				continue;
			}
			line[len] = '\0';
			len = 0;
			char *body, *f[20];
			if (!valid(line, &body)) {
				bad++;
				printf("[%5.1f s] bad checksum, sentence dropped (%u so far)\n", t, bad);
				continue;
			}
			ok++;
			last_valid = now_s();
			if (silent) {
				silent = false;
				printf("[%5.1f s] GPS back\n", t);
			}
			int nf = fields(body, f, 20);
			if (!strcmp(f[0], "PMTK001") && nf >= 3)
				printf("[%5.1f s] receiver acknowledged command %s (status %s)\n", t, f[1], f[2]);
			else if (!strcmp(f[0], "GPGGA") && nf >= 8) {
				quality = atoi(f[6]);
				sats = atoi(f[7]);
			} else if (!strcmp(f[0], "GPRMC") && nf >= 9) {
				rmc_n++;
				bool now_fix = f[2][0] == 'A';
				if (!have_fix_state || now_fix != fix)
					printf("[%5.1f s] %s\n", t, now_fix ? "FIX acquired" : "FIX LOST: position not valid");
				fix = now_fix;
				have_fix_state = true;
				if (fix) {
					lat = degrees(f[3], f[4], 2);
					lon = degrees(f[5], f[6], 3);
					knots = atof(f[7]);
					course = atof(f[8]);
				}
			}
		}
		if (fix && !silent && t - last_print >= 1.0) {
			last_print = t;
			printf("[%5.1f s] %.5f %.5f  %4.1f kn  course %03.0f  sats %d  quality %d\n",
			       t, lat, lon, knots, course, sats, quality);
		}
	}
	double t = now_s() - start;
	printf("%.0f s: %u valid sentences (%u RMC, %.1f/s), %u with a bad checksum\n",
	       t, ok, rmc_n, rmc_n / t, bad);
	sp_close(port);
	sp_free_port(port);
	return 0;
}
