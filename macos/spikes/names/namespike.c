/* namespike: how far can WhiteGate put names to addresses? Watches one
 * interface with libpcap (root) and prints
 *
 *   dns  TIME  NAME  IP    an answer to a DNS question (the name asked for)
 *   sni  TIME  NAME  IP    the site a TLS connection asks for (ClientHello)
 *
 *   namespike [-i en0] SECONDS
 *
 * DNS over TCP, QUIC (UDP 443) and encrypted ClientHello are not read. */
#include <arpa/inet.h>
#include <net/ethernet.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <netinet/ip6.h>
#include <netinet/tcp.h>
#include <netinet/udp.h>
#include <pcap/pcap.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int linktype;

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

/* A DNS name at off (following compression pointers) into out. Returns the
 * offset after the name where it started, or -1. */
static int dns_name(const uint8_t *m, int len, int off, char *out, int outlen) {
	int o = off, end = -1, jumps = 0, n = 0;
	out[0] = 0;
	while (o < len) {
		uint8_t l = m[o];
		if (l == 0) {
			if (end < 0) end = o + 1;
			break;
		}
		if ((l & 0xc0) == 0xc0) {
			if (o + 1 >= len || ++jumps > 20) return -1;
			if (end < 0) end = o + 2;
			o = ((l & 0x3f) << 8) | m[o + 1];
			continue;
		}
		if (o + 1 + l > len) return -1;
		if (n + l + 2 >= outlen) return -1;
		if (n) out[n++] = '.';
		memcpy(out + n, m + o + 1, l);
		n += l;
		out[n] = 0;
		o += 1 + l;
	}
	return end;
}

static void dns(const uint8_t *m, int len, double t) {
	if (len < 12 || !(m[2] & 0x80)) return; /* answers only */
	int qd = be16(m + 4), an = be16(m + 6), o = 12;
	char qname[256] = "", name[256];
	for (int i = 0; i < qd; i++) {
		o = dns_name(m, len, o, i == 0 ? qname : name, sizeof name);
		if (o < 0 || o + 4 > len) return;
		o += 4;
	}
	for (int i = 0; i < an; i++) {
		o = dns_name(m, len, o, name, sizeof name);
		if (o < 0 || o + 10 > len) return;
		int type = be16(m + o), rdlen = be16(m + o + 8);
		o += 10;
		if (o + rdlen > len) return;
		char ip[INET6_ADDRSTRLEN];
		if (type == 1 && rdlen == 4) {
			inet_ntop(AF_INET, m + o, ip, sizeof ip);
			printf("dns\t%.3f\t%s\t%s\n", t, qname, ip);
		} else if (type == 28 && rdlen == 16) {
			inet_ntop(AF_INET6, m + o, ip, sizeof ip);
			printf("dns\t%.3f\t%s\t%s\n", t, qname, ip);
		}
		o += rdlen;
	}
}

/* The server_name of a TLS ClientHello at the start of a TCP payload. */
static void sni(const uint8_t *p, int len, const char *dst, double t) {
	if (len < 43 || p[0] != 0x16 || p[1] != 0x03 || p[5] != 0x01) return;
	int o = 5 + 4 + 2 + 32;
	if (o + 1 > len) return;
	o += 1 + p[o];                      /* session id */
	if (o + 2 > len) return;
	o += 2 + be16(p + o);               /* cipher suites */
	if (o + 1 > len) return;
	o += 1 + p[o];                      /* compression */
	if (o + 2 > len) return;
	int end = o + 2 + be16(p + o);
	o += 2;
	if (end > len) end = len;
	while (o + 4 <= end) {
		int type = be16(p + o), elen = be16(p + o + 2);
		o += 4;
		if (type == 0 && o + 5 <= end) {
			int nlen = be16(p + o + 3);
			if (p[o + 2] == 0 && o + 5 + nlen <= end && nlen < 256) {
				printf("sni\t%.3f\t%.*s\t%s\n", t, nlen, (const char *)(p + o + 5), dst);
			}
			return;
		}
		o += elen;
	}
}

static void packet(u_char *user, const struct pcap_pkthdr *h, const u_char *bytes) {
	const uint8_t *p = bytes;
	int len = (int)h->caplen;
	double t = h->ts.tv_sec + h->ts.tv_usec / 1e6;
	int family;
	if (linktype == DLT_EN10MB) {
		if (len < 14) return;
		uint16_t et = be16(p + 12);
		p += 14;
		len -= 14;
		family = et == 0x0800 ? 4 : et == 0x86dd ? 6 : 0;
	} else if (linktype == DLT_NULL) {
		if (len < 4) return;
		uint32_t af;
		memcpy(&af, p, 4);
		p += 4;
		len -= 4;
		family = af == AF_INET ? 4 : af == AF_INET6 ? 6 : 0;
	} else {
		return;
	}
	int proto, hl;
	char src[INET6_ADDRSTRLEN], dst[INET6_ADDRSTRLEN];
	if (family == 4) {
		if (len < 20) return;
		hl = (p[0] & 0x0f) * 4;
		proto = p[9];
		inet_ntop(AF_INET, p + 12, src, sizeof src);
		inet_ntop(AF_INET, p + 16, dst, sizeof dst);
	} else if (family == 6) {
		if (len < 40) return;
		hl = 40;
		proto = p[6]; /* extension headers are not followed */
		inet_ntop(AF_INET6, p + 8, src, sizeof src);
		inet_ntop(AF_INET6, p + 24, dst, sizeof dst);
	} else {
		return;
	}
	p += hl;
	len -= hl;
	if (proto == IPPROTO_UDP && len >= 8) {
		if (be16(p) == 53) dns(p + 8, len - 8, t);
	} else if (proto == IPPROTO_TCP && len >= 20) {
		int thl = (p[12] >> 4) * 4;
		if (thl < 20 || thl > len) return;
		if (be16(p + 2) == 443) sni(p + thl, len - thl, dst, t);
	}
	(void)user;
	(void)src;
}

int main(int argc, char **argv) {
	const char *dev = "en0";
	int c;
	while ((c = getopt(argc, argv, "i:")) != -1) {
		if (c == 'i') dev = optarg;
	}
	int seconds = optind < argc ? atoi(argv[optind]) : 60;
	char err[PCAP_ERRBUF_SIZE];
	pcap_t *pc = pcap_open_live(dev, 2048, 0, 200, err);
	if (!pc) {
		fprintf(stderr, "pcap %s: %s\n", dev, err);
		return 1;
	}
	linktype = pcap_datalink(pc);
	struct bpf_program prog;
	if (pcap_compile(pc, &prog, "udp src port 53 or tcp dst port 443", 1, PCAP_NETMASK_UNKNOWN) == 0) {
		pcap_setfilter(pc, &prog);
	}
	setvbuf(stdout, NULL, _IOLBF, 0);
	time_t end = time(NULL) + seconds;
	while (time(NULL) < end) {
		pcap_dispatch(pc, -1, packet, NULL);
	}
	pcap_close(pc);
	return 0;
}
