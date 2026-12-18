// SPDX-License-Identifier: Apache-2.0
#include "cube_scoped_files.h"
#include "cube_cards.h"

static const cube_host_v1 *host;
static cube_fs_request req;
static int io(unsigned op) {
  return ((const cube_scoped_host *)host)->scoped_files(host->owner, op, &req);
}
static const char *const roots[] = {"/data/cache", "/data/quickapp/cache",
                                    "/data/log", "/data/offlinelog"};
enum { SCAN, READY, CONFIRM, CLEAN, ERROR };
enum { START = 1, YES, CANCEL, REFRESH };
typedef struct {
  unsigned count, bytes;
} Total;
typedef struct {
  unsigned length, offset, seen, keep;
} Frame;
static Frame stack[9];
static unsigned root, depth, state, failed, partial, folders;
static int session;
static Total items[4], total, deleted;
static unsigned copy(uint8_t *out, const uint8_t *s) {
  unsigned n = 0;
  while ((*out++ = *s++))
    n++;
  return n;
}
static int prefix(const uint8_t *s, const char *p) {
  while (*p) {
    unsigned c = *s++;
    if (c >= 'A' && c <= 'Z')
      c += 32;
    if (c != (unsigned)*p++)
      return 0;
  }
  return 1;
}
static void add(Total *t, unsigned n) {
  t->count++;
  t->bytes = n > UINT32_MAX - t->bytes ? UINT32_MAX : t->bytes + n;
}
static void enter(unsigned length) {
  Frame *f = &stack[depth];
  f->length = length;
  f->offset = f->seen = f->keep = 0;
}
static void begin(unsigned phase) {
  state = phase;
  root = depth = 0;
  if (phase == SCAN) {
    total.count = total.bytes = partial = folders = 0;
    for (unsigned i = 0; i < 4; i++)
      items[i].count = items[i].bytes = 0;
  } else {
    deleted.count = deleted.bytes = failed = 0;
  }
  enter(copy(req.path, (const uint8_t *)roots[0] + 6));
}
static void problem(void) {
  stack[depth].keep = 1;
  if (state == CLEAN)
    failed++;
  else
    partial |= 1u << root;
}
static void finish_dir(void) {
  if (!depth) {
    if (++root < 4) {
      enter(copy(req.path, (const uint8_t *)roots[root] + 6));
      return;
    }
    if (state == CLEAN) {
      begin(SCAN);
      return;
    }
    state = READY;
    return;
  }
  unsigned keep = stack[depth--].keep;
  Frame *parent = &stack[depth];
  copy(req.entry.name, req.path + parent->length + 1);
  req.path[parent->length] = 0;
  if (state == CLEAN && !keep) {
    req.offset = parent->offset;
    req.entry.kind = CUBE_DIRECTORY_FOLDER;
    req.bytes = 0;
    if (!io(CUBE_FS_REMOVE))
      return;
    problem();
  }
  parent->offset++;
  parent->keep |= keep;
}
static void next(void) {
  Frame *f = &stack[depth];
  req.offset = f->offset;
  int rc = io(CUBE_FS_NEXT);
  if (rc <= 0 || f->seen == 400) {
    if (rc != 0 && !(rc == -2 && !depth && !f->seen))
      problem();
    finish_dir();
    return;
  }
  f->seen++;
  const uint8_t *name = req.entry.name;
  unsigned n = 0;
  while (n < sizeof req.entry.name && name[n] && name[n] != '/')
    n++;
  if (!n || n == sizeof req.entry.name || name[n] ||
      f->length + 1 + n >= sizeof req.path ||
      (name[0] == '.' && (n == 1 || (n == 2 && name[1] == '.')))) {
    problem();
    f->offset++;
    return;
  }
  if (root == 3 &&
      (prefix(name, "chaos-shot-") || prefix(name, "chaos-rec-"))) {
    f->keep = 1;
  } else if (req.entry.kind == CUBE_DIRECTORY_FOLDER) {
    if (depth == 8)
      problem();
    else {
      folders++;
      req.path[f->length] = '/';
      copy(req.path + f->length + 1, name);
      depth++;
      enter(f->length + 1 + n);
      return;
    }
  } else if (req.entry.kind == CUBE_DIRECTORY_FILE) {
    if (state == SCAN) {
      add(&items[root], req.bytes);
      add(&total, req.bytes);
    } else if (!io(CUBE_FS_REMOVE)) {
      add(&deleted, req.bytes);
      return;
    } else
      problem();
  } else
    f->keep = 1;
  f->offset++;
}
static char *append(char *p, const char *s) {
  while (*s)
    *p++ = *s++;
  *p = 0;
  return p;
}
static char *number(char *p, unsigned v) {
  char digits[10];
  unsigned i = 0;
  do {
    digits[i++] = '0' + v % 10;
    v /= 10;
  } while (v);
  while (i)
    *p++ = digits[--i];
  *p = 0;
  return p;
}
static void describe(char *p, Total t) {
  p = append(number(p, t.count), " 个文件 / ");
  unsigned v = t.bytes;
  if (v == UINT32_MAX) {
    append(p, "≥4 GB");
    return;
  }
  if (v < 1024) {
    append(number(p, v), " B");
    return;
  }
  unsigned shift = v >= 1048576 ? 20 : 10;
  p = append(number(p, v >> shift), ".");
  p = number(p, ((v & ((1u << shift) - 1)) * 10) >> shift);
  append(p, shift == 20 ? " MB" : " KB");
}
static int32_t activate(const cube_host_v1 *h) {
  if (!h || h->abi != 1 || h->size < sizeof(cube_scoped_host) || !h->redraw ||
      !((const cube_scoped_host *)h)->scoped_files)
    return -71;
  host = h;
  session = -1;
  return 0;
}
static int32_t deactivate(void) {
  host = NULL;
  return 0;
}
static const char *title(uint32_t page) { return page ? NULL : "缓存清理"; }
static int schedule(unsigned ms) {
  req.offset = ms;
  if (!io(CUBE_FS_DEFER))
    return 1;
  state = ERROR;
  return 0;
}
static unsigned cleaned;
static int32_t render(uint32_t page, const cube_ui_v1 *u) {
  if (!host || page || cube_layout(u, host->owner, 2, 2))
    return -22;
  int id = io(CUBE_FS_SESSION);
  if (id < 0) {
    u->row(u->parent, "当前安装包未获授权", NULL, 0, CUBE_ROW_INFO);
    return 0;
  }
  if (id != session) {
    session = id;
    cleaned = 0;
    begin(SCAN);
  }
  if (state == SCAN || state == CLEAN || state == CONFIRM)
    schedule(state == CONFIRM ? 10000 : 16);
  if (state == ERROR) {
    u->row(u->parent, "任务中断，重新扫描", NULL, REFRESH, CUBE_ROW_LINK);
    return 0;
  }
  if (state == SCAN || state == CLEAN) {
    u->row(u->parent,
           state == CLEAN ? "正在清理…"
           : cleaned      ? "正在复查…"
                          : "正在扫描…",
           NULL, 0, CUBE_ROW_INFO);
    return 0;
  }
  if (state == CONFIRM) {
    req.offset = YES;
    req.bytes = CANCEL;
    copy(req.path, (const uint8_t *)"确认清理缓存和日志吗？\n删除后无法恢复");
    if (!io(CUBE_FS_PROMPT))
      return 0;
    state = ERROR;
    u->row(u->parent, "请更新 Core 后重试", NULL, 0, CUBE_ROW_INFO);
    return 0;
  }
  char buf[64], label[64];
  if (cleaned) {
    char *p =
        append(number(append(label, "已删除 "), deleted.count), " 个，失败 ");
    number(p, failed);
    describe(buf, deleted);
    u->row(u->parent, label, buf, 0, CUBE_ROW_INFO);
  }
  describe(buf, total);
  u->row(u->parent,
         partial       ? "扫描不完整"
         : total.count ? "可清理缓存"
                       : "无可清理文件",
         buf, 0, CUBE_ROW_INFO);
  for (unsigned i = 0; i < 4; i++) {
    describe(buf, items[i]);
    u->row(u->parent, roots[i], partial & (1u << i) ? "未完整读取" : buf, 0,
           CUBE_ROW_INFO);
  }
  if (total.count || folders)
    u->row(u->parent, "开始清理", NULL, START, CUBE_ROW_PRIMARY);
  u->row(u->parent, "重新扫描", NULL, REFRESH, CUBE_ROW_LINK);
  return 0;
}
static int32_t event(uint32_t page, uint32_t action) {
  if (!host || page || session < 0 || session != io(CUBE_FS_SESSION))
    return -13;
  if (action == CUBE_FS_STEP && (state == SCAN || state == CLEAN)) {
    unsigned phase = state;
    for (unsigned i = 0; i < 8 && state == phase; i++)
      next();
    if (state == phase && schedule(16))
      return 0;
  } else if (state == READY && action == START && (total.count || folders))
    state = CONFIRM;
  else if (state == CONFIRM && action == YES) {
    req.offset = YES;
    if (io(CUBE_FS_CONSUME))
      return -13;
    cleaned = 1;
    begin(CLEAN);
  } else if (state == CONFIRM && (action == CANCEL || action == CUBE_FS_STEP))
    state = READY;
  else if ((state == READY || state == ERROR) && action == REFRESH) {
    cleaned = 0;
    begin(SCAN);
  } else
    return -22;
  host->redraw(host->owner);
  return 0;
}
const cube_plugin_v1 cube_plugin = {sizeof(cube_plugin_v1),
                                    CUBE_DESCRIPTOR_MAGIC,
                                    1,
                                    "cache_management",
                                    1,
                                    activate,
                                    deactivate,
                                    title,
                                    render,
                                    event};
