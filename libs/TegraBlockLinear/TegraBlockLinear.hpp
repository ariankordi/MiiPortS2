// Generated automatically with "fut". Do not edit.
#pragma once
#include <cstdint>
class TegraBlockLinear;

/**
 * Tegra block-linear deswizzle, trimmed fork for MiiPort.
 * 
 * <p>Source: mii-fusion-experiments (Arian Kordi), Resource/NX/ResourceTextureDecoderNX.fu,
 * https://try.gogs.io/arian/mii-fusion-experiments (HEAD 5631614 plus the
 * uncommitted Ounce GOB edit in that working tree).
 * Which itself was ported from AboodXD BNTX Extractor (MIT):
 * https://github.com/aboood40091/BNTX-Extractor/blob/master/swizzle.py
 * <p>Changes from upstream:
 * - Kept only the TegraBlockLinear class; dropped ResourceTextureDecoderNX, which
 * depends on the rest of the Resource library.
 * - GetAddr and Deswizzle take an ounceGob argument choosing the GOB-internal layout:
 * false is the upstream committed (Switch 1 / NX) layout, true is the Switch 2 (Ounce)
 * layout from the uncommitted working-tree edit. The caller picks it at compile time.
 * <p>Generated from a local, uncommitted .fu fork (MiiPort scratch/TegraBlockLinear.fu):
 * fut -o libs/TegraBlockLinear/TegraBlockLinear.cpp scratch/TegraBlockLinear.fu
 */
class TegraBlockLinear
{
public:
	/**
	 * Returns the tiled byte offset of block (x, y) in a block-linear surface.
	 * widthInBlocks and bpp are in block units.
	 * blockHeight is the GOB height parameter (power of two, 1..16).
	 * ounceGob selects the Switch 2 GOB-internal layout instead of the Switch 1 one.
	 */
	static int getAddr(int x, int y, int widthInBlocks, int bpp, int blockHeight, bool ounceGob);
	/**
	 * Returns the swizzled byte size of a block-linear surface.
	 */
	static int swizzledSize(int wBlocks, int hBlocks, int bpp, int blockHeight);
	/**
	 * Deswizzle a block-linear surface into a linear output buffer.
	 * Reads from src[srcBaseOff..] and writes to dst[dstBaseOff..].
	 * dst region must be widthInBlocks * heightInBlocks * bpp bytes.
	 */
	static void deswizzle(uint8_t const * src, int srcBaseOff, int widthInBlocks, int heightInBlocks, int bpp, int blockHeight, bool ounceGob, uint8_t * dst, int dstBaseOff);
	/**
	 * Compute the GOB blockHeight parameter from surface height in blocks.
	 * Returns the smallest power of two &gt;= heightInBlocks/8, clamped to [1, 16].
	 */
	static int blockHeightFromSurfaceHeight(int heightInBlocks);
private:
	TegraBlockLinear() = delete;
	static constexpr int powTwoAlign(int x, int align)
	{
		return (x + align - 1) / align * align;
	}
	static int pow2RoundUp(int x);
};
