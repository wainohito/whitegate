/* WhiteGate on RenkuOS: asking whitegated over ports (wgipc.h). */
#include "wgclient.h"

#include "wgipc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *wg_json_quote(const char *s) {
	const size_t n = strlen(s);
	char *out = (char *)malloc(n * 6 + 3), *o = out;
	if (!out) {
		return NULL;
	}
	*o++ = '"';
	for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
		if (*p == '"' || *p == '\\') {
			*o++ = '\\';
			*o++ = *p;
		} else if (*p < 0x20) {
			o += sprintf(o, "\\u%04x", *p);
		} else {
			*o++ = *p;
		}
	}
	*o++ = '"';
	*o = 0;
	return out;
}

/* An error answer's message: {"error": E, "message": "..."}, read
 * loosely (the message is only shown). */
static int error_kind(const char *json, char **message) {
	const int kind = strstr(json, "\"NotAllowed\"") ? WG_NOT_ALLOWED : WG_FAILED;
	const char *m = strstr(json, "\"message\"");
	m = m ? strchr(m + 9, '"') : NULL;
	if (m) {
		const char *end = m + 1;
		while (*end && *end != '"') {
			end += *end == '\\' && end[1] ? 2 : 1;
		}
		*message = strndup(m + 1, end - m - 1);
	}
	return kind;
}

int wg_call(const char *method, const char *args, char **result, bigtime_t timeout) {
	*result = NULL;
	const port_id daemon = find_port(WG_DAEMON_PORT_NAME);
	if (daemon < 0) {
		return WG_NOT_RUNNING;
	}
	const port_id reply = create_port(16, "WhiteGate reply");
	if (reply < 0) {
		return WG_FAILED;
	}
	char *quoted = wg_json_quote(method);
	const size_t size = strlen(quoted) + (args ? strlen(args) : 2) + 64;
	char *request = (char *)malloc(size);
	snprintf(request, size, "{\"method\":%s,\"args\":%s,\"reply\":%d}", quoted,
		args && *args ? args : "[]", (int)reply);
	free(quoted);
	status_t status = write_port_etc(daemon, WG_MSG_REQUEST, request, strlen(request),
		B_RELATIVE_TIMEOUT, timeout);
	free(request);

	char *answer = NULL;
	size_t length = 0;
	int outcome = WG_FAILED;
	const bigtime_t deadline = system_time() + timeout;
	while (status == B_OK) {
		ssize_t n = port_buffer_size_etc(reply, B_ABSOLUTE_TIMEOUT, deadline);
		if (n < 0) {
			break;
		}
		char *grown = (char *)realloc(answer, length + n + 1);
		if (!grown) {
			break;
		}
		answer = grown;
		int32 code;
		n = read_port(reply, &code, answer + length, n);
		if (n < 0) {
			break;
		}
		length += n;
		answer[length] = 0;
		if (code == WG_MSG_PART) {
			continue;
		}
		if (code == WG_MSG_REPLY) {
			outcome = WG_OK;
			*result = answer;
			answer = NULL;
		} else if (code == WG_MSG_ERROR) {
			outcome = error_kind(answer, result);
		}
		break;
	}
	free(answer);
	delete_port(reply);
	return outcome;
}

int wg_register(port_id events, int agent) {
	char args[32];
	snprintf(args, sizeof(args), "[%d]", (int)events);
	char *result = NULL;
	const int error = wg_call(agent ? "RegisterAgent" : "Watch", args, &result, 5000000);
	free(result);
	return error;
}

port_id wg_watch(int agent, int *error) {
	const port_id events = create_port(256, agent ? "WhiteGate agent" : "WhiteGate events");
	if (events < 0) {
		*error = WG_FAILED;
		return events;
	}
	*error = wg_register(events, agent);
	if (*error != WG_OK) {
		delete_port(events);
		return -1;
	}
	return events;
}
