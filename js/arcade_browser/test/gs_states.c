// Draws the same picture on every frame while going through a lot of different GS states.
// Used to make sure that changes to the renderer don't have an impact on what's displayed.
#include <kernel.h>
#include <tamtypes.h>

#define REG64(address) (*(volatile u64*)(address))
#define REG32(address) (*(volatile u32*)(address))

#define GS_PMODE REG64(0x12000000)
#define GS_DISPFB2 REG64(0x12000090)
#define GS_DISPLAY2 REG64(0x120000A0)
#define GS_BGCOLOR REG64(0x120000E0)
#define GS_CSR REG64(0x12001000)

#define D2_CHCR REG32(0x1000A000)
#define D2_MADR REG32(0x1000A010)
#define D2_QWC REG32(0x1000A020)
#define D_CTRL REG32(0x1000E000)

enum
{
	PRIM = 0x00,
	RGBAQ = 0x01,
	UV = 0x03,
	XYZF2 = 0x04,
	XYZ2 = 0x05,
	TEX0_1 = 0x06,
	CLAMP_1 = 0x08,
	TEX1_1 = 0x14,
	XYOFFSET_1 = 0x18,
	PRMODECONT = 0x1A,
	TEXA = 0x3B,
	FOGCOL = 0x3D,
	TEXFLUSH = 0x3F,
	SCISSOR_1 = 0x40,
	ALPHA_1 = 0x42,
	COLCLAMP = 0x46,
	TEST_1 = 0x47,
	FRAME_1 = 0x4C,
	ZBUF_1 = 0x4E,
	BITBLTBUF = 0x50,
	TRXPOS = 0x51,
	TRXREG = 0x52,
	TRXDIR = 0x53,
};

enum
{
	PSMCT32 = 0x00,
	PSMCT24 = 0x01,
	PSMCT16 = 0x02,
	PSMT8 = 0x13,
	PSMT4 = 0x14,
};

enum
{
	PRIM_TRIANGLE = 3,
	PRIM_TRIANGLESTRIP = 4,
	PRIM_SPRITE = 6,
	PRIM_IIP = 0x008,
	PRIM_TME = 0x010,
	PRIM_FGE = 0x020,
	PRIM_ABE = 0x040,
	PRIM_FST = 0x100,
};

#define SCREEN_WIDTH 640
#define SCREEN_HEIGHT 448
#define SCREEN_PAGES 140
#define PAGE_Z (SCREEN_PAGES * 2)
#define PAGE_TARGET (SCREEN_PAGES * 3)
#define PAGE_TEXTURES (PAGE_TARGET + 8)

#define PAGE_STRIP (PAGE_TEXTURES + 28)

#define BLOCK(page) ((page)*32)
#define TEXTURE_T8(index) (BLOCK(PAGE_TEXTURES) + (index)*32)
#define TEXTURE_T4(index) (BLOCK(PAGE_TEXTURES + 4) + (index)*32)
#define TEXTURE_CT32(index) (BLOCK(PAGE_TEXTURES + 8) + (index)*64)
#define TEXTURE_CT16(index) (BLOCK(PAGE_TEXTURES + 16) + (index)*32)
#define PALETTE_T8(index) (BLOCK(PAGE_TEXTURES + 24) + (index)*4)
#define PALETTE_T4(index) (BLOCK(PAGE_TEXTURES + 25) + (index)*1)

static u64 g_packet[0x20000] __attribute__((aligned(64)));
static u64* g_ptr;
static u64* g_tag;
static u32 g_random;

static void openTag()
{
	g_tag = g_ptr;
	g_ptr += 2;
}

static void closeTag(int eop)
{
	u64 count = ((g_ptr - g_tag) / 2) - 1;
	g_tag[0] = count | ((u64)eop << 15) | (1ULL << 60);
	g_tag[1] = 0x0E;
}

static void reg(u64 address, u64 data)
{
	g_ptr[0] = data;
	g_ptr[1] = address;
	g_ptr += 2;
}

