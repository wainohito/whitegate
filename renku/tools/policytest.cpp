/*
 * policytest: a decider for the network/policy kernel module, for testing.
 *
 *   policytest allow     answer every question "allow" (for 60 seconds)
 *   policytest deny      answer every question "deny"
 *   policytest ask       ask on the terminal (y/n)
 *   policytest silent    attach and never answer (everything stays pending)
 *   policytest late      answer "allow" 3 seconds after each question
 *   policytest crash     answer "allow" for 5 seconds, then exit without
 *                        detaching (as a crash would)
 *   policytest detach    (another process) no-op check: must be refused
 *
 * Questions and DNS answers are printed. Ctrl-C detaches cleanly.
 * Inbound SSH (TCP port 22) is always allowed for good, whatever the mode,
 * so that the machine stays reachable while it is tested over SSH.
 */

#include <OS.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <net_policy.h>
#include <syscalls.h>


static port_id sPort = -1;


static status_t
call(uint32 function, void* buffer, size_t size)
{
	return _kern_generic_syscall(NET_POLICY_SYSCALLS, function, buffer, size);
}


static void
address_string(const sockaddr_storage& storage, char* out, size_t size)
{
	const sockaddr* address = (const sockaddr*)&storage;
	char ip[INET6_ADDRSTRLEN] = "?";
	uint16 port = 0;
	if (address->sa_family == AF_INET) {
		const sockaddr_in* in = (const sockaddr_in*)address;
		inet_ntop(AF_INET, &in->sin_addr, ip, sizeof(ip));
		port = ntohs(in->sin_port);
		snprintf(out, size, "%s:%u", ip, port);
	} else if (address->sa_family == AF_INET6) {
		const sockaddr_in6* in6 = (const sockaddr_in6*)address;
		inet_ntop(AF_INET6, &in6->sin6_addr, ip, sizeof(ip));
		port = ntohs(in6->sin6_port);
		snprintf(out, size, "[%s]:%u", ip, port);
	} else
		snprintf(out, size, "(family %d)", address->sa_family);
}


static void
team_name(team_id team, char* out, size_t size)
{
	team_info info;
	if (get_team_info(team, &info) == B_OK)
		snprintf(out, size, "%s", info.args);
	else
		snprintf(out, size, "(team %" B_PRId32 " gone)", team);
}


static void
on_signal(int)
{
	status_t status = call(NET_POLICY_DETACH, NULL, 0);
	fprintf(stderr, "\ndetach: %s\n", strerror(status));
	_exit(0);
}


int
main(int argc, char** argv)
{
	const char* mode = argc > 1 ? argv[1] : "ask";

	if (strcmp(mode, "detach") == 0) {
		status_t status = call(NET_POLICY_DETACH, NULL, 0);
		printf("detach from another team: %s (expected: Operation not "
			"allowed)\n", strerror(status));
		return status == B_NOT_ALLOWED ? 0 : 1;
	}

	sPort = create_port(256, "net policy decider");
	status_t status = call(NET_POLICY_ATTACH, &sPort, sizeof(sPort));
	if (status != B_OK) {
		fprintf(stderr, "attach: %s\n", strerror(status));
		return 1;
	}
	printf("attached (mode %s)\n", mode);
	fflush(stdout);
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);

	const bool crash = strcmp(mode, "crash") == 0;
	const bigtime_t crashAt = system_time() + 5000000;

	char buffer[8192];
	for (;;) {
		int32 code;
		ssize_t size = read_port_etc(sPort, &code, buffer, sizeof(buffer),
			crash ? B_ABSOLUTE_TIMEOUT : 0, crashAt);
		if (crash && (size == B_TIMED_OUT || system_time() >= crashAt)) {
			printf("exiting without detaching\n");
			return 0;
		}
		if (size < 0) {
			fprintf(stderr, "read_port: %s\n", strerror(size));
			return 1;
		}

		if (code == NET_POLICY_DNS_ANSWER) {
			const net_policy_dns* dns = (const net_policy_dns*)buffer;
			char server[80], team[256];
			address_string(dns->server, server, sizeof(server));
			team_name(dns->team, team, sizeof(team));
			printf("dns: %zd bytes from %s for %s\n",
				size - (ssize_t)sizeof(net_policy_dns), server, team);
			fflush(stdout);
			continue;
		}
		if (code != NET_POLICY_QUESTION
			|| size != (ssize_t)sizeof(net_policy_question)) {
			printf("unknown message %08" B_PRIx32 " (%zd bytes)\n", code, size);
			continue;
		}

		const net_policy_question& q = *(const net_policy_question*)buffer;
		char local[80], peer[80], team[256];
		address_string(q.local, local, sizeof(local));
		address_string(q.peer, peer, sizeof(peer));
		team_name(q.team, team, sizeof(team));
		const bool out = q.direction == NET_POLICY_OUTBOUND;
		printf("#%" B_PRIu32 " %s %s %s %s %s (team %" B_PRId32 ": %s)\n",
			q.serial, out ? "OUT" : "IN ", q.protocol == IPPROTO_TCP
				? "tcp" : q.protocol == IPPROTO_UDP ? "udp" : "?",
			local, out ? "->" : "<-", peer, q.team, team);
		fflush(stdout);

		const bool ssh = !out && q.protocol == IPPROTO_TCP
			&& ntohs(((const sockaddr_in*)&q.local)->sin_port) == 22;
		if (!ssh && strcmp(mode, "silent") == 0)
			continue;

		bool allow = ssh || crash || strcmp(mode, "allow") == 0;
		if (!ssh && strcmp(mode, "late") == 0) {
			snooze(3000000);
			allow = true;
		} else if (!ssh && strcmp(mode, "ask") == 0) {
			printf("  allow? [y/N] ");
			fflush(stdout);
			char line[16];
			allow = fgets(line, sizeof(line), stdin) != NULL
				&& (line[0] == 'y' || line[0] == 'Y');
		}

		net_policy_verdict_info verdict;
		memset(&verdict, 0, sizeof(verdict));
		verdict.direction = q.direction;
		verdict.protocol = q.protocol;
		verdict.verdict = allow
			? NET_POLICY_VERDICT_ALLOW : NET_POLICY_VERDICT_DENY;
		verdict.team = q.team;
		verdict.seconds = ssh ? 0 : 60;
		verdict.local = q.local;
		verdict.peer = q.peer;
		status = call(NET_POLICY_VERDICTS, &verdict, sizeof(verdict));
		printf("  -> %s (%s)\n", allow ? "allow" : "deny", strerror(status));
		fflush(stdout);
	}
}
