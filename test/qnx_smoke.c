/*
 * Smoke test for libserialport on QNX 8.0.
 *
 *   qnx_smoke [port]     (default /dev/ser2; its other end must echo bytes back)
 *
 * 1. lists the serial ports with their descriptions (driver names);
 * 2. sets several baud rates, including non-standard ones, and reads them back;
 * 3. enables and disables RTS/CTS flow control and reads it back;
 * 4. sends 4 KiB through the port in chunks and checks the echo byte by byte;
 * 5. checks the queue, wait and line calls: sp_output_waiting(), sp_drain(),
 *    sp_wait() for incoming data, sp_input_waiting(), sp_get_signals(),
 *    sp_start_break()/sp_end_break(), and that sp_wait() times out on a
 *    silent line.
 */
#include <libserialport.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int failures;

static void check(const char *what, enum sp_return r)
{
	if (r < 0) {
		char *msg = sp_last_error_message();
		printf("  FAIL %s: %d (%s)\n", what, r, msg ? msg : "");
		sp_free_error_message(msg);
		failures++;
	}
}

static double now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

int main(int argc, char **argv)
{
	const char *name = argc > 1 ? argv[1] : "/dev/ser2";
	struct sp_port **list, *port;
	struct sp_port_config *cfg;

	printf("== enumeration\n");
	check("sp_list_ports", sp_list_ports(&list));
	for (int i = 0; list && list[i]; i++)
		printf("  %-12s %s\n", sp_get_port_name(list[i]),
		       sp_get_port_description(list[i]));
	sp_free_port_list(list);

	check("sp_get_port_by_name", sp_get_port_by_name(name, &port));
	check("sp_open", sp_open(port, SP_MODE_READ_WRITE));
	check("sp_new_config", sp_new_config(&cfg));

	printf("== baud rates on %s\n", name);
	const int rates[] = {9600, 115200, 230400, 250000, 460800, 921600, 31250};
	for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++) {
		int got = -1;
		enum sp_return r = sp_set_baudrate(port, rates[i]);
		if (r == SP_OK) {
			sp_get_config(port, cfg);
			sp_get_config_baudrate(cfg, &got);
		}
		printf("  set %7d -> %s, read back %d\n", rates[i],
		       r == SP_OK ? "ok" : "refused", got);
		if (r == SP_OK && got != rates[i])
			failures++;
	}

	printf("== RTS/CTS flow control\n");
	enum sp_rts rts;
	enum sp_cts cts;
	check("set rtscts", sp_set_flowcontrol(port, SP_FLOWCONTROL_RTSCTS));
	sp_get_config(port, cfg);
	sp_get_config_rts(cfg, &rts);
	sp_get_config_cts(cfg, &cts);
	printf("  enabled:  rts=%s cts=%s\n",
	       rts == SP_RTS_FLOW_CONTROL ? "flow-control" : "other",
	       cts == SP_CTS_FLOW_CONTROL ? "flow-control" : "other");
	if (rts != SP_RTS_FLOW_CONTROL || cts != SP_CTS_FLOW_CONTROL)
		failures++;
	check("set none", sp_set_flowcontrol(port, SP_FLOWCONTROL_NONE));
	sp_get_config(port, cfg);
	sp_get_config_cts(cfg, &cts);
	printf("  disabled: cts=%s\n", cts == SP_CTS_IGNORE ? "ignore" : "other");
	if (cts != SP_CTS_IGNORE)
		failures++;

	printf("== 4096 bytes through the port at 115200 8N1\n");
	check("115200", sp_set_baudrate(port, 115200));
	check("8 bits", sp_set_bits(port, 8));
	check("no parity", sp_set_parity(port, SP_PARITY_NONE));
	check("1 stop bit", sp_set_stopbits(port, 1));
	sp_flush(port, SP_BUF_BOTH);
	enum { N = 4096 };
	static unsigned char tx[N], rx[N];
	for (int i = 0; i < N; i++)
		tx[i] = (unsigned char)(i * 7 + 3);
	/* Send in 256-byte chunks and read each echo back before the next one:
	 * without flow control, devc-ser8250 drops input beyond its buffer
	 * (2048 bytes by default, its -I option), as a real line would. */
	enum { CHUNK = 256 };
	double t0 = now_ms();
	int sent = 0, got = 0;
	while (sent < N) {
		int n = sp_blocking_write(port, tx + sent, CHUNK, 2000);
		if (n <= 0)
			break;
		sent += n;
		while (got < sent) {
			int m = sp_blocking_read(port, rx + got, sent - got, 2000);
			if (m <= 0)
				break;
			got += m;
		}
		if (got < sent)
			break;
	}
	double dt = now_ms() - t0;
	int bad = 0;
	for (int i = 0; i < got; i++)
		bad += rx[i] != tx[i];
	printf("  sent %d, received %d, mismatched %d, %.0f ms\n", sent, got, bad, dt);
	if (sent != N || got != N || bad)
		failures++;

	printf("== queues, events, signals, break\n");
	{
		enum { M = 64 };
		unsigned char out[M], in[M];
		struct sp_event_set *ev;
		enum sp_signal sig;
		int waiting = -1, n = 0;

		for (int i = 0; i < M; i++)
			out[i] = (unsigned char)(0xA5 ^ i);
		sp_flush(port, SP_BUF_BOTH);
		check("sp_nonblocking_write", sp_nonblocking_write(port, out, M));
		enum sp_return q = sp_output_waiting(port);
		check("sp_output_waiting", q);
		check("sp_drain", sp_drain(port));
		enum sp_return q2 = sp_output_waiting(port);
		check("sp_output_waiting after drain", q2);
		printf("  output queue: %d before drain, %d after\n", (int)q, (int)q2);
		if (q2 != 0)
			failures++;

		check("sp_new_event_set", sp_new_event_set(&ev));
		check("sp_add_port_events", sp_add_port_events(ev, port, SP_EVENT_RX_READY));
		double t1 = now_ms();
		check("sp_wait (data)", sp_wait(ev, 2000));
		double dw = now_ms() - t1;
		/* Let the whole echo arrive, then ask how much is queued. */
		for (int i = 0; i < 100 && (waiting = sp_input_waiting(port)) < M; i++) {
			struct timespec ts = { 0, 10 * 1000 * 1000 };
			nanosleep(&ts, NULL);
		}
		check("sp_input_waiting", waiting);
		n = sp_nonblocking_read(port, in, M);
		check("sp_nonblocking_read", n);
		printf("  sp_wait returned after %.0f ms; %d bytes waiting, %d read, %s\n", dw,
		       waiting, n, n == M && !memcmp(in, out, M) ? "identical" : "DIFFERENT");
		if (waiting != M || n != M || memcmp(in, out, M) || dw > 1000)
			failures++;

		t1 = now_ms();
		check("sp_wait (silent line)", sp_wait(ev, 300));
		dw = now_ms() - t1;
		printf("  sp_wait on a silent line timed out after %.0f ms (300 asked)\n", dw);
		if (dw < 250 || dw > 1000 || sp_input_waiting(port) != 0)
			failures++;
		sp_free_event_set(ev);

		check("sp_get_signals", sp_get_signals(port, &sig));
		printf("  signals: CTS %d DSR %d DCD %d RI %d\n", !!(sig & SP_SIG_CTS),
		       !!(sig & SP_SIG_DSR), !!(sig & SP_SIG_DCD), !!(sig & SP_SIG_RI));
		check("sp_start_break", sp_start_break(port));
		struct timespec ts = { 0, 50 * 1000 * 1000 };
		nanosleep(&ts, NULL);
		check("sp_end_break", sp_end_break(port));
		/* A break may arrive at the far end as a NUL byte; discard it. */
		nanosleep(&ts, NULL);
		sp_flush(port, SP_BUF_BOTH);
		printf("  break started and ended\n");
	}

	sp_free_config(cfg);
	sp_close(port);
	sp_free_port(port);
	printf("== %s (%d failure%s)\n", failures ? "FAILED" : "PASSED", failures,
	       failures == 1 ? "" : "s");
	return failures != 0;
}