static void send()
{
	closeTag(1);
	FlushCache(0);
	D2_MADR = (u32)g_packet & 0x1FFFFFFF;
	D2_QWC = (g_ptr - g_packet) / 2;
	D2_CHCR = 0x101;
	while(D2_CHCR & 0x100)
		;
	g_ptr = g_packet;
	openTag();
}

static u32 randomValue(u32 max)
{
	g_random = (g_random * 1103515245) + 12345;
	return ((g_random >> 16) & 0x7FFF) % max;
}

static void upload(u32 block, u32 width, u32 psm, int x, int y, int w, int h, u32 bitsPerPixel, u32 (*generate)(int, int, u32), u32 parameter)
{
	reg(BITBLTBUF, ((u64)block << 32) | ((u64)(width / 64) << 48) | ((u64)psm << 56));
	reg(TRXPOS, ((u64)x << 32) | ((u64)y << 48));
	reg(TRXREG, (u64)w | ((u64)h << 32));
	reg(TRXDIR, 0);
	closeTag(0);

	u32 size = (w * h * bitsPerPixel) / 8;
	g_ptr[0] = (size / 16) | (2ULL << 58);
	g_ptr[1] = 0;
	g_ptr += 2;

	u8* pixels = (u8*)g_ptr;
	for(int py = 0; py < h; py++)
	{
		for(int px = 0; px < w; px++)
		{
			u32 index = px + (py * w);
			u32 pixel = generate(px, py, parameter);
			switch(bitsPerPixel)
			{
			case 4:
				if(index & 1)
					pixels[index / 2] |= (pixel & 0x0F) << 4;
				else
					pixels[index / 2] = pixel & 0x0F;
				break;
			case 8:
				pixels[index] = pixel;
				break;
			case 16:
				((u16*)pixels)[index] = pixel;
				break;
			default:
				((u32*)pixels)[index] = pixel;
				break;
			}
		}
	}
	g_ptr += size / 8;
	openTag();
	reg(TEXFLUSH, 0);
}

static u32 generateIndices(int x, int y, u32 parameter)
{
	return (parameter & 1) ? ((x ^ y) * 4) + (parameter * 16) : ((x * y) / 8) + (y * 2);
}

static u32 generateIndices4(int x, int y, u32 parameter)
{
	return (parameter & 1) ? ((x / 4) ^ (y / 4)) : ((x + y) / 8);
}

static u32 generatePalette(int x, int y, u32 parameter)
{
	u32 index = x + (y * 16);
	u32 r = (index * (3 + parameter)) & 0xFF;
	u32 g = (index * (7 + parameter * 2) + 64) & 0xFF;
	u32 b = 255 - ((index * (2 + parameter)) & 0xFF);
	u32 a = (index * 5) & 0xFF;
	return r | (g << 8) | (b << 16) | ((a > 0x80 ? 0x80 : a) << 24);
}

static u32 generatePalette4(int x, int y, u32 parameter)
{
	return generatePalette(((x + (y * 8)) * 16) & 15, (x + (y * 8)) & 15, parameter);
}

static u32 generateColors(int x, int y, u32 parameter)
{
	return ((x * 4) & 0xFF) | (((y * 4) & 0xFF) << 8) | ((((x + y) * (parameter + 1)) & 0xFF) << 16) | (((x * 2) & 0x7F) << 24);
}

static u32 generateColors16(int x, int y, u32 parameter)
{
	return (x & 0x1F) | ((y & 0x1F) << 5) | (((x ^ y) & 0x1F) << 10) | ((((x / 8) + (y / 8) + parameter) & 1) << 15);
}

static u64 tex0(u32 block, u32 width, u32 psm, u32 logWidth, u32 logHeight, u32 function, u32 palette)
{
	return (u64)block | ((u64)(width / 64) << 14) | ((u64)psm << 20) | ((u64)logWidth << 26) | ((u64)logHeight << 30) |
	       (1ULL << 34) | ((u64)function << 35) | ((u64)palette << 37) | (1ULL << 61);
}

