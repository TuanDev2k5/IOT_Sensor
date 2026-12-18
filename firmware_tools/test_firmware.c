#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "lm393_driver.h"
#include "ble_node_payload.h"

int main(void)
{
  uint16_t percentage = 123;
  assert(lm393_raw_to_mv(0, 3300) == 0);
  assert(lm393_raw_to_mv(4095, 3300) == 3300);
  assert(lm393_raw_to_mv(2048, 3300) == 1650);
  assert(!lm393_relative_x100(2000, 2000, 2000, &percentage));
  assert(!lm393_relative_x100(2000, 2000, 1950, &percentage));
  assert(!lm393_relative_x100(5000, 3000, 1000, &percentage));
  assert(lm393_relative_x100(3000, 3000, 1000, &percentage) && percentage == 0);
  assert(lm393_relative_x100(1000, 3000, 1000, &percentage) && percentage == 10000);
  assert(lm393_relative_x100(2000, 3000, 1000, &percentage) && percentage == 5000);
  assert(lm393_relative_x100(0, 3000, 1000, &percentage) && percentage == 10000);
  assert(lm393_relative_x100(4095, 3000, 1000, &percentage) && percentage == 0);
  assert(lm393_relative_x100(2000, 1000, 3000, &percentage) && percentage == 5000);
  /* User's initial soil calibration: dry 3102; wet range midpoint 2250. */
  assert(lm393_relative_x100(3102, 3102, 2250, &percentage) && percentage == 0);
  assert(lm393_relative_x100(2250, 3102, 2250, &percentage) && percentage == 10000);
  assert(lm393_relative_x100(2676, 3102, 2250, &percentage) && percentage == 5000);
  assert(lm393_relative_x100(2100, 3102, 2250, &percentage) && percentage == 10000);
  assert(lm393_relative_x100(2400, 3102, 2250, &percentage) && percentage == 8239);
  uint8_t p[31];
  ble_node_encode(p, 2, 2, 1, 0x1234, -100, 0x0AFC, 1000, 200, "I26_02");
  const uint8_t expected[] = {
      2,1,6,19,255,255,2,3,2,2,1,0x12,0x34,255,255,255,0x9c,
      0x0a,0xfc,3,0xe8,0,0xc8,7,9,'I','2','6','_','0','2'};
  assert(sizeof(expected) == 31 && memcmp(p, expected, 31) == 0);
  ble_node_encode(p, 2, 2, 1, 65535, 135000, 0, 10000, 100, "I26_02");
  assert(p[11] == 255 && p[12] == 255);
  assert(p[13] == 0 && p[14] == 2 && p[15] == 0x0f && p[16] == 0x58);
  ble_node_encode(p, 3, 3, 3, 1, 2048, 1650, 1000, 200, "I26_03");
  assert(p[8] == 3 && p[9] == 3 && p[10] == 3 && p[15] == 8 && p[16] == 0);
  puts("FIRMWARE_MATH_AND_BLE_GOLDEN_VECTORS_OK");
  return 0;
}
