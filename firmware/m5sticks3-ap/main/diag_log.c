#include "diag_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define DIAG_LINES 36
#define DIAG_LINE  96

static char s_lines[DIAG_LINES][DIAG_LINE];
static int s_head;
static int s_count;
static SemaphoreHandle_t s_lock;

void diag_log_add(const char *fmt, ...)
{
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
    }
    char line[DIAG_LINE];
    int64_t sec = esp_timer_get_time() / 1000000;
    int n = snprintf(line, sizeof(line), "%llds ", (long long)sec);
    if (n < 0) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line + n, sizeof(line) - (size_t)n, fmt, ap);
    va_end(ap);

    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
    strncpy(s_lines[s_head], line, DIAG_LINE - 1);
    s_lines[s_head][DIAG_LINE - 1] = '\0';
    s_head = (s_head + 1) % DIAG_LINES;
    if (s_count < DIAG_LINES) {
        s_count++;
    }
    if (s_lock) {
        xSemaphoreGive(s_lock);
    }
}

size_t diag_log_copy(char *out, size_t out_len)
{
    if (out == NULL || out_len == 0) {
        return 0;
    }
    out[0] = '\0';
    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
    size_t used = 0;
    int start = (s_head - s_count + DIAG_LINES) % DIAG_LINES;
    for (int i = 0; i < s_count; i++) {
        const char *line = s_lines[(start + i) % DIAG_LINES];
        int n = snprintf(out + used, out_len - used, "%s\n", line);
        if (n < 0 || (size_t)n >= out_len - used) {
            break;
        }
        used += (size_t)n;
    }
    if (s_lock) {
        xSemaphoreGive(s_lock);
    }
    return used;
}
