#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "protocol.h"
#include "node_json.h"

static proto_parse_result_t parse_body(const char *body, proto_msg_t *msg)
{
  char line[512];
  snprintf(line,sizeof(line),"$%s*%04X\r\n",body,proto_crc16_ccitt((const uint8_t *)body,strlen(body)));
  return proto_parse_line(line,msg);
}

int main(void)
{
  char buf[256];
  proto_msg_t msg;

  /* 1. Kiem tra tao khung CFG */
  int n = proto_build_cfg(buf, sizeof(buf), 500, 800, 2, 3);
  assert(n > 0);
  printf("CFG frame: %s", buf);

  /* 2. Kiem tra khung DATA hop le cho BH1750 + MAX31855K */
  const char *body = "DATA,seq=42,lux=385,lux_raw=392,s1_ok=1,s1_st=0,temp=3425,amb=2812,s2_aux=2812,s2_ok=1,s2_mode=2,s2_err=0,period=1000,adv=200,filt=1,mask=3";
  uint16_t crc = proto_crc16_ccitt((const uint8_t *)body, strlen(body));
  snprintf(buf, sizeof(buf), "$%s*%04X\r\n", body, (unsigned int)crc);

  assert(proto_parse_line(buf, &msg) == PROTO_MSG_DATA);
  assert(msg.data.seq == 42);
  assert(msg.data.lux == 385);
  assert(msg.data.lux_raw == 392);
  assert(msg.data.s1_ok == 1);
  assert(msg.data.temp_x100 == 3425);
  assert(msg.data.amb_x100 == 2812);
  assert(msg.data.s2_mode == 2);
  assert(msg.data.s2_err == 0);
  assert(msg.data.period_ms == 1000);

  /* 3. Kiem tra khung nhiet do am & bao loi Open Thermocouple (s2_err=1) */
  const char *fault_body = "DATA,seq=43,lux=120,lux_raw=122,s1_ok=1,s1_st=0,temp=-1525,amb=2750,s2_aux=2750,s2_ok=0,s2_mode=2,s2_err=1,period=1000,adv=200,filt=1,mask=3";
  crc = proto_crc16_ccitt((const uint8_t *)fault_body, strlen(fault_body));
  snprintf(buf, sizeof(buf), "$%s*%04X\r\n", fault_body, (unsigned int)crc);

  assert(proto_parse_line(buf, &msg) == PROTO_MSG_DATA);
  assert(msg.data.temp_x100 == -1525);
  assert(msg.data.amb_x100 == 2750);
  assert(msg.data.s2_ok == 0);
  assert(msg.data.s2_err == 1);

  /* 4. Kiem tra tu choi khung sai CRC */
  buf[10] = (buf[10] == '0') ? '1' : '0';
  assert(proto_parse_line(buf, &msg) == PROTO_ERR_CRC);

  /* 5. Kiem tra khung ACK */
  const char *ack_body = "ACK,period=500,adv=800,filt=2,mask=3,s2_mode=2";
  crc = proto_crc16_ccitt((const uint8_t *)ack_body, strlen(ack_body));
  snprintf(buf, sizeof(buf), "$%s*%04X\r\n", ack_body, (unsigned int)crc);
  assert(proto_parse_line(buf, &msg) == PROTO_MSG_ACK);
  assert(msg.ack.period_ms == 500);
  assert(msg.ack.adv_ms == 800);
  assert(msg.ack.filt == 2);
  assert(msg.ack.s2_mode == 2);

  /* 6. Kiem tra khung rac / loi dinh dang */
  assert(proto_parse_line("INVALID_GARBAGE", &msg) == PROTO_ERR_FORMAT);

  /* The exact NODE frame in the user's screenshot has a valid CRC. */
  assert(proto_parse_line("$NODE,id=2,type=2,seq=351,value=3235,aux=3606,ok=1,err=0,do=0,soil_pct=-1,period=1000,adv=200,filt=1,mask=2*31D9",&msg)==PROTO_MSG_NODE);
  assert(msg.node.id==2 && msg.node.value==3235 && msg.node.aux==3606);
  char json[768];
  assert(node_json(json,sizeof(json),&msg.node,"event_01","2026-12-13T07:00:00Z")>0);
  assert(strstr(json,"\"value\":32.35") && strstr(json,"\"aux\":36.06"));
  assert(parse_body("NODE,id=3,type=3,seq=4294967295,value=2400,aux=1934,ok=1,err=0,do=1,soil_pct=8239,period=1000,adv=200,filt=1,mask=2",&msg)==PROTO_MSG_NODE);
  assert(msg.node.seq==UINT32_MAX && msg.node.soil_pct_x100==8239 && msg.node.digital==1);
  node_json(json,sizeof(json),&msg.node,"event_02","2026-12-13T07:00:00Z");
  assert(strstr(json,"\"value\":2400") && strstr(json,"\"soil_do\":1"));
  assert(parse_body("NODE,id=2,type=2,seq=12,value=-1525,aux=65036,ok=1,err=0,do=0,soil_pct=-1,period=1000,adv=200,filt=1,mask=2",&msg)==PROTO_MSG_NODE);
  node_json(json,sizeof(json),&msg.node,"event_03","2026-12-13T07:00:00Z");
  assert(strstr(json,"\"value\":-15.25") && strstr(json,"\"aux\":-5.00"));
  assert(parse_body("NODE,id=2,type=2,seq=13,value=0,aux=0,ok=0,err=1,do=0,soil_pct=-1,period=1000,adv=200,filt=1,mask=2",&msg)==PROTO_MSG_NODE);
  node_json(json,sizeof(json),&msg.node,"event_04","2026-12-13T07:00:00Z");
  assert(strstr(json,"\"sensor_ok\":false") && strstr(json,"\"value\":null"));
  const char *invalid_nodes[]={
    "NODE,id=3,type=3,seq=1,value=4096,aux=0,ok=1,err=0,do=0,soil_pct=-1,period=1000,adv=200,filt=1,mask=2",
    "NODE,id=2,type=3,seq=1,value=2000,aux=0,ok=1,err=0,do=0,soil_pct=-1,period=1000,adv=200,filt=1,mask=2",
    "NODE,id=1,type=1,seq=1,value=5,aux=0,ok=1,err=0,do=0,soil_pct=-1,period=1000,adv=200,filt=1,mask=1,ok=0",
    "NODE,id=1,type=1,seq=1,value=5,aux=0,ok=1,err=0,do=0,soil_pct=-1,period=1000,adv=200,filt=1",
    "NODE,id=1,type=1,seq=4294967296,value=5,aux=0,ok=1,err=0,do=0,soil_pct=-1,period=1000,adv=200,filt=1,mask=1",
    "NODE,id=1,type=1,seq=1,value=5abc,aux=0,ok=1,err=0,do=0,soil_pct=-1,period=1000,adv=200,filt=1,mask=1"
  };
  for (size_t i=0;i<sizeof(invalid_nodes)/sizeof(invalid_nodes[0]);i++) assert(parse_body(invalid_nodes[i],&msg)==PROTO_ERR_FORMAT);

  printf("ALL PROTOCOL UNIT TESTS PASSED!\n");
  return 0;
}
