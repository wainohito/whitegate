/* whitegate-fetch URL FILE: fetches a filter list for whitegated.
 *
 * Kept out of whitegated so that it does not load libsoup (and its TLS,
 * HTTP/2, brotli and Kerberos libraries) at every start for a fetch made
 * every few days.  FILE is written only with the whole list (HTTP 200, not
 * empty), at once; otherwise it is left as it was and the reason is
 * printed on the standard error, which whitegated shows. */
#include <libsoup/soup.h>
#include <stdio.h>

int main(int argc, char **argv) {
	if (argc != 3) {
		fprintf(stderr, "usage: whitegate-fetch URL FILE\n");
		return 2;
	}
	SoupMessage *msg = soup_message_new("GET", argv[1]);
	if (!msg) {
		fprintf(stderr, "Not a web address.\n");
		return 1;
	}
	SoupSession *session = soup_session_new_with_options("user-agent", "WhiteGate/" WG_VERSION,
		"timeout", 60, NULL);
	GError *err = NULL;
	GBytes *bytes = soup_session_send_and_read(session, msg, NULL, &err);
	const guint status = soup_message_get_status(msg);
	int ret = 1;
	gsize n = 0;
	const char *d = bytes ? g_bytes_get_data(bytes, &n) : NULL;
	if (!bytes) {
		fprintf(stderr, "%s\n", err->message);
	} else if (status != 200 || n == 0) {
		fprintf(stderr, "HTTP %u\n", status);
	} else if (!g_file_set_contents(argv[2], d, n, &err)) {
		fprintf(stderr, "%s\n", err->message);
	} else {
		ret = 0;
	}
	g_clear_error(&err);
	if (bytes) {
		g_bytes_unref(bytes);
	}
	g_object_unref(msg);
	g_object_unref(session);
	return ret;
}
