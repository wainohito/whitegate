#include "Json.h"

#include <stdlib.h>

#include "Strings.h"
#include "../common/wgclient.h"

const char *Str(JsonObject *o, const char *key) {
	if (!o) {
		return "";
	}
	JsonNode *n = json_object_get_member(o, key);
	return n && JSON_NODE_HOLDS_VALUE(n) && json_node_get_value_type(n) == G_TYPE_STRING
		? json_node_get_string(n) : "";
}

int64 Int(JsonObject *o, const char *key, int64 fallback) {
	JsonNode *n = o ? json_object_get_member(o, key) : NULL;
	if (!n || !JSON_NODE_HOLDS_VALUE(n)) {
		return fallback;
	}
	switch (json_node_get_value_type(n)) {
	case G_TYPE_INT64: return json_node_get_int(n);
	case G_TYPE_DOUBLE: return (int64)json_node_get_double(n);
	case G_TYPE_BOOLEAN: return json_node_get_boolean(n);
	default: return fallback;
	}
}

bool Bool(JsonObject *o, const char *key) {
	return Int(o, key, 0) != 0;
}

JsonObject *Obj(JsonObject *o, const char *key) {
	JsonNode *n = o ? json_object_get_member(o, key) : NULL;
	return n && JSON_NODE_HOLDS_OBJECT(n) ? json_node_get_object(n) : NULL;
}

JsonArray *Arr(JsonObject *o, const char *key) {
	JsonNode *n = o ? json_object_get_member(o, key) : NULL;
	return n && JSON_NODE_HOLDS_ARRAY(n) ? json_node_get_array(n) : NULL;
}

guint Len(JsonArray *a) {
	return a ? json_array_get_length(a) : 0;
}

JsonObject *At(JsonArray *a, guint i) {
	if (!a || i >= json_array_get_length(a)) {
		return NULL;
	}
	JsonNode *n = json_array_get_element(a, i);
	return JSON_NODE_HOLDS_OBJECT(n) ? json_node_get_object(n) : NULL;
}

BString Quote(const char *s) {
	char *q = wg_json_quote(s ? s : "");
	BString out(q);
	free(q);
	return out;
}

BString ToString(JsonNode *n) {
	char *s = json_to_string(n, FALSE);
	BString out(s);
	g_free(s);
	return out;
}

Json::Json(const char *text) : fNode(NULL) {
	JsonParser *p = json_parser_new();
	if (text && json_parser_load_from_data(p, text, -1, NULL) && json_parser_get_root(p)) {
		fNode = json_node_copy(json_parser_get_root(p));
	}
	g_object_unref(p);
}

Json::Json(JsonNode *node) : fNode(node ? json_node_ref(node) : NULL) {}

Json::Json(const Json &other) : fNode(other.fNode ? json_node_ref(other.fNode) : NULL) {}

Json &Json::operator=(const Json &other) {
	if (this != &other) {
		JsonNode *old = fNode;
		fNode = other.fNode ? json_node_ref(other.fNode) : NULL;
		if (old) {
			json_node_unref(old);
		}
	}
	return *this;
}

Json::~Json() {
	if (fNode) {
		json_node_unref(fNode);
	}
}

JsonObject *Json::Object() const {
	return fNode && JSON_NODE_HOLDS_OBJECT(fNode) ? json_node_get_object(fNode) : NULL;
}

JsonArray *Json::Array() const {
	return fNode && JSON_NODE_HOLDS_ARRAY(fNode) ? json_node_get_array(fNode) : NULL;
}

Json Get(const char *method, const char *args) {
	char *result = NULL;
	Json out;
	if (wg_call(method, args, &result, 10000000) == WG_OK) {
		out = Json(result);
	}
	free(result);
	return out;
}

BString Change(const char *method, const BString &args) {
	char *result = NULL;
	const int status = wg_call(method, args.String(), &result, 10000000);
	BString error;
	switch (status) {
	case WG_OK:
		break;
	case WG_NOT_RUNNING:
		error = T("The WhiteGate service isn't running.");
		break;
	case WG_NOT_ALLOWED:
		error = T("Only WhiteGate's own programs can change WhiteGate.");
		break;
	default:
		error = result && *result ? result : T("WhiteGate didn't answer.");
		break;
	}
	free(result);
	return error;
}
