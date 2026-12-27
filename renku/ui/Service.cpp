#include "Service.h"

#include <OS.h>
#include <Message.h>
#include <fcntl.h>
#include <image.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <LaunchRoster.h>

#include "../common/wgclient.h"
#include "../common/wgipc.h"

#define DAEMON "/boot/system/bin/whitegated"
#define DAEMON_JOB "x-vnd.WhiteGate-daemon"
#define AGENT_JOB "x-vnd.WhiteGate"

bool Autostart() {
	return access(WG_AUTOSTART, F_OK) == 0;
}

bool SetAutostart(bool on) {
	if (!on) {
		return unlink(WG_AUTOSTART) == 0 || !Autostart();
	}
	mkdir("/boot/system/settings/whitegate", 0700);
	const int fd = open(WG_AUTOSTART, O_WRONLY | O_CREAT, 0644);
	if (fd < 0) {
		return false;
	}
	close(fd);
	return true;
}

/* launch_daemon starts it, and again if it crashes. */
static bool managed() {
	BMessage info;
	return Autostart() && BLaunchRoster().GetJobInfo(DAEMON_JOB, info) == B_OK
		&& info.GetBool("enabled");
}

void EnsureDaemon() {
	static bigtime_t missing = 0, tried = 0;
	const bigtime_t now = system_time();
	if (find_port(WG_DAEMON_PORT_NAME) >= 0) {
		missing = 0;
		return;
	}
	if (missing == 0) {
		missing = now;
	}
	if ((tried != 0 && now - tried < 10000000) || (now - missing < 6000000 && managed())) {
		return;
	}
	tried = now;
	const char *argv[] = { DAEMON, NULL };
	const thread_id daemon = load_image(1, argv, (const char **)environ);
	if (daemon < 0) {
		return;
	}
	setpgid(daemon, daemon);
	resume_thread(daemon);
	for (int i = 0; i < 60 && find_port(WG_DAEMON_PORT_NAME) < 0; i++) {
		snooze(50000);
	}
}

void StopService() {
	/* Only keeps the jobs from starting again: whitegated reads no
	 * messages on the port launch_daemon made for it. */
	BLaunchRoster roster;
	roster.SetEnabled(AGENT_JOB, false);
	roster.SetEnabled(DAEMON_JOB, false);
	char *result = NULL;
	wg_call("Quit", "[]", &result, 5000000);
	free(result);
}
