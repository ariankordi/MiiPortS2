// Generated automatically with "fut". Do not edit.
#include <algorithm>
#include "TegraBlockLinear.hpp"

int TegraBlockLinear::getAddr(int x, int y, int widthInBlocks, int bpp, int blockHeight, bool ounceGob)
{
	int imageWidthInGobs = (widthInBlocks * bpp + 63) / 64;
	int gobAddr = y / (8 * blockHeight) * 512 * blockHeight * imageWidthInGobs + x * bpp / 64 * 512 * blockHeight + y % (8 * blockHeight) / 8 * 512;
	int bx = x * bpp;
	if (ounceGob)
		return gobAddr + bx % 64 / 32 * 256 + y % 8 / 4 * 128 + bx % 32 / 16 * 64 + y % 4 * 16 + bx % 16;
	return gobAddr + bx % 64 / 32 * 256 + y % 8 / 2 * 64 + bx % 32 / 16 * 32 + y % 2 * 16 + bx % 16;
}

int TegraBlockLinear::swizzledSize(int wBlocks, int hBlocks, int bpp, int blockHeight)
{
	return (wBlocks * bpp + 63) / 64 * 64 * powTwoAlign(hBlocks, blockHeight * 8);
}

void TegraBlockLinear::deswizzle(uint8_t const * src, int srcBaseOff, int widthInBlocks, int heightInBlocks, int bpp, int blockHeight, bool ounceGob, uint8_t * dst, int dstBaseOff)
{
	for (int y = 0; y < heightInBlocks; y++) {
		for (int x = 0; x < widthInBlocks; x++) {
			std::copy_n(src + (srcBaseOff + getAddr(x, y, widthInBlocks, bpp, blockHeight, ounceGob)), bpp, dst + (dstBaseOff + (y * widthInBlocks + x) * bpp));
		}
	}
}

int TegraBlockLinear::blockHeightFromSurfaceHeight(int heightInBlocks)
{
	int bh = pow2RoundUp(heightInBlocks / 8);
	if (bh > 16)
		bh = 16;
	if (bh < 1)
		bh = 1;
	return bh;
}

int TegraBlockLinear::pow2RoundUp(int x)
{
	if (x == 0)
		return 1;
	x--;
	x |= x >> 1;
	x |= x >> 2;
	x |= x >> 4;
	x |= x >> 8;
	x |= x >> 16;
	return x + 1;
}
