#pragma once

#include <stddef.h>

void diag_log_add(const char *fmt, ...);
size_t diag_log_copy(char *out, size_t out_len);