static u64 position(int x, int y, u32 z)
{
	return (u64)((x + 1024) * 16) | ((u64)((y + 1024) * 16) << 16) | ((u64)z << 32);
}

static u64 color(u32 r, u32 g, u32 b, u32 a)
{
	return (u64)r | ((u64)g << 8) | ((u64)b << 16) | ((u64)a << 24) | (0x3F800000ULL << 32);
}

static u64 texel(int u, int v)
{
	return (u64)(u * 16) | ((u64)(v * 16) << 16);
}

static void sprite(u32 flags, int x0, int y0, int x1, int y1, int u0, int v0, int u1, int v1, u32 z, u64 rgba)
{
	reg(PRIM, PRIM_SPRITE | PRIM_FST | flags);
	reg(RGBAQ, rgba);
	reg(UV, texel(u0, v0));
	reg(XYZ2, position(x0, y0, z));
	reg(UV, texel(u1, v1));
	reg(XYZ2, position(x1, y1, z));
}

static void setFrame(u32 page, u32 width, u32 psm, u32 mask)
{
	reg(FRAME_1, (u64)page | ((u64)(width / 64) << 16) | ((u64)psm << 24) | ((u64)mask << 32));
}

static void setScissor(int x0, int y0, int x1, int y1)
{
	reg(SCISSOR_1, (u64)x0 | ((u64)x1 << 16) | ((u64)y0 << 32) | ((u64)y1 << 48));
}

#define TEST_Z_ALWAYS (0x10000ULL | (1ULL << 17))
#define TEST_Z_GEQUAL (0x10000ULL | (2ULL << 17))
#define TEST_Z_GREATER (0x10000ULL | (3ULL << 17))

static u64 randomTest()
{
	static const u64 depthTests[] = {TEST_Z_ALWAYS, TEST_Z_GEQUAL, TEST_Z_GEQUAL, TEST_Z_GREATER};
	u64 test = depthTests[randomValue(4)];
	if(randomValue(3) == 0)
	{
		u64 method = randomValue(8);
		u64 reference = randomValue(0x80);
		u64 fail = randomValue(4);
		test |= 1 | (method << 1) | (reference << 4) | (fail << 12);
	}
	return test;
}

static u64 randomAlpha()
{
	static const u64 alphas[] =
	    {
	        0x44ULL,                       //Cs * As + Cd * (1 - As)
	        0x48ULL,                       //Cs * As + Cd
	        0x64ULL | (0x80ULL << 32),     //Cs * FIX + Cd * (1 - FIX)
	        0x64ULL | (0x30ULL << 32),     //
	        0x68ULL | (0x40ULL << 32),     //Cs * FIX + Cd
	        0x42ULL,                       //Cd - Cs * As
	        0x54ULL,                       //Cs * Ad + Cd * (1 - Ad)
	        0x0AULL,                       //Cs
	    };
	return alphas[randomValue(8)];
}

static void setRandomTexture(u32 function)
{
	u32 index = randomValue(4);
	switch(randomValue(4))
	{
	case 0:
		reg(TEX0_1, tex0(TEXTURE_T8(index), 128, PSMT8, 6, 6, function, PALETTE_T8(randomValue(4))));
		break;
	case 1:
		reg(TEX0_1, tex0(TEXTURE_T4(index), 128, PSMT4, 6, 6, function, PALETTE_T4(randomValue(4))));
		break;
	case 2:
		reg(TEX0_1, tex0(TEXTURE_CT32(index), 64, PSMCT32, 6, 6, function, 0));
		break;
	default:
		reg(TEX0_1, tex0(TEXTURE_CT16(index), 64, PSMCT16, 6, 6, function, 0));
		break;
	}
	reg(TEX1_1, randomValue(2) ? 0x60 : 0);

	static const u64 clamps[] = {0x00, 0x05, 0x01, 0x04};
	u32 clamp = randomValue(6);
	if(clamp < 4)
		reg(CLAMP_1, clamps[clamp]);
	else if(clamp == 4)
		reg(CLAMP_1, 0x0A | (8ULL << 4) | (40ULL << 14) | (4ULL << 24) | (50ULL << 34)); //Region clamp
	else
		reg(CLAMP_1, 0x0F | (15ULL << 4) | (32ULL << 14) | (31ULL << 24) | (0ULL << 34)); //Region repeat
}

