/*
 * r3patch - tiny log to /dev_hdd0/tmp/r3patch.log (no libc).
 * The file is truncated at plugin start and kept open until stop.
 */
#ifndef R3P_LOG_H
#define R3P_LOG_H

#define R3P_LOG_PATH "/dev_hdd0/tmp/r3patch.log"

void r3p_log_open(void);
void r3p_log_close(void);

/* printf-style subset: %s %d %u %x %%. Integers are 32-bit. A newline is
 * not added. Lines longer than 256 bytes are cut. */
void r3p_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif
