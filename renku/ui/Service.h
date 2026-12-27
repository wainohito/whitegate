/* Starting and ending WhiteGate. It runs only once it is opened: the
 * program then starts whitegated. If the person wants it from the start of
 * the computer on, AUTOSTART exists, and launch_daemon starts both
 * (../data/launch, ../data/user_launch). */
#ifndef WG_SERVICE_H
#define WG_SERVICE_H

#define WG_AUTOSTART "/boot/system/settings/whitegate/autostart"

bool Autostart();
/* False: it could not be changed. */
bool SetAutostart(bool on);

/* Starts whitegated unless it runs, or launch_daemon is about to. */
void EnsureDaemon();

/* Ends whitegated, cleanly (every connection is let through), and keeps
 * launch_daemon from starting it or this program again. */
void StopService();

#endif