static void drawCell(int x, int y, int layer)
{
	u32 flags = 0;
	if(randomValue(4) != 0) flags |= PRIM_TME;
	if(randomValue(2) != 0) flags |= PRIM_ABE;
	if(randomValue(4) == 0) flags |= PRIM_FGE;

	//Change states in a random order, sometimes leaving the previous ones
	if(randomValue(4) != 0) setRandomTexture(randomValue(4));
	if(randomValue(2) != 0) reg(TEST_1, randomTest());
	if(randomValue(2) != 0) reg(ALPHA_1, randomAlpha());
	if(randomValue(4) == 0) reg(ZBUF_1, PAGE_Z | ((u64)randomValue(2) << 32));

	int x0 = x + 4 + (layer * 10);
	int y0 = y + 4 + (layer * 8);
	int x1 = x0 + 44;
	int y1 = y0 + 44;
	u32 z = 0x100000 + (randomValue(16) * 0x1000);
	u64 rgba = color(randomValue(256), randomValue(256), randomValue(256), randomValue(0x81));

	if(randomValue(6) == 0) setScissor(x0 + 6, y0 + 6, x1 - 6, y1 - 6);

	if(randomValue(3) != 0)
	{
		int u1 = randomValue(2) ? 64 : 100;
		if(flags & PRIM_FGE)
		{
			reg(PRIM, PRIM_SPRITE | PRIM_FST | flags);
			reg(RGBAQ, rgba);
			reg(UV, texel(0, 0));
			reg(XYZF2, position(x0, y0, z) | (0x60ULL << 56));
			reg(UV, texel(u1, u1));
			reg(XYZF2, position(x1, y1, z) | (0x60ULL << 56));
		}
		else
		{
			sprite(flags, x0, y0, x1, y1, 0, 0, u1, u1, z, rgba);
		}
	}
	else
	{
		flags &= ~PRIM_FGE;
		reg(PRIM, PRIM_TRIANGLESTRIP | PRIM_FST | PRIM_IIP | flags);
		for(int i = 0; i < 4; i++)
		{
			reg(RGBAQ, color(randomValue(256), randomValue(256), randomValue(256), randomValue(0x81)));
			reg(UV, texel((i & 1) ? 64 : 0, (i & 2) ? 64 : 0));
			reg(XYZ2, position((i & 1) ? x1 : x0, (i & 2) ? y1 : y0, z + (i * 0x1000)));
		}
	}

	setScissor(0, 0, SCREEN_WIDTH - 1, SCREEN_HEIGHT - 1);
}

//Coordinates are at the center of texels, rows can be mirrored by using a starting point that's on the right
static void copyTile(u32 flags, int x, int y, int u, int v, int mirrored, u64 rgba)
{
	int u0 = (u * 16) + 8;
	int v0 = (v * 16) + 8;
	int u1 = u0 + ((mirrored ? -64 : 64) * 16);
	reg(PRIM, PRIM_SPRITE | PRIM_FST | PRIM_TME | flags);
	reg(RGBAQ, rgba);
	reg(UV, (u64)u0 | ((u64)v0 << 16));
	reg(XYZ2, position(x, y, 1));
	reg(UV, (u64)u1 | ((u64)(v0 + (32 * 16)) << 16));
	reg(XYZ2, position(x + 64, y + 32, 1));
}

