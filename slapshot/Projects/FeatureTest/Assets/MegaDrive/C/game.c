/* Slapshot test C module: counts frames, follows the pad and does 32-bit arithmetic that needs
 * the runtime's 68000 multiply and divide helpers. */
#include "slapshot_md.h"
#include "config.h"

volatile uint16_t score;
volatile uint16_t buttons;
volatile int32_t product;
volatile int32_t quotient;
volatile int32_t remainder_value;
volatile uint16_t shared_in;
volatile uint16_t shared_out;

int main(void)
{
	md_set_color(0, BACKDROP);
	for (;;)
	{
		md_wait_vblank();
		score++;
		buttons = md_read_pad(0);
		product = (int32_t)score * 100000;
		quotient = -1234567 / (int32_t)(score + 2);
		remainder_value = 1234567 % (int32_t)(score + 2);
		/* Scripts write shared_in; the module answers in shared_out. */
		shared_out = (uint16_t)(shared_in * 2 + 1);
	}
}
