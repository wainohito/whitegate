/* nstatspike: watch every TCP/UDP flow through the private NetworkStatistics
 * framework (what nettop and Activity Monitor use): an event per new flow,
 * without polling. Loaded with dlopen, as it isn't in the SDK.
 *
 *   nstatspike SECONDS     print one line per flow seen: pid, program, local, remote
 *
 * The function signatures are not public; they follow what others have
 * reverse-engineered (Objective-See's Netiquette). */
#include <CoreFoundation/CoreFoundation.h>
#include <arpa/inet.h>
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

typedef void *NStatManagerRef;
typedef void *NStatSourceRef;

static NStatManagerRef (*NStatManagerCreate)(CFAllocatorRef, dispatch_queue_t, void (^)(NStatSourceRef, void *));
static void (*NStatManagerAddAllTCP)(NStatManagerRef);
static void (*NStatManagerAddAllUDP)(NStatManagerRef);
static void (*NStatSourceSetDescriptionBlock)(NStatSourceRef, void (^)(CFDictionaryRef));
static void (*NStatSourceSetRemovedBlock)(NStatSourceRef, void (^)(void));
static void (*NStatSourceQueryDescription)(NStatSourceRef);
static void (*NStatManagerSetFlags)(NStatManagerRef, int);

static CFStringRef keyPID, keyName, keyLocal, keyRemote, keyProvider;

static void *sym(void *h, const char *name) {
	void *p = dlsym(h, name);
	if (!p) {
		fprintf(stderr, "missing symbol %s\n", name);
		exit(1);
	}
	return p;
}

static void addr(CFDataRef d, char *out, size_t len) {
	snprintf(out, len, "?");
	if (!d || CFGetTypeID(d) != CFDataGetTypeID()) return;
	const struct sockaddr *sa = (const struct sockaddr *)CFDataGetBytePtr(d);
	char ip[INET6_ADDRSTRLEN] = "";
	if (sa->sa_family == AF_INET) {
		const struct sockaddr_in *s4 = (const void *)sa;
		inet_ntop(AF_INET, &s4->sin_addr, ip, sizeof ip);
		snprintf(out, len, "%s:%u", ip, ntohs(s4->sin_port));
	} else if (sa->sa_family == AF_INET6) {
		const struct sockaddr_in6 *s6 = (const void *)sa;
		inet_ntop(AF_INET6, &s6->sin6_addr, ip, sizeof ip);
		snprintf(out, len, "[%s]:%u", ip, ntohs(s6->sin6_port));
	}
}

static void str(CFDictionaryRef d, CFStringRef k, char *out, size_t len) {
	snprintf(out, len, "?");
	CFTypeRef v = k ? CFDictionaryGetValue(d, k) : NULL;
	if (v && CFGetTypeID(v) == CFStringGetTypeID()) CFStringGetCString(v, out, len, kCFStringEncodingUTF8);
}

int main(int argc, char **argv) {
	int seconds = argc > 1 ? atoi(argv[1]) : 10;
	void *h = dlopen("/System/Library/PrivateFrameworks/NetworkStatistics.framework/NetworkStatistics", RTLD_NOW);
	if (!h) {
		fprintf(stderr, "dlopen: %s\n", dlerror());
		return 1;
	}
	NStatManagerCreate = sym(h, "NStatManagerCreate");
	NStatManagerAddAllTCP = sym(h, "NStatManagerAddAllTCP");
	NStatManagerAddAllUDP = sym(h, "NStatManagerAddAllUDP");
	NStatSourceSetDescriptionBlock = sym(h, "NStatSourceSetDescriptionBlock");
	NStatSourceSetRemovedBlock = sym(h, "NStatSourceSetRemovedBlock");
	NStatSourceQueryDescription = sym(h, "NStatSourceQueryDescription");
	NStatManagerSetFlags = dlsym(h, "NStatManagerSetFlags");
	CFStringRef *k;
	if ((k = dlsym(h, "kNStatSrcKeyPID"))) keyPID = *k;
	if ((k = dlsym(h, "kNStatSrcKeyProcessName"))) keyName = *k;
	if ((k = dlsym(h, "kNStatSrcKeyLocal"))) keyLocal = *k;
	if ((k = dlsym(h, "kNStatSrcKeyRemote"))) keyRemote = *k;
	if ((k = dlsym(h, "kNStatSrcKeyProvider"))) keyProvider = *k;
	if (!keyPID || !keyLocal || !keyRemote) {
		fprintf(stderr, "missing description keys\n");
		return 1;
	}

	dispatch_queue_t q = dispatch_queue_create("nstat", DISPATCH_QUEUE_SERIAL);
	__block long added = 0, described = 0, removed = 0;
	NStatManagerRef m = NStatManagerCreate(kCFAllocatorDefault, q, ^(NStatSourceRef src, void *unused) {
		added++;
		NStatSourceSetDescriptionBlock(src, ^(CFDictionaryRef d) {
			described++;
			int pid = -1;
			CFNumberRef n = CFDictionaryGetValue(d, keyPID);
			if (n) CFNumberGetValue(n, kCFNumberIntType, &pid);
			char name[256], prov[32], l[80], r[80];
			str(d, keyName, name, sizeof name);
			str(d, keyProvider, prov, sizeof prov);
			addr(CFDictionaryGetValue(d, keyLocal), l, sizeof l);
			addr(CFDictionaryGetValue(d, keyRemote), r, sizeof r);
			printf("flow\t%d\t%s\t%s\t%s -> %s\n", pid, name, prov, l, r);
			fflush(stdout);
		});
		NStatSourceSetRemovedBlock(src, ^{ removed++; });
		NStatSourceQueryDescription(src);
	});
	if (!m) {
		fprintf(stderr, "NStatManagerCreate failed\n");
		return 1;
	}
	NStatManagerAddAllTCP(m);
	NStatManagerAddAllUDP(m);
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)seconds * NSEC_PER_SEC), q, ^{
		fprintf(stderr, "uid %d: sources added %ld, described %ld, removed %ld\n", getuid(), added, described, removed);
		exit(0);
	});
	dispatch_main();
}