//Flips the whole screen in strips made of small areas, left and right sides are swapped by using a separate buffer
static void flipScreen(u32 framePage)
{
	u64 screen = tex0(BLOCK(framePage), SCREEN_WIDTH, PSMCT32, 10, 9, 1, 0);
	u64 strip = tex0(BLOCK(PAGE_STRIP), SCREEN_WIDTH, PSMCT32, 10, 6, 1, 0);
	u64 gray = color(128, 128, 128, 0x80);
	reg(TEST_1, TEST_Z_ALWAYS);
	reg(ALPHA_1, 0x44);
	reg(CLAMP_1, 0x05);
	reg(TEX1_1, 0x60);
	reg(ZBUF_1, PAGE_Z | (1ULL << 32));
	for(int top = 0; top < SCREEN_HEIGHT; top += 64)
	{
		setFrame(PAGE_STRIP, SCREEN_WIDTH, PSMCT32, 0);
		setScissor(0, 0, SCREEN_WIDTH - 1, 63);
		reg(TEX0_1, screen);
		for(int i = 0; i < 10; i++)
		{
			copyTile(0, (i / 2) * 64, (i & 1) * 32, (i / 2) * 64, top + ((i & 1) * 32), 0, gray);
		}

		setFrame(framePage, SCREEN_WIDTH, PSMCT32, 0);
		setScissor(0, 0, SCREEN_WIDTH - 1, SCREEN_HEIGHT - 1);
		for(int i = 0; i < 10; i++)
		{
			int x = (i / 2) * 64;
			int y = top + ((i & 1) * 32);
			copyTile(0, x, y, SCREEN_WIDTH - 1 - x, y, 1, gray);
			//Blend with something that's close
			copyTile(PRIM_ABE, x, y, SCREEN_WIDTH - 1 - x, y + 1, 1, color(128, 128, 128, 0x40));
		}

		reg(TEX0_1, strip);
		for(int i = 0; i < 10; i++)
		{
			int x = (SCREEN_WIDTH / 2) + ((i / 2) * 64);
			copyTile(0, x, top + ((i & 1) * 32), SCREEN_WIDTH - 1 - x, (i & 1) * 32, 1, gray);
		}
	}

	//Everything that's read here depends on what has just been drawn
	reg(TEX0_1, screen);
	for(int i = 0; i < 24; i++)
	{
		copyTile(PRIM_ABE, 200 + (i * 8), 180 + (i * 4), 190 + (i * 8), 175 + (i * 4), 0, color(160, 120, 128, 0x60));
		setScissor(0, 0, SCREEN_WIDTH - 1 - i, SCREEN_HEIGHT - 1);
	}
	for(int i = 0; i < 12; i++)
	{
		//Drawn by triangles that are only partly visible, gets read through the edges of the screen after that
		setScissor(40, 60, 140 + (i * 4), 160);
		reg(PRIM, PRIM_TRIANGLESTRIP | PRIM_FST | PRIM_TME | PRIM_ABE);
		reg(RGBAQ, color(128, 140, 160, 0x50));
		for(int j = 0; j < 4; j++)
		{
			reg(UV, texel(20 + (i * 3) + ((j & 1) * 90), 50 + (i * 2) + ((j >> 1) * 70)));
			reg(XYZ2, position(30 + (i * 5) + ((j & 1) * 80), 55 + (i * 3) + ((j >> 1) * 90), 1));
		}
		setScissor(0, 0, SCREEN_WIDTH - 1, SCREEN_HEIGHT - 1);
		sprite(PRIM_TME, 560, 100 + (i * 8), 660, 160 + (i * 8), 600, 90 + (i * 8), 700, 150 + (i * 8), 1, color(120, 128, 128, 0x80));
	}
	reg(ZBUF_1, PAGE_Z);
	send();
}

