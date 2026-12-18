/* Read-only hardware check: opens up to 3 VCOM ports, sends no commands.
   Usage: test_uart_capture.exe capture.txt COM5 COM4 COM9 */
#include "uart_win32.h"
#include "protocol.h"
#include <stdio.h>
#include <stdlib.h>
static FILE *capture;
static unsigned counts[3],bad[3];
static const char *names[3];
static LRESULT CALLBACK receiver(HWND hwnd,UINT message,WPARAM wp,LPARAM lp)
{
  if (message==WM_APP+1) {
    char *line=(char *)lp;
    proto_msg_t parsed;
    proto_parse_result_t kind=proto_parse_line(line,&parsed);
    if (wp<3 && (kind==PROTO_MSG_NODE || kind==PROTO_MSG_DATA)) {
      if (!counts[wp]) {
        if (kind==PROTO_MSG_NODE) printf("%s: I26_0%u, value=%ld aux=%u ok=%u, CRC OK\n",names[wp],parsed.node.id,(long)parsed.node.value,parsed.node.aux,parsed.node.ok);
        else printf("%s: Cau 1 DATA, CRC OK\n",names[wp]);
      }
      counts[wp]++;
      if (capture) fprintf(capture,"%s\n",line);
    } else if (wp<3 && kind!=PROTO_MSG_ACK && kind!=PROTO_MSG_ERR) bad[wp]++;
    free(line);return 0;
  }
  return DefWindowProcA(hwnd,message,wp,lp);
}
int main(int argc,char **argv)
{
  if (argc<3 || argc>5) return 10;
  capture=fopen(argv[1],"w");if (!capture) return 11;
  WNDCLASSA wc={0};wc.lpfnWndProc=receiver;wc.lpszClassName="IoT26Capture";wc.hInstance=GetModuleHandleA(NULL);
  RegisterClassA(&wc);
  HWND hwnd=CreateWindowA(wc.lpszClassName,"",0,0,0,0,0,HWND_MESSAGE,NULL,wc.hInstance,NULL);
  uart_ctx_t ports[3];
  for (int i=0;i<argc-2;i++) {
    names[i]=argv[i+2];uart_ctx_init(&ports[i]);ports[i].source_id=(UINT_PTR)i;
    if (!uart_open(&ports[i],names[i],115200,hwnd,WM_APP+1,WM_APP+2)) printf("%s: open failed (%lu)\n",names[i],(unsigned long)GetLastError());
  }
  ULONGLONG start=GetTickCount64();
  MSG msg;
  while (GetTickCount64()-start<5500) {
    while (PeekMessageA(&msg,NULL,0,0,PM_REMOVE)) DispatchMessageA(&msg);
    Sleep(10);
  }
  for (int i=0;i<argc-2;i++) uart_ctx_destroy(&ports[i]);
  while (PeekMessageA(&msg,NULL,0,0,PM_REMOVE)) DispatchMessageA(&msg);
  fclose(capture);capture=NULL;
  int result=0;
  for (int i=0;i<argc-2;i++) {printf("%s: valid=%u bad=%u\n",names[i],counts[i],bad[i]);if (!counts[i]) result=2;}
  DestroyWindow(hwnd);return result;
}
