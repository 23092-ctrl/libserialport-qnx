/*
 * Codelab step 1: list the serial ports QNX offers, with the driver that serves each one.
 *
 *   ./step1_ports
 */
#include <libserialport.h>
#include <stdio.h>

int main(void)
{
	struct sp_port **ports;

	if (sp_list_ports(&ports) != SP_OK) {
		fprintf(stderr, "sp_list_ports failed: %s\n", sp_last_error_message());
		return 1;
	}
	for (int i = 0; ports[i]; i++) {
		enum sp_transport t = sp_get_port_transport(ports[i]);
		printf("%-12s %-24s %s\n", sp_get_port_name(ports[i]),
		       sp_get_port_description(ports[i]),
		       t == SP_TRANSPORT_USB ? "USB" : "native UART");
	}
	sp_free_port_list(ports);
	return 0;
}
