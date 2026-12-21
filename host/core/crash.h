#ifndef RT_CRASH_H
#define RT_CRASH_H

#define RT_EXIT_FATAL 3
#define RT_EXIT_CRASH 4

void rt_crash_arm(const char *log_path);
void rt_crash_begin(int code);
_Noreturn void rt_crash_end(const char *why, void *fault);
int rt_test_run(void);
void rt_test_frame(unsigned frame);

#endif