static void drawFrame(u32 framePage)
{
	g_random = 0x1234;

	reg(PRMODECONT, 1);
	reg(COLCLAMP, 1);
	reg(XYOFFSET_1, (1024 * 16) | ((1024ULL * 16) << 32));
	reg(TEXA, 0x80ULL << 32);
	reg(FOGCOL, 0x406080);
	reg(TEX0_1, tex0(TEXTURE_CT32(0), 64, PSMCT32, 6, 6, 0, 0));
	reg(TEX1_1, 0);
	reg(CLAMP_1, 0);
	reg(ALPHA_1, 0x44);
	reg(ZBUF_1, PAGE_Z);
	setFrame(framePage, SCREEN_WIDTH, PSMCT32, 0);
	setScissor(0, 0, SCREEN_WIDTH - 1, SCREEN_HEIGHT - 1);

	//Clear color and depth
	reg(TEST_1, TEST_Z_ALWAYS);
	sprite(0, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0, 0, 0, 0, 0, color(24, 32, 48, 0x80));

	//Draw in a separate buffer
	setFrame(PAGE_TARGET, 128, PSMCT32, 0);
	setScissor(0, 0, 127, 127);
	reg(ZBUF_1, PAGE_Z | (1ULL << 32));
	sprite(0, 0, 0, 128, 128, 0, 0, 0, 0, 0, color(0, 64, 96, 0x40));
	reg(PRIM, PRIM_TRIANGLE | PRIM_IIP);
	reg(RGBAQ, color(255, 0, 0, 0x80));
	reg(XYZ2, position(8, 120, 1));
	reg(RGBAQ, color(0, 255, 0, 0x20));
	reg(XYZ2, position(64, 8, 1));
	reg(RGBAQ, color(0, 0, 255, 0x60));
	reg(XYZ2, position(120, 120, 1));
	sprite(PRIM_TME | PRIM_ABE, 32, 60, 96, 124, 0, 0, 64, 64, 1, color(128, 128, 128, 0x60));

	setFrame(framePage, SCREEN_WIDTH, PSMCT32, 0);
	setScissor(0, 0, SCREEN_WIDTH - 1, SCREEN_HEIGHT - 1);
	reg(ZBUF_1, PAGE_Z);

	//Random states
	for(int layer = 0; layer < 3; layer++)
	{
		for(int cell = 0; cell < 48; cell++)
		{
			drawCell((cell % 8) * 64, (cell / 8) * 64, layer);
		}
		//Change some of the palettes and textures while they are being used
		upload(PALETTE_T8(layer), 64, PSMCT32, 0, 0, 16, 16, 32, generatePalette, layer + 4);
		upload(PALETTE_T4(layer), 64, PSMCT32, 0, 0, 8, 2, 32, generatePalette4, layer + 4);
		upload(TEXTURE_CT32(layer), 64, PSMCT32, 16, 16, 32, 32, 32, generateColors, layer + 5);
		send();
	}

	//Use what's been drawn in the separate buffer
	reg(TEST_1, TEST_Z_ALWAYS);
	reg(ALPHA_1, 0x44);
	reg(CLAMP_1, 0x05);
	reg(TEX1_1, 0x60);
	reg(TEX0_1, tex0(BLOCK(PAGE_TARGET), 128, PSMCT32, 7, 7, 1, 0));
	sprite(PRIM_TME, 516, 4, 636, 84, 0, 0, 128, 128, 1, color(128, 128, 128, 0x80));
	sprite(PRIM_TME | PRIM_ABE, 516, 90, 636, 170, 128, 0, 0, 128, 1, color(128, 128, 128, 0x80));

	//Mirror a part of the screen
	reg(TEX0_1, tex0(BLOCK(framePage), SCREEN_WIDTH, PSMCT32, 10, 9, 1, 0));
	sprite(PRIM_TME, 516, 176, 636, 256, 120, 0, 0, 80, 1, color(128, 128, 128, 0x80));

	//Only write in some of the color components
	setFrame(framePage, SCREEN_WIDTH, PSMCT32, 0x00FF00FF);
	sprite(0, 516, 262, 576, 300, 0, 0, 0, 0, 1, color(255, 255, 255, 0x80));
	setFrame(framePage, SCREEN_WIDTH, PSMCT32, 0xFF00FF00);
	sprite(0, 556, 270, 636, 310, 0, 0, 0, 0, 1, color(255, 255, 255, 0x80));
	setFrame(framePage, SCREEN_WIDTH, PSMCT32, 0);

	//Clear a part of the depth buffer by drawing in it
	setFrame(PAGE_Z, SCREEN_WIDTH, PSMCT32, 0);
	reg(ZBUF_1, PAGE_Z | (1ULL << 32));
	reg(PRIM, PRIM_SPRITE);
	reg(RGBAQ, color(0, 0, 0, 0));
	reg(XYZ2, position(0, 0, 0));
	reg(XYZ2, position(SCREEN_WIDTH, SCREEN_HEIGHT, 0));
	setFrame(framePage, SCREEN_WIDTH, PSMCT32, 0);
	reg(ZBUF_1, PAGE_Z);
	reg(TEST_1, TEST_Z_GEQUAL);
	sprite(0, 520, 320, 600, 380, 0, 0, 0, 0, 0x2000, color(200, 100, 50, 0x80));
	sprite(0, 540, 330, 630, 400, 0, 0, 0, 0, 0x1000, color(50, 200, 100, 0x80));

	//Write directly on the screen, then draw over that
	upload(BLOCK(framePage), SCREEN_WIDTH, PSMCT32, 16, 388, 256, 56, 32, generateColors, 2);
	reg(TEX0_1, tex0(TEXTURE_T8(1), 128, PSMT8, 6, 6, 0, PALETTE_T8(3)));
	reg(TEST_1, TEST_Z_ALWAYS);
	sprite(PRIM_TME | PRIM_ABE, 48, 392, 112, 440, 0, 0, 64, 64, 1, color(128, 128, 128, 0x80));
	setScissor(140, 396, 200, 430);
	sprite(PRIM_TME, 130, 392, 210, 440, 0, 0, 64, 64, 1, color(128, 128, 128, 0x80));
	setScissor(0, 0, SCREEN_WIDTH - 1, SCREEN_HEIGHT - 1);

	send();
	flipScreen(framePage);

	//Put back the original palettes and textures
	for(int i = 0; i < 3; i++)
	{
		upload(PALETTE_T8(i), 64, PSMCT32, 0, 0, 16, 16, 32, generatePalette, i);
		upload(PALETTE_T4(i), 64, PSMCT32, 0, 0, 8, 2, 32, generatePalette4, i);
		upload(TEXTURE_CT32(i), 64, PSMCT32, 0, 0, 64, 64, 32, generateColors, i);
	}
	send();
}

