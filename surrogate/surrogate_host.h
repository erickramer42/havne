#ifndef ECUIO_SURROGATE_HOST_H
#define ECUIO_SURROGATE_HOST_H

#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#include <windows.h>
#define ECUIO_PT_CALL __stdcall
typedef long pt_status;
extern HMODULE g_module;
extern HANDLE g_pipe;
extern bool g_fine_timer;
#else
#define ECUIO_PT_CALL
typedef int32_t pt_status;
#endif

bool host_read(void* buf, size_t len, size_t* got);
bool host_write(const void* buf, size_t len);
void host_line(const char* line, size_t len);
void host_stamp(char* out, size_t cap);
bool host_env(const char* name, char* buf, size_t cap);
void* host_symbol(const char* name);
void host_unload();

void stage(const char* fmt, ...);
void surrogate_read_knobs();
int surrogate_serve();

#endif
