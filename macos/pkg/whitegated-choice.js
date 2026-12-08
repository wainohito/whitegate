// Whether to put in this whitegated (@WGVERSION@): not if one as new or
// newer is there already, put in by another app's installer or by make
// install (version.plist). The installers of WhiteGate Lite and Olaireky
// both use this: whitegated is the service they share.
function whitegatedNeeded() {
	var dir = '/usr/local/libexec/whitegate/';
	if (!system.files.fileExistsAtPath(dir + 'whitegated')) return true;
	var p = system.files.plistAtPath(dir + 'version.plist');
	var have = p ? p.CFBundleShortVersionString : null;
	if (!have) return true; // before 0.3.0: it keeps no traffic
	return system.compareVersions(have, '@WGVERSION@') < 0;
}
