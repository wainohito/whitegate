/* The private NetworkStatistics framework, through dlopen as it isn't in
 * the SDK. The signatures follow what others have worked out (Objective-See's
 * Netiquette); macos/spikes/nstat/ is where it was tried first. */
#include "cnstat.h"

#include <CoreFoundation/CoreFoundation.h>
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

typedef void *NStatManagerRef;
typedef void *NStatSourceRef;

static NStatManagerRef (*NStatManagerCreate)(CFAllocatorRef, dispatch_queue_t, void (^)(NStatSourceRef, void *));
static void (*NStatManagerAddAllTCP)(NStatManagerRef);
static void (*NStatManagerAddAllUDP)(NStatManagerRef);
static void (*NStatSourceSetDescriptionBlock)(NStatSourceRef, void (^)(CFDictionaryRef));
static void (*NStatSourceSetRemovedBlock)(NStatSourceRef, void (^)(void));
static void (*NStatSourceQueryDescription)(NStatSourceRef);

static dispatch_queue_t queue;
static NStatManagerRef manager;
static CFMutableSetRef live; /* the sources not yet removed; touched on queue only */

static int number(CFDictionaryRef d, const char *key, int64_t *out) {
	CFStringRef k = CFStringCreateWithCString(NULL, key, kCFStringEncodingUTF8);
	CFTypeRef v = CFDictionaryGetValue(d, k);
	CFRelease(k);
	if (!v || CFGetTypeID(v) != CFNumberGetTypeID()) {
		return 0;
	}
	return CFNumberGetValue(v, kCFNumberSInt64Type, out);
}

static void string(CFDictionaryRef d, const char *key, char *out, size_t len) {
	out[0] = 0;
	CFStringRef k = CFStringCreateWithCString(NULL, key, kCFStringEncodingUTF8);
	CFTypeRef v = CFDictionaryGetValue(d, k);
	CFRelease(k);
	if (v && CFGetTypeID(v) == CFStringGetTypeID()) {
		CFStringGetCString(v, out, (CFIndex)len, kCFStringEncodingUTF8);
	}
}

static int address(CFDictionaryRef d, const char *key, struct sockaddr_storage *out) {
	memset(out, 0, sizeof *out);
	CFStringRef k = CFStringCreateWithCString(NULL, key, kCFStringEncodingUTF8);
	CFTypeRef v = CFDictionaryGetValue(d, k);
	CFRelease(k);
	if (!v || CFGetTypeID(v) != CFDataGetTypeID()) {
		return 0;
	}
	CFIndex n = CFDataGetLength(v);
	if (n < (CFIndex)sizeof(struct sockaddr) || n > (CFIndex)sizeof *out) {
		return 0;
	}
	memcpy(out, CFDataGetBytePtr(v), (size_t)n);
	return out->ss_family == AF_INET || out->ss_family == AF_INET6;
}

static void *need(void *h, const char *name, char *err, int errlen) {
	void *p = dlsym(h, name);
	if (!p) {
		snprintf(err, (size_t)errlen, "NetworkStatistics has no %s", name);
	}
	return p;
}

int wg_nstat_start(wg_nstat_callback callback, void *ctx, char *err, int errlen) {
	void *h = dlopen("/System/Library/PrivateFrameworks/NetworkStatistics.framework/NetworkStatistics", RTLD_NOW);
	if (!h) {
		snprintf(err, (size_t)errlen, "NetworkStatistics: %s", dlerror());
		return -1;
	}
	if (!(NStatManagerCreate = need(h, "NStatManagerCreate", err, errlen)) ||
		!(NStatManagerAddAllTCP = need(h, "NStatManagerAddAllTCP", err, errlen)) ||
		!(NStatManagerAddAllUDP = need(h, "NStatManagerAddAllUDP", err, errlen)) ||
		!(NStatSourceSetDescriptionBlock = need(h, "NStatSourceSetDescriptionBlock", err, errlen)) ||
		!(NStatSourceSetRemovedBlock = need(h, "NStatSourceSetRemovedBlock", err, errlen)) ||
		!(NStatSourceQueryDescription = need(h, "NStatSourceQueryDescription", err, errlen))) {
		return -1;
	}
	queue = dispatch_queue_create("org.whitegate.nstat", DISPATCH_QUEUE_SERIAL);
	live = CFSetCreateMutable(NULL, 0, NULL);
	manager = NStatManagerCreate(kCFAllocatorDefault, queue, ^(NStatSourceRef src, void *unused) {
		const uint64_t id = (uint64_t)(uintptr_t)src;
		CFSetAddValue(live, src);
		NStatSourceSetDescriptionBlock(src, ^(CFDictionaryRef d) {
			wg_nstat_flow f;
			memset(&f, 0, sizeof f);
			f.source = id;
			f.event = WG_NSTAT_DESCRIBED;
			int64_t n;
			if (number(d, "processID", &n)) f.pid = (int)n;
			if (number(d, "epid", &n)) f.epid = (int)n;
			if (number(d, "rxBytes", &n)) f.rx = (uint64_t)n;
			if (number(d, "txBytes", &n)) f.tx = (uint64_t)n;
			string(d, "processName", f.name, sizeof f.name);
			char provider[16];
			string(d, "provider", provider, sizeof provider);
			snprintf(f.proto, sizeof f.proto, "%s", strcmp(provider, "TCP") == 0 ? "tcp" : "udp");
			string(d, "TCPState", f.state, sizeof f.state);
			f.has_local = address(d, "localAddress", &f.local);
			f.has_remote = address(d, "remoteAddress", &f.remote);
			callback(&f, ctx);
		});
		NStatSourceSetRemovedBlock(src, ^{
			CFSetRemoveValue(live, src);
			wg_nstat_flow f;
			memset(&f, 0, sizeof f);
			f.source = id;
			f.event = WG_NSTAT_REMOVED;
			callback(&f, ctx);
		});
		NStatSourceQueryDescription(src);
	});
	if (!manager) {
		snprintf(err, (size_t)errlen, "NStatManagerCreate failed");
		return -1;
	}
	NStatManagerAddAllTCP(manager);
	NStatManagerAddAllUDP(manager);
	return 0;
}

static void query(const void *value, void *unused) {
	NStatSourceQueryDescription((NStatSourceRef)value);
}

void wg_nstat_refresh(void) {
	if (!queue) {
		return;
	}
	dispatch_async(queue, ^{
		CFSetApplyFunction(live, query, NULL);
	});
}
