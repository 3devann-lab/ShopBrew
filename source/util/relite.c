#include "util/relite.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

enum { N_CHAR, N_ANY, N_CLASS, N_GROUP, N_BOL, N_EOL };

typedef struct Seq Seq;

typedef struct {
    int type;
    int min, max;  // max < 0 = unbounded
    bool lazy;
    unsigned char ch;
    unsigned char cls[32];
    Seq* alts;
    int nalts;
} Node;

struct Seq {
    Node* nodes;
    int n, cap;
};

typedef struct {
    const char* p;
    bool err;
} Parser;

typedef struct {
    const char* s;
    int len;
    int steps;
} Ctx;

typedef struct Cont Cont;
struct Cont {
    int (*fn)(const Ctx* c, const Cont* self, int pos);
    const Node* node;
    int count, start, idx;
    const Seq* seq;
    const Cont* k;
};

static void seq_free(Seq* s);

static void node_free(Node* n) {
    for (int i = 0; i < n->nalts; i++) seq_free(&n->alts[i]);
    free(n->alts);
}

static void seq_free(Seq* s) {
    for (int i = 0; i < s->n; i++) node_free(&s->nodes[i]);
    free(s->nodes);
    s->nodes = NULL;
    s->n = s->cap = 0;
}

static Node* seq_push(Seq* s) {
    if (s->n == s->cap) {
        int nc = s->cap ? s->cap * 2 : 8;
        Node* nn = realloc(s->nodes, nc * sizeof(Node));
        if (!nn) return NULL;
        s->nodes = nn;
        s->cap = nc;
    }
    Node* n = &s->nodes[s->n++];
    memset(n, 0, sizeof(*n));
    n->min = n->max = 1;
    return n;
}

static void cls_set(unsigned char* c, int ch) {
    c[(ch & 0xFF) >> 3] |= 1 << (ch & 7);
}

static void cls_range(unsigned char* c, int a, int b) {
    for (int i = a; i <= b; i++) cls_set(c, i);
}

static void cls_escape(unsigned char* c, char e) {
    unsigned char tmp[32] = {0};
    bool neg = false;
    switch (e) {
        case 'D': neg = true; /* fallthrough */
        case 'd': cls_range(tmp, '0', '9'); break;
        case 'W': neg = true; /* fallthrough */
        case 'w':
            cls_range(tmp, 'a', 'z');
            cls_range(tmp, 'A', 'Z');
            cls_range(tmp, '0', '9');
            cls_set(tmp, '_');
            break;
        case 'S': neg = true; /* fallthrough */
        case 's':
            cls_set(tmp, ' ');
            cls_range(tmp, '\t', '\r');
            break;
        case 'n': cls_set(tmp, '\n'); break;
        case 't': cls_set(tmp, '\t'); break;
        default: cls_set(tmp, e); break;
    }
    for (int i = 0; i < 32; i++) c[i] |= neg ? (unsigned char)~tmp[i] : tmp[i];
}

static bool parse_alt(Parser* p, Node* group);

static bool parse_seq(Parser* p, Seq* seq) {
    while (*p->p && *p->p != '|' && *p->p != ')') {
        Node* n = seq_push(seq);
        if (!n) return false;
        char c = *p->p++;
        if (c == '.') n->type = N_ANY;
        else if (c == '^') n->type = N_BOL;
        else if (c == '$') n->type = N_EOL;
        else if (c == '(') {
            n->type = N_GROUP;
            if (p->p[0] == '?' && p->p[1] == ':') p->p += 2;
            if (!parse_alt(p, n) || *p->p != ')') return false;
            p->p++;
        } else if (c == '[') {
            n->type = N_CLASS;
            bool neg = *p->p == '^';
            if (neg) p->p++;
            bool first = true;
            while (*p->p && (*p->p != ']' || first)) {
                first = false;
                int a = (unsigned char)*p->p++;
                if (a == '\\' && *p->p) {
                    char e = *p->p++;
                    if (strchr("dDwWsSnt", e)) {
                        cls_escape(n->cls, e);
                        continue;
                    }
                    a = (unsigned char)e;
                }
                if (p->p[0] == '-' && p->p[1] && p->p[1] != ']') {
                    int b = (unsigned char)p->p[1];
                    p->p += 2;
                    if (b == '\\' && *p->p) b = (unsigned char)*p->p++;
                    cls_range(n->cls, a, b);
                } else {
                    cls_set(n->cls, a);
                }
            }
            if (*p->p != ']') return false;
            p->p++;
            if (neg)
                for (int i = 0; i < 32; i++) n->cls[i] = ~n->cls[i];
        } else if (c == '\\') {
            char e = *p->p;
            if (!e) return false;
            p->p++;
            if (strchr("dDwWsSnt", e)) {
                n->type = N_CLASS;
                cls_escape(n->cls, e);
            } else {
                n->type = N_CHAR;
                n->ch = (unsigned char)e;
            }
        } else if (c == '*' || c == '+' || c == '?' || c == '{') {
            return false;  // quantifier with nothing to repeat
        } else {
            n->type = N_CHAR;
            n->ch = (unsigned char)c;
        }
        // quantifier
        char q = *p->p;
        if (q == '*' || q == '+' || q == '?') {
            p->p++;
            n->min = q == '+' ? 1 : 0;
            n->max = q == '?' ? 1 : -1;
        } else if (q == '{' && (p->p[1] >= '0' && p->p[1] <= '9')) {
            char* end;
            long a = strtol(p->p + 1, &end, 10), b = a;
            if (*end == ',') {
                b = end[1] == '}' ? -1 : strtol(end + 1, &end, 10);
                if (*end == ',') end++;
            }
            if (*end != '}') return false;
            p->p = end + 1;
            n->min = (int)a;
            n->max = (int)b;
        } else {
            continue;
        }
        if (*p->p == '?') {
            n->lazy = true;
            p->p++;
        }
    }
    return true;
}

