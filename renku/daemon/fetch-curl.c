/* whitegate-fetch URL FILE: as ../../daemon/fetch.c, with libcurl. The
 * 32-bit RenkuOS has it (WebPositive needs it), but not libsoup. */
#include <curl/curl.h>
#include <glib.h>
#include <stdio.h>

static size_t append(char *data, size_t size, size_t n, void *to) {
	g_byte_array_append(to, (const guint8 *)data, size * n);
	return size * n;
}

int main(int argc, char **argv) {
	if (argc != 3) {
		fprintf(stderr, "usage: whitegate-fetch URL FILE\n");
		return 2;
	}
	CURL *curl = curl_easy_init();
	if (!curl) {
		fprintf(stderr, "No memory.\n");
		return 1;
	}
	GByteArray *body = g_byte_array_new();
	char why[CURL_ERROR_SIZE] = "";
	curl_easy_setopt(curl, CURLOPT_URL, argv[1]);
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, "WhiteGate/" WG_VERSION);
	curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 60L);
	/* as libsoup's timeout: a minute with nothing coming in */
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 60L);
	curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, why);
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, append);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, body);
	const CURLcode code = curl_easy_perform(curl);
	long status = 0;
	curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
	int ret = 1;
	GError *err = NULL;
	if (code != CURLE_OK) {
		fprintf(stderr, "%s\n", *why ? why : curl_easy_strerror(code));
	} else if (status != 200 || body->len == 0) {
		fprintf(stderr, "HTTP %ld\n", status);
	} else if (!g_file_set_contents(argv[2], (const char *)body->data, body->len, &err)) {
		fprintf(stderr, "%s\n", err->message);
		g_error_free(err);
	} else {
		ret = 0;
	}
	g_byte_array_free(body, TRUE);
	curl_easy_cleanup(curl);
	return ret;
}
