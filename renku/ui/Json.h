/* whitegated's answers (JSON, read with json-glib) and asking it. */
#ifndef WG_JSON_H
#define WG_JSON_H

#include <String.h>
#include <json-glib/json-glib.h>

/* Members, with a default when missing or of another type. */
const char *Str(JsonObject *o, const char *key);
int64 Int(JsonObject *o, const char *key, int64 fallback = 0);
bool Bool(JsonObject *o, const char *key);
JsonObject *Obj(JsonObject *o, const char *key);
JsonArray *Arr(JsonObject *o, const char *key);
guint Len(JsonArray *a);
JsonObject *At(JsonArray *a, guint i);
/* S as a JSON string, quoted. */
BString Quote(const char *s);
BString ToString(JsonNode *n);

/* A JSON value (shared: copies are cheap). Empty when whitegated
 * isn't running or its answer couldn't be read. */
class Json {
public:
	Json() : fNode(NULL) {}
	explicit Json(const char *text);
	explicit Json(JsonNode *node);
	Json(const Json &other);
	Json &operator=(const Json &other);
	~Json();
	bool IsEmpty() const { return fNode == NULL; }
	JsonNode *Node() const { return fNode; }
	JsonObject *Object() const;
	JsonArray *Array() const;
private:
	JsonNode *fNode;
};

/* METHOD's answer. */
Json Get(const char *method, const char *args = NULL);
/* Makes a change: "" when made, else why it wasn't (for the person). */
BString Change(const char *method, const BString &args);

#endif
