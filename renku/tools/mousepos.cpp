// Prints where the mouse is on the screen (to line up vmgui.sh).
#include <Application.h>
#include <InterfaceDefs.h>
#include <Point.h>
#include <stdio.h>

int main() {
	BApplication app("application/x-vnd.WhiteGate-mousepos");
	BPoint where;
	uint32 buttons;
	if (get_mouse(&where, &buttons) != B_OK)
		return 1;
	printf("%.0f %.0f\n", where.x, where.y);
	return 0;
}