static void waitVsync()
{
	GS_CSR = 8;
	while((GS_CSR & 8) == 0)
		;
}

int main()
{
	GS_CSR = 0x200;
	SetGsCrt(1, 2, 0);
	D_CTRL = D_CTRL | 1;

	GS_BGCOLOR = 0;
	GS_DISPLAY2 = 636ULL | (50ULL << 12) | (3ULL << 23) | (2559ULL << 32) | (447ULL << 44);
	GS_PMODE = 0xFF66;

	g_ptr = g_packet;
	openTag();

	for(int i = 0; i < 4; i++)
	{
		upload(TEXTURE_T8(i), 128, PSMT8, 0, 0, 64, 64, 8, generateIndices, i);
		upload(TEXTURE_T4(i), 128, PSMT4, 0, 0, 64, 64, 4, generateIndices4, i);
		upload(TEXTURE_CT32(i), 64, PSMCT32, 0, 0, 64, 64, 32, generateColors, i);
		upload(TEXTURE_CT16(i), 64, PSMCT16, 0, 0, 64, 64, 16, generateColors16, i);
		upload(PALETTE_T8(i), 64, PSMCT32, 0, 0, 16, 16, 32, generatePalette, i);
		upload(PALETTE_T4(i), 64, PSMCT32, 0, 0, 8, 2, 32, generatePalette4, i);
		send();
	}

	u32 drawPage = 0;
	while(1)
	{
		drawFrame(drawPage);
		waitVsync();
		GS_DISPFB2 = (u64)drawPage | ((u64)(SCREEN_WIDTH / 64) << 9);
		drawPage = SCREEN_PAGES - drawPage;
	}
	return 0;
}
