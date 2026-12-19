#include "../../runtime/portable/gfx.h"
#include "life.h"

uint64_t life_now_ns(void)
{
	return gfx_now_ns();
}
