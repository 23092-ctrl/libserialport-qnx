/*
 * Codelab step 2: open a port, configure it, send a message and read the echo back.
 * The far end of the line must echo (scripts/echo.py on the host).
 *
 *   ./step2_loopback [/dev/ser2]
 */
#include <libserialport.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Stops the program with libserialport's message if a call fails. */
static int check(enum sp_return r, const char *what)
{
	if (r < 0) {
		fprintf(stderr, "%s failed: %s\n", what, sp_last_error_message());
		exit(1);
	}
	return r;
}

int main(int argc, char **argv)
{
	const char *name = argc > 1 ? argv[1] : "/dev/ser2";
	const char msg[] = "hello from QNX";
	char back[sizeof(msg)] = { 0 };
	struct sp_port *port;

	check(sp_get_port_by_name(name, &port), "sp_get_port_by_name");
	check(sp_open(port, SP_MODE_READ_WRITE), "sp_open");
	/* 115200 baud, 8 data bits, no parity, 1 stop bit, no flow control. */
	check(sp_set_baudrate(port, 115200), "sp_set_baudrate");
	check(sp_set_bits(port, 8), "sp_set_bits");
	check(sp_set_parity(port, SP_PARITY_NONE), "sp_set_parity");
	check(sp_set_stopbits(port, 1), "sp_set_stopbits");
	check(sp_set_flowcontrol(port, SP_FLOWCONTROL_NONE), "sp_set_flowcontrol");
	check(sp_flush(port, SP_BUF_BOTH), "sp_flush");

	int sent = check(sp_blocking_write(port, msg, strlen(msg), 1000), "sp_blocking_write");
	int got = check(sp_blocking_read(port, back, strlen(msg), 1000), "sp_blocking_read");
	printf("sent %d bytes, received %d: \"%s\"\n", sent, got, back);

	sp_close(port);
	sp_free_port(port);
	return got == sent && !strcmp(back, msg) ? 0 : 1;
}
