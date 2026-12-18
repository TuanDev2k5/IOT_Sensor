#ifndef UART_WIN32_H
#define UART_WIN32_H

#include <windows.h>
#include <stdbool.h>

typedef struct {
  HANDLE           hPort;
  HANDLE           hRxThread;
  CRITICAL_SECTION txLock;
  volatile bool    running;
  volatile bool    connected;
  char             portName[16];
  DWORD            baudRate;
  HWND             notifyHwnd;
  UINT             msgLine;
  UINT             msgDisconnect;
  UINT_PTR         source_id;
} uart_ctx_t;

void uart_ctx_init(uart_ctx_t *ctx);
void uart_ctx_destroy(uart_ctx_t *ctx);
int  uart_list_ports(char ports[][16], int max_ports);
bool uart_open(uart_ctx_t *ctx, const char *com_name, DWORD baud_rate,
               HWND notify_hwnd, UINT msg_line, UINT msg_disconnect);
void uart_close(uart_ctx_t *ctx);
bool uart_write_str(uart_ctx_t *ctx, const char *text);

#endif /* UART_WIN32_H */