static bool parse_alt(Parser* p, Node* group) {
    while (true) {
        Seq* na = realloc(group->alts, (group->nalts + 1) * sizeof(Seq));
        if (!na) return false;
        group->alts = na;
        Seq* s = &group->alts[group->nalts++];
        memset(s, 0, sizeof(*s));
        if (!parse_seq(p, s)) return false;
        if (*p->p != '|') return true;
        p->p++;
    }
}

static int match_seq(const Ctx* c, const Seq* seq, int idx, int pos, const Cont* k);
static int rep(const Ctx* c, const Node* n, int count, int pos, const Seq* seq, int idx, const Cont* k);

static int after_one(const Ctx* c, const Cont* self, int pos) {
    if (pos == self->start && self->count >= self->node->min) return -1;  // empty iteration guard
    return rep(c, self->node, self->count + 1, pos, self->seq, self->idx, self->k);
}

static bool atom_match(const Node* n, unsigned char ch) {
    switch (n->type) {
        case N_CHAR: return ch == n->ch;
        case N_ANY: return ch != '\n';
        case N_CLASS: return (n->cls[ch >> 3] >> (ch & 7)) & 1;
    }
    return false;
}

static int one(const Ctx* c, const Node* n, int pos, const Cont* k) {
    if (n->type == N_GROUP) {
        for (int i = 0; i < n->nalts; i++) {
            int r = match_seq(c, &n->alts[i], 0, pos, k);
            if (r >= 0) return r;
        }
        return -1;
    }
    if (n->type == N_BOL) return pos == 0 ? k->fn(c, k, pos) : -1;
    if (n->type == N_EOL) return pos == c->len ? k->fn(c, k, pos) : -1;
    if (pos >= c->len || !atom_match(n, (unsigned char)c->s[pos])) return -1;
    return k->fn(c, k, pos + 1);
}

static int rep(const Ctx* c, const Node* n, int count, int pos, const Seq* seq, int idx, const Cont* k) {
    if (((Ctx*)c)->steps++ > 200000) return -1;
    bool can_more = n->max < 0 || count < n->max;
    Cont next = {after_one, n, count, pos, idx, seq, k};
    if (n->lazy) {
        if (count >= n->min) {
            int r = match_seq(c, seq, idx + 1, pos, k);
            if (r >= 0) return r;
        }
        return can_more ? one(c, n, pos, &next) : -1;
    }
    if (can_more) {
        int r = one(c, n, pos, &next);
        if (r >= 0) return r;
    }
    return count >= n->min ? match_seq(c, seq, idx + 1, pos, k) : -1;
}

static int match_seq(const Ctx* c, const Seq* seq, int idx, int pos, const Cont* k) {
    if (idx == seq->n) return k ? k->fn(c, k, pos) : pos;
    return rep(c, &seq->nodes[idx], 0, pos, seq, idx, k);
}

bool re_search(const char* pattern, const char* text, int* ms, int* me) {
    Node root;
    memset(&root, 0, sizeof(root));
    Parser p = {pattern, false};
    bool ok = parse_alt(&p, &root) && *p.p == 0;
    bool found = false;
    if (ok) {
        Seq top = {&root, 1, 1};
        root.type = N_GROUP;
        root.min = root.max = 1;
        Ctx c = {text, (int)strlen(text), 0};
        for (int start = 0; start <= c.len && !found; start++) {
            int r = match_seq(&c, &top, 0, start, NULL);
            if (r >= 0) {
                found = true;
                if (ms) *ms = start;
                if (me) *me = r;
            }
        }
    }
    node_free(&root);
    return found;
}

bool re_full_match(const char* pattern, const char* text) {
    size_t n = strlen(pattern) + 8;
    char* anchored = malloc(n);
    if (!anchored) return false;
    snprintf(anchored, n, "^(?:%s)$", pattern);
    bool r = re_search(anchored, text, NULL, NULL);
    free(anchored);
    return r;
}
