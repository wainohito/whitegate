#include "Names.h"

#include <Autolock.h>
#include <Locker.h>
#include <Message.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>

#include <deque>
#include <map>
#include <string>

#include "WhiteGate.h"

static const int kWorkers = 4;

static BLocker sLock("names");
static std::map<std::string, std::string> sNames; /* "" while looked up or none */
static std::deque<std::string> sQueue;
static sem_id sWork = -1;
static BMessenger sListener;

static std::string lookup(const std::string &ip) {
	struct sockaddr_storage ss = {};
	socklen_t len = 0;
	struct sockaddr_in *v4 = (struct sockaddr_in *)&ss;
	struct sockaddr_in6 *v6 = (struct sockaddr_in6 *)&ss;
	if (inet_pton(AF_INET, ip.c_str(), &v4->sin_addr) == 1) {
		v4->sin_family = AF_INET;
		len = sizeof(*v4);
	} else if (inet_pton(AF_INET6, ip.c_str(), &v6->sin6_addr) == 1) {
		v6->sin6_family = AF_INET6;
		len = sizeof(*v6);
	}
	char host[1025] = "";
	if (len == 0 || getnameinfo((struct sockaddr *)&ss, len, host, sizeof(host), NULL, 0, NI_NAMEREQD) != 0
			|| ip == host) {
		return std::string();
	}
	return host;
}

static int32 worker(void *) {
	while (acquire_sem(sWork) == B_OK) {
		std::string ip;
		{
			BAutolock locker(sLock);
			if (sQueue.empty()) {
				continue;
			}
			ip = sQueue.front();
			sQueue.pop_front();
		}
		const std::string name = lookup(ip);
		if (name.empty()) {
			continue;
		}
		BMessenger to;
		{
			BAutolock locker(sLock);
			sNames[ip] = name;
			to = sListener;
		}
		BMessage changed(MSG_CHANGED);
		changed.AddString("what", "names");
		to.SendMessage(&changed);
	}
	return 0;
}

BString ReverseName(const char *ip) {
	if (!ip || !*ip) {
		return BString();
	}
	BAutolock locker(sLock);
	const auto found = sNames.find(ip);
	if (found != sNames.end()) {
		return found->second.c_str();
	}
	if (sWork < 0) {
		sWork = create_sem(0, "WhiteGate names");
		for (int i = 0; i < kWorkers; i++) {
			resume_thread(spawn_thread(worker, "WhiteGate names", B_LOW_PRIORITY, NULL));
		}
	}
	sNames[ip] = "";
	sQueue.push_back(ip);
	release_sem(sWork);
	return BString();
}

void SetNamesListener(const BMessenger &listener) {
	BAutolock locker(sLock);
	sListener = listener;
}
