/* WhiteGate's window, questions and Deskbar icon: one program. */
#ifndef WG_WHITEGATE_H
#define WG_WHITEGATE_H

#include <SupportDefs.h>

#define WG_APP_SIGNATURE "application/x-vnd.WhiteGate"

enum {
	/* From whitegated: "json", one event. */
	MSG_EVENT = 'wgEv',
	/* Is whitegated (still, again) there? */
	MSG_CHECK_DAEMON = 'wgCk',
	/* To the main window: whitegated says "what" changed. */
	MSG_CHANGED = 'wgCh',
	/* A question's window closed: "id". */
	MSG_QUESTION_CLOSED = 'wgQc',
	/* To a question's window: "json", the question with more places. */
	MSG_QUESTION_UPDATE = 'wgQu',
	/* To a question's window: answered elsewhere, or its time is up. */
	MSG_QUESTION_DONE = 'wgQd',
	/* Open the main window: "page" (apps, system, now, listen). */
	MSG_SHOW_MAIN = 'wgSm',
	/* End WhiteGate, its service too (asks first). */
	MSG_QUIT_ALL = 'wgQa'
};

/* Set when the program is asked to end (the computer shuts down): its
 * windows then close without asking or answering. */
extern bool gQuitting;

#endif
