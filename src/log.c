/*
 * r3patch - tiny log (see log.h).
 */
#include <stdarg.h>
#include <stdint.h>

#include "log.h"
#include "lv2_syscall.h"

static int32_t log_fd = -1;

void r3p_log_open(void)
{
	int32_t fd;
	if (log_fd >= 0) return;
	if (R3P_SC_RET(r3p_syscall(R3P_SC_FS_OPEN, R3P_PTR(R3P_LOG_PATH),
	                           R3P_O_WRONLY | R3P_O_CREAT | R3P_O_TRUNC,
	                           R3P_PTR(&fd), 0666, 0, 0)) == 0)
		log_fd = fd;
}

void r3p_log_close(void)
{
	if (log_fd < 0) return;
	r3p_syscall(R3P_SC_FS_CLOSE, (uint64_t)(uint32_t)log_fd, 0, 0, 0, 0, 0);
	log_fd = -1;
}

typedef struct { char b[256]; unsigned n; } line_t;

static void put(line_t *l, char c) { if (l->n < sizeof(l->b)) l->b[l->n++] = c; }

static void put_u(line_t *l, uint32_t v, unsigned base)
{
	char tmp[11];
	int i = 0;
	do { tmp[i++] = "0123456789abcdef"[v % base]; v /= base; } while (v);
	while (i) put(l, tmp[--i]);
}

void r3p_log(const char *fmt, ...)
{
	line_t l;
	va_list ap;
	uint64_t written = 0;

	if (log_fd < 0) return;
	l.n = 0;
	va_start(ap, fmt);
	for (; *fmt; fmt++) {
		if (*fmt != '%') { put(&l, *fmt); continue; }
		switch (*++fmt) {
		case 's': { const char *s = va_arg(ap, const char *);
		            if (!s) s = "(null)";
		            while (*s) put(&l, *s++);
		            break; }
		case 'd': { int32_t v = va_arg(ap, int32_t);
		            if (v < 0) { put(&l, '-'); put_u(&l, 0u - (uint32_t)v, 10); }
		            else put_u(&l, (uint32_t)v, 10);
		            break; }
		case 'u': put_u(&l, va_arg(ap, uint32_t), 10); break;
		case 'x': put_u(&l, va_arg(ap, uint32_t), 16); break;
		case '%': put(&l, '%'); break;
		case 0:   fmt--; break;
		default:  put(&l, '%'); put(&l, *fmt); break;
		}
	}
	va_end(ap);

	r3p_syscall(R3P_SC_FS_WRITE, (uint64_t)(uint32_t)log_fd, R3P_PTR(l.b), l.n,
	            R3P_PTR(&written), 0, 0);
}
