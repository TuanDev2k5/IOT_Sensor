#include "uart_win32.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static DWORD WINAPI uart_rx_thread(LPVOID param)
{
  uart_ctx_t *ctx = (uart_ctx_t *)param;
  char line_buf[512];
  size_t line_len = 0;
  char chunk[128];

  while (ctx->running) {
    DWORD bytes_read = 0;
    BOOL ok = ReadFile(ctx->hPort, chunk, sizeof(chunk), &bytes_read, NULL);
    if (!ok) {
      /* Mat ket noi cap USB / cong COM bi rut */
      if (ctx->running) {
        ctx->connected = false;
        if (ctx->notifyHwnd) {
          PostMessageA(ctx->notifyHwnd, ctx->msgDisconnect, ctx->source_id, (LPARAM)GetLastError());
        }
      }
      break;
    }

    if (bytes_read == 0) {
      DWORD err = 0;
      COMSTAT stat = { 0 };
      if (!ClearCommError(ctx->hPort, &err, &stat)) {
        if (ctx->running) {
          ctx->connected = false;
          if (ctx->notifyHwnd) {
            PostMessageA(ctx->notifyHwnd, ctx->msgDisconnect, ctx->source_id, (LPARAM)GetLastError());
          }
        }
        break;
      }
      continue;
    }

    for (DWORD i = 0; i < bytes_read; i++) {
      char c = chunk[i];
      if (c == '\r') {
        continue;
      }
      if (c == '\n') {
        if (line_len > 0) {
          line_buf[line_len] = '\0';
          if (ctx->notifyHwnd) {
            char *copy = _strdup(line_buf);
            if (copy) {
              if (!PostMessageA(ctx->notifyHwnd, ctx->msgLine, ctx->source_id, (LPARAM)copy)) {
                free(copy);
              }
            }
          }
          line_len = 0;
        }
      } else {
        if (line_len < sizeof(line_buf) - 1) {
          line_buf[line_len++] = c;
        } else {
          line_len = 0;
        }
      }
    }
  }
  return 0;
}

void uart_ctx_init(uart_ctx_t *ctx)
{
  memset(ctx, 0, sizeof(*ctx));
  ctx->hPort = INVALID_HANDLE_VALUE;
  InitializeCriticalSection(&ctx->txLock);
}

void uart_ctx_destroy(uart_ctx_t *ctx)
{
  uart_close(ctx);
  DeleteCriticalSection(&ctx->txLock);
}

int uart_list_ports(char ports[][16], int max_ports)
{
  int found = 0;
  char target[256];
  for (int i = 1; i <= 64 && found < max_ports; i++) {
    char name[16];
    snprintf(name, sizeof(name), "COM%d", i);
    if (QueryDosDeviceA(name, target, sizeof(target)) > 0) {
      snprintf(ports[found], 16, "%s", name);
      found++;
    }
  }
  return found;
}

bool uart_open(uart_ctx_t *ctx, const char *com_name, DWORD baud_rate,
               HWND notify_hwnd, UINT msg_line, UINT msg_disconnect)
{
  uart_close(ctx);

  char dev_path[32];
  snprintf(dev_path, sizeof(dev_path), "\\\\.\\%s", com_name);

  HANDLE h = CreateFileA(dev_path,
                         GENERIC_READ | GENERIC_WRITE,
                         0,
                         NULL,
                         OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL,
                         NULL);
  if (h == INVALID_HANDLE_VALUE) {
    return false;
  }

  PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR | PURGE_RXABORT | PURGE_TXABORT);

  COMMTIMEOUTS to = { 0 };
  to.ReadIntervalTimeout         = 20;
  to.ReadTotalTimeoutConstant    = 100;
  to.ReadTotalTimeoutMultiplier  = 1;
  to.WriteTotalTimeoutConstant   = 300;
  to.WriteTotalTimeoutMultiplier = 0;
  SetCommTimeouts(h, &to);

  DCB dcb = { 0 };
  dcb.DCBlength = sizeof(DCB);
  if (!GetCommState(h, &dcb)) {
    CloseHandle(h);
    return false;
  }
  dcb.BaudRate      = baud_rate;
  dcb.ByteSize      = 8;
  dcb.Parity        = NOPARITY;
  dcb.StopBits      = ONESTOPBIT;
  dcb.fBinary       = TRUE;
  dcb.fParity       = FALSE;
  dcb.fOutxCtsFlow  = FALSE;
  dcb.fOutxDsrFlow  = FALSE;
  dcb.fDtrControl   = DTR_CONTROL_ENABLE;
  dcb.fRtsControl   = RTS_CONTROL_DISABLE;
  dcb.fOutX         = FALSE;
  dcb.fInX          = FALSE;

  if (!SetCommState(h, &dcb)) {
    CloseHandle(h);
    return false;
  }

  ctx->hPort         = h;
  ctx->baudRate      = baud_rate;
  ctx->notifyHwnd    = notify_hwnd;
  ctx->msgLine       = msg_line;
  ctx->msgDisconnect = msg_disconnect;
  snprintf(ctx->portName, sizeof(ctx->portName), "%s", com_name);
  ctx->running       = true;
  ctx->connected     = true;

  ctx->hRxThread = CreateThread(NULL, 0, uart_rx_thread, ctx, 0, NULL);
  if (!ctx->hRxThread) {
    ctx->running = false;
    ctx->connected = false;
    CloseHandle(h);
    ctx->hPort = INVALID_HANDLE_VALUE;
    return false;
  }
  return true;
}

void uart_close(uart_ctx_t *ctx)
{
  ctx->running = false;
  ctx->connected = false;

  if (ctx->hPort != INVALID_HANDLE_VALUE) {
    CancelIoEx(ctx->hPort, NULL);
    CloseHandle(ctx->hPort);
    ctx->hPort = INVALID_HANDLE_VALUE;
  }
  if (ctx->hRxThread) {
    WaitForSingleObject(ctx->hRxThread, 1000);
    CloseHandle(ctx->hRxThread);
    ctx->hRxThread = NULL;
  }
}

bool uart_write_str(uart_ctx_t *ctx, const char *text)
{
  if (!ctx->connected || ctx->hPort == INVALID_HANDLE_VALUE || !text) {
    return false;
  }
  EnterCriticalSection(&ctx->txLock);
  DWORD len = (DWORD)strlen(text);
  DWORD written = 0;
  BOOL ok = WriteFile(ctx->hPort, text, len, &written, NULL);
  LeaveCriticalSection(&ctx->txLock);
  return (ok && written == len);
}
