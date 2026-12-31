// GLCOMPAT.C
// This file is part of Cro-Mag Rally. https://github.com/jorio/cromagrally
//
// Runs the game's fixed-function OpenGL 1.x calls on OpenGL ES 2 / WebGL 1.
//
// - All state is kept on our side. Nothing is ever read back from the driver, because
//   that stalls WebGL. State only reaches the driver when it's needed for drawing.
// - Shaders are generated for the few combinations of features that the game uses.
// - Not supported since the game doesn't need it: fog, specular light, point lights,
//   texture matrices, multitexturing, mipmaps, and wireframe mode.

#if USE_GLES2_SHIM

#define GLCOMPAT_IMPLEMENTATION 1
#define GL_GLEXT_PROTOTYPES 1

#include "game.h"
#include "glcompat.h"

#define MAX_LIGHTS				4
#define MAX_MATRIX_STACK		32
#define NUM_STREAM_BUFFERS		64		// cycle through buffers so we don't wait for the GPU to finish with them
#define MAX_IMMEDIATE_VERTICES	4096

enum { ATTRIB_POSITION, ATTRIB_NORMAL, ATTRIB_UV, ATTRIB_COLOR, NUM_ATTRIBS };

enum	// virtual & actual capabilities
{
	CAP_BLEND			= 1 << 0,
	CAP_CULL_FACE		= 1 << 1,
	CAP_DEPTH_TEST		= 1 << 2,
	CAPS_ACTUAL			= CAP_BLEND | CAP_CULL_FACE | CAP_DEPTH_TEST,
	CAP_ALPHA_TEST		= 1 << 3,
	CAP_LIGHTING		= 1 << 4,
	CAP_TEXTURE_2D		= 1 << 5,
	CAP_NORMALIZE		= 1 << 6,
	CAP_FOG				= 1 << 7,
	CAP_LIGHT0			= 1 << 8,		// followed by other lights
};

		/* SHADER VARIANTS */

enum
{
	VARIANT_TEXTURE		= 1 << 0,
	VARIANT_NORMALIZE	= 1 << 1,
	VARIANT_ALPHA_NOT0	= 1 << 2,
	VARIANT_ALPHA_IS1	= 1 << 3,
	VARIANT_LIT			= 1 << 4,
	VARIANT_LIGHTS_SHIFT = 5,			// number of lights (0..4)
	NUM_VARIANTS		= (MAX_LIGHTS + 1) << VARIANT_LIGHTS_SHIFT,
};

typedef struct
{
	GLuint		program;
	GLint		uMVP;
	GLint		uNormalMatrix;
	GLint		uAmbient;
	GLint		uLightDir;
	GLint		uLightColor;
	uint32_t	matrixSerial;			// serial number of the matrices in the uniforms
	uint32_t	lightSerial;
} Program;

typedef struct
{
	bool		hasAlpha;
	bool		isPowerOf2;
	GLint		wrap[2];				// what the driver has (S, T)
	GLint		filter[2];				// what the driver has (min, mag)
} Texture;

typedef struct
{
	float		x, y, z;
	float		u, v;
	uint8_t		color[4];
} ImmediateVertex;

typedef struct
{
	float		value[16];
} Matrix;

typedef struct
{
	Matrix		stack[MAX_MATRIX_STACK];
	int			top;
} MatrixStack;


/*********************/
/*    VARIABLES      */
/*********************/

static Program		gPrograms[NUM_VARIANTS];
static Program*		gCurrentProgram;

static uint32_t		gCaps;
static uint32_t		gCapsInDriver;
static GLenum		gAlphaFunc = GL_ALWAYS;
static GLenum		gBlendFunc[2] = { GL_ONE, GL_ZERO };
static GLenum		gBlendFuncInDriver[2] = { GL_ONE, GL_ZERO };
static bool			gDepthMask = true;
static bool			gDepthMaskInDriver = true;

static MatrixStack	gModelView;
static MatrixStack	gProjection;
static MatrixStack*	gCurrentStack = &gModelView;
static uint32_t		gMatrixSerial = 1;

static float		gAmbientLight[3] = { .2f, .2f, .2f };
static float		gLightDir[MAX_LIGHTS][3];
static float		gLightColor[MAX_LIGHTS][3];
static uint32_t		gLightSerial = 1;

static Texture*		gTextures;
static GLuint		gTextureCapacity;
static GLuint		gBoundTexture;

static float		gCurrentColor[4] = { 1, 1, 1, 1 };
static float		gCurrentUV[2];

static uint32_t		gClientStates;				// bit n: array n is enabled
static const void*	gClientArrays[NUM_ATTRIBS];
static GLenum		gClientColorType;
static uint32_t		gAttribsInDriver;			// for vertex array object 0
static float		gColorInDriver[4] = { 0, 0, 0, 1 };

static PFNGLGENVERTEXARRAYSPROC		gGenVertexArrays;		// NULL if not supported
static PFNGLBINDVERTEXARRAYPROC		gBindVertexArray;
static PFNGLDELETEVERTEXARRAYSPROC	gDeleteVertexArrays;
static GLuint						gVertexArrayInDriver;

static GLuint		gStreamVertexBuffers[NUM_STREAM_BUFFERS];
static GLuint		gStreamIndexBuffers[NUM_STREAM_BUFFERS];
static int			gNextStreamBuffer;

static uint8_t*		gScratch;
static size_t		gScratchSize;
static uint16_t*	gIndexScratch;
static int			gIndexScratchSize;

static GLenum			gImmediateMode;
static int				gNumImmediateVertices;
static ImmediateVertex	gImmediateVertices[MAX_IMMEDIATE_VERTICES];
static GLuint			gQuadIndexBuffer;


#pragma mark - Boot

		/* SHADERS TO COMPILE AT STARTUP */
		//
		// These cover nearly all of the game (most scenes have 1 light).
		// Any others are compiled when they're needed for the first time.
		//

#define LIT1 (VARIANT_LIT | (1 << VARIANT_LIGHTS_SHIFT))

static const uint8_t kCommonVariants[] =
{
	0,
	VARIANT_TEXTURE,
	VARIANT_ALPHA_NOT0,
	VARIANT_TEXTURE | VARIANT_ALPHA_NOT0,
	VARIANT_TEXTURE | VARIANT_ALPHA_IS1,
	LIT1 | VARIANT_TEXTURE,
	LIT1 | VARIANT_TEXTURE | VARIANT_ALPHA_NOT0,
	LIT1 | VARIANT_TEXTURE | VARIANT_ALPHA_IS1,
	LIT1 | VARIANT_TEXTURE | VARIANT_NORMALIZE,
	LIT1 | VARIANT_TEXTURE | VARIANT_NORMALIZE | VARIANT_ALPHA_NOT0,
	LIT1 | VARIANT_TEXTURE | VARIANT_NORMALIZE | VARIANT_ALPHA_IS1,
};

static Program* GetProgram(int variant);

/********************** BOOT ************************/

void GLC_Boot(void)
{
	Matrix identity = { {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1} };
	gModelView.stack[0] = identity;
	gProjection.stack[0] = identity;

	glGenBuffers(NUM_STREAM_BUFFERS, gStreamVertexBuffers);
	glGenBuffers(NUM_STREAM_BUFFERS, gStreamIndexBuffers);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

			/* PREPARE INDICES TO DRAW QUADS AS TRIANGLES */

	static uint16_t quadIndices[MAX_IMMEDIATE_VERTICES / 4 * 6];
	uint16_t* out = quadIndices;
	for (int v = 0; v < MAX_IMMEDIATE_VERTICES; v += 4)
	{
		*out++ = v + 0;		*out++ = v + 1;		*out++ = v + 2;
		*out++ = v + 0;		*out++ = v + 2;		*out++ = v + 3;
	}

	glGenBuffers(1, &gQuadIndexBuffer);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gQuadIndexBuffer);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(quadIndices), quadIndices, GL_STATIC_DRAW);

			/* VERTEX ARRAY OBJECTS SAVE LOTS OF CALLS (WHICH ARE EXPENSIVE IN WEB BROWSERS) */

	if (SDL_GL_ExtensionSupported("GL_OES_vertex_array_object"))
	{
		gGenVertexArrays	= (PFNGLGENVERTEXARRAYSPROC) SDL_GL_GetProcAddress("glGenVertexArraysOES");
		gBindVertexArray	= (PFNGLBINDVERTEXARRAYPROC) SDL_GL_GetProcAddress("glBindVertexArrayOES");
		gDeleteVertexArrays	= (PFNGLDELETEVERTEXARRAYSPROC) SDL_GL_GetProcAddress("glDeleteVertexArraysOES");
		if (!gBindVertexArray || !gDeleteVertexArrays)
			gGenVertexArrays = NULL;
	}

			/* COMPILE SHADERS NOW, SO THERE'S NO HICCUP WHEN THEY'RE NEEDED */

	for (size_t i = 0; i < sizeof(kCommonVariants); i++)
		GetProgram(kCommonVariants[i]);
}


#pragma mark - Shaders

/********************** COMPILE SHADER ************************/

static GLuint CompileShader(GLenum type, const char* defines, const char* body)
{
	const char* sources[2] = { defines, body };
	GLuint shader = glCreateShader(type);
	glShaderSource(shader, 2, sources, NULL);
	glCompileShader(shader);

	GLint ok = 0;
	glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
	if (!ok)
	{
		char log[512] = "";
		glGetShaderInfoLog(shader, sizeof(log), NULL, log);
		DoFatalAlert("Couldn't compile shader: %s", log);
	}
	return shader;
}

/********************** GET PROGRAM ************************/

static Program* GetProgram(int variant)
{
	static const char* kVertexShader =
		"attribute vec3 aPosition;\n"
		"attribute vec4 aColor;\n"
		"uniform mat4 uMVP;\n"
		"varying vec4 vColor;\n"
		"#if TEXTURE\n"
		"attribute vec2 aUV;\n"
		"varying vec2 vUV;\n"
		"#endif\n"
		"#if LIT\n"
		"attribute vec3 aNormal;\n"
		"uniform mat3 uNormalMatrix;\n"
		"uniform vec3 uAmbient;\n"
		"#if NUM_LIGHTS\n"
		"uniform vec3 uLightDir[NUM_LIGHTS];\n"
		"uniform vec3 uLightColor[NUM_LIGHTS];\n"
		"#endif\n"
		"#endif\n"
		"void main()\n"
		"{\n"
		"	gl_Position = uMVP * vec4(aPosition, 1.0);\n"
		"#if LIT\n"
		"	vec3 light = uAmbient;\n"
		"#if NUM_LIGHTS\n"
		"	vec3 n = uNormalMatrix * aNormal;\n"
		"#if NORMALIZE\n"
		"	n = normalize(n);\n"
		"#endif\n"
		"	light += max(dot(n, uLightDir[0]), 0.0) * uLightColor[0];\n"
		"#if NUM_LIGHTS > 1\n"
		"	light += max(dot(n, uLightDir[1]), 0.0) * uLightColor[1];\n"
		"#endif\n"
		"#if NUM_LIGHTS > 2\n"
		"	light += max(dot(n, uLightDir[2]), 0.0) * uLightColor[2];\n"
		"#endif\n"
		"#if NUM_LIGHTS > 3\n"
		"	light += max(dot(n, uLightDir[3]), 0.0) * uLightColor[3];\n"
		"#endif\n"
		"#endif\n"
		"	vColor = clamp(vec4(light * aColor.rgb, aColor.a), 0.0, 1.0);\n"
		"#else\n"
		"	vColor = aColor;\n"
		"#endif\n"
		"#if TEXTURE\n"
		"	vUV = aUV;\n"
		"#endif\n"
		"}\n";

	static const char* kFragmentShader =
		"#ifdef GL_FRAGMENT_PRECISION_HIGH\n"		// scrolling & tiled textures need precise UVs
		"precision highp float;\n"
		"#else\n"
		"precision mediump float;\n"
		"#endif\n"
		"varying vec4 vColor;\n"
		"#if TEXTURE\n"
		"varying vec2 vUV;\n"
		"uniform sampler2D uTexture;\n"
		"#endif\n"
		"void main()\n"
		"{\n"
		"	vec4 color = vColor;\n"
		"#if TEXTURE\n"
		"	color *= texture2D(uTexture, vUV);\n"
		"#endif\n"
		"#if ALPHA_NOT0\n"
		"	if (color.a <= 0.0) discard;\n"
		"#endif\n"
		"#if ALPHA_IS1\n"
		"	if (color.a < 0.998) discard;\n"
		"#endif\n"
		"	gl_FragColor = color;\n"
		"}\n";

	Program* p = &gPrograms[variant];
	if (p->program)
		return p;

	char defines[256];
	SDL_snprintf(defines, sizeof(defines),
		"#define TEXTURE %d\n#define NORMALIZE %d\n#define ALPHA_NOT0 %d\n#define ALPHA_IS1 %d\n#define LIT %d\n#define NUM_LIGHTS %d\n",
		!!(variant & VARIANT_TEXTURE),
		!!(variant & VARIANT_NORMALIZE),
		!!(variant & VARIANT_ALPHA_NOT0),
		!!(variant & VARIANT_ALPHA_IS1),
		!!(variant & VARIANT_LIT),
		variant >> VARIANT_LIGHTS_SHIFT);

	GLuint vs = CompileShader(GL_VERTEX_SHADER, defines, kVertexShader);
	GLuint fs = CompileShader(GL_FRAGMENT_SHADER, defines, kFragmentShader);

	p->program = glCreateProgram();
	glAttachShader(p->program, vs);
	glAttachShader(p->program, fs);
	glBindAttribLocation(p->program, ATTRIB_POSITION, "aPosition");
	glBindAttribLocation(p->program, ATTRIB_NORMAL, "aNormal");
	glBindAttribLocation(p->program, ATTRIB_UV, "aUV");
	glBindAttribLocation(p->program, ATTRIB_COLOR, "aColor");
	glLinkProgram(p->program);
	glDeleteShader(vs);
	glDeleteShader(fs);

	GLint ok = 0;
	glGetProgramiv(p->program, GL_LINK_STATUS, &ok);
	if (!ok)
		DoFatalAlert("Couldn't link shader program");

	p->uMVP				= glGetUniformLocation(p->program, "uMVP");
	p->uNormalMatrix	= glGetUniformLocation(p->program, "uNormalMatrix");
	p->uAmbient			= glGetUniformLocation(p->program, "uAmbient");
	p->uLightDir		= glGetUniformLocation(p->program, "uLightDir");
	p->uLightColor		= glGetUniformLocation(p->program, "uLightColor");
	return p;
}


#pragma mark - State

/********************** STATE ************************/

static uint32_t GetCapBit(GLenum cap)
{
	switch (cap)
	{
		case GL_BLEND:			return CAP_BLEND;
		case GL_CULL_FACE:		return CAP_CULL_FACE;
		case GL_DEPTH_TEST:		return CAP_DEPTH_TEST;
		case GL_ALPHA_TEST:		return CAP_ALPHA_TEST;
		case GL_LIGHTING:		return CAP_LIGHTING;
		case GL_TEXTURE_2D:		return CAP_TEXTURE_2D;
		case GL_NORMALIZE:		return CAP_NORMALIZE;
		case GL_FOG:			return CAP_FOG;
		case GL_LIGHT0:
		case GL_LIGHT0 + 1:
		case GL_LIGHT0 + 2:
		case GL_LIGHT0 + 3:		return CAP_LIGHT0 << (cap - GL_LIGHT0);
		default:				return 0;		// e.g. GL_COLOR_MATERIAL is implied
	}
}

void GLC_Enable(GLenum cap)
{
	gCaps |= GetCapBit(cap);
}

void GLC_Disable(GLenum cap)
{
	gCaps &= ~GetCapBit(cap);
}

GLboolean GLC_IsEnabled(GLenum cap)
{
	return 0 != (gCaps & GetCapBit(cap));
}

void GLC_GetFloatv(GLenum pname, GLfloat* params)
{
	if (pname == GL_CURRENT_COLOR)
		SDL_memcpy(params, gCurrentColor, sizeof(gCurrentColor));
	else
		glGetFloatv(pname, params);
}

void GLC_GetIntegerv(GLenum pname, GLint* params)
{
	switch (pname)
	{
		case GL_BLEND_SRC:		*params = gBlendFunc[0]; break;
		case GL_BLEND_DST:		*params = gBlendFunc[1]; break;
		default:				glGetIntegerv(pname, params); break;
	}
}

void GLC_GetBooleanv(GLenum pname, GLboolean* params)
{
	if (pname == GL_DEPTH_WRITEMASK)
		*params = gDepthMask;
	else
		glGetBooleanv(pname, params);
}

void GLC_BlendFunc(GLenum src, GLenum dst)
{
	gBlendFunc[0] = src;
	gBlendFunc[1] = dst;
}

void GLC_AlphaFunc(GLenum func, GLclampf ref)
{
	GAME_ASSERT((func == GL_NOTEQUAL && ref == 0) || (func == GL_EQUAL && ref == 1));
	gAlphaFunc = func;
}

void GLC_DepthMask(GLboolean flag)
{
	gDepthMask = flag;
}

static void FlushDepthMask(void)
{
	if (gDepthMask != gDepthMaskInDriver)
	{
		gDepthMaskInDriver = gDepthMask;
		glDepthMask(gDepthMask);
	}
}

void GLC_Clear(GLbitfield mask)
{
	FlushDepthMask();
	glClear(mask);
}

static void FlushCap(uint32_t bit, GLenum cap)
{
	if ((gCaps ^ gCapsInDriver) & bit)
	{
		if (gCaps & bit)
			glEnable(cap);
		else
			glDisable(cap);
	}
}


#pragma mark - Matrices

/********************** MATRICES ************************/

static void Multiply(Matrix* out, const Matrix* a, const Matrix* b)		// out = a * b (column-major). out may alias a or b.
{
	Matrix r;
	for (int col = 0; col < 4; col++)
	{
		const float* bc = &b->value[col * 4];
		for (int row = 0; row < 4; row++)
		{
			r.value[col * 4 + row]
				= a->value[row     ] * bc[0]
				+ a->value[row +  4] * bc[1]
				+ a->value[row +  8] * bc[2]
				+ a->value[row + 12] * bc[3];
		}
	}
	*out = r;
}

void GLC_MatrixMode(GLenum mode)
{
	gCurrentStack = mode == GL_PROJECTION ? &gProjection : &gModelView;
}

void GLC_LoadMatrixf(const GLfloat* m)
{
	SDL_memcpy(&gCurrentStack->stack[gCurrentStack->top], m, sizeof(Matrix));
	gMatrixSerial++;
}

void GLC_LoadIdentity(void)
{
	static const float identity[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
	GLC_LoadMatrixf(identity);
}

void GLC_MultMatrixf(const GLfloat* m)
{
	Matrix* top = &gCurrentStack->stack[gCurrentStack->top];
	Multiply(top, top, (const Matrix*) m);
	gMatrixSerial++;
}

void GLC_PushMatrix(void)
{
	GAME_ASSERT(gCurrentStack->top < MAX_MATRIX_STACK - 1);
	gCurrentStack->stack[gCurrentStack->top + 1] = gCurrentStack->stack[gCurrentStack->top];
	gCurrentStack->top++;
}

void GLC_PopMatrix(void)
{
	GAME_ASSERT(gCurrentStack->top > 0);
	gCurrentStack->top--;
	gMatrixSerial++;
}

void GLC_Ortho(double l, double r, double b, double t, double n, double f)
{
	float m[16] =
	{
		2 / (r - l), 0, 0, 0,
		0, 2 / (t - b), 0, 0,
		0, 0, -2 / (f - n), 0,
		-(r + l) / (r - l), -(t + b) / (t - b), -(f + n) / (f - n), 1
	};
	GLC_MultMatrixf(m);
}

void GLC_Translatef(GLfloat x, GLfloat y, GLfloat z)
{
	float m[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, x,y,z,1 };
	GLC_MultMatrixf(m);
}

void GLC_Scalef(GLfloat x, GLfloat y, GLfloat z)
{
	float m[16] = { x,0,0,0, 0,y,0,0, 0,0,z,0, 0,0,0,1 };
	GLC_MultMatrixf(m);
}

void GLC_Rotatef(GLfloat angle, GLfloat x, GLfloat y, GLfloat z)
{
	float length = SDL_sqrtf(x*x + y*y + z*z);
	if (length == 0)
		return;
	x /= length;
	y /= length;
	z /= length;

	float s = SDL_sinf(angle * (SDL_PI_F / 180.0f));
	float c = SDL_cosf(angle * (SDL_PI_F / 180.0f));
	float k = 1 - c;
	float m[16] =
	{
		x*x*k + c,		y*x*k + z*s,	x*z*k - y*s,	0,
		x*y*k - z*s,	y*y*k + c,		y*z*k + x*s,	0,
		x*z*k + y*s,	y*z*k - x*s,	z*z*k + c,		0,
		0,				0,				0,				1
	};
	GLC_MultMatrixf(m);
}


#pragma mark - Lights

/********************** LIGHTS ************************/

void GLC_LightModelfv(GLenum pname, const GLfloat* params)
{
	if (pname == GL_LIGHT_MODEL_AMBIENT)
	{
		SDL_memcpy(gAmbientLight, params, sizeof(gAmbientLight));
		gLightSerial++;
	}
}

void GLC_Lightfv(GLenum light, GLenum pname, const GLfloat* params)
{
	int i = light - GL_LIGHT0;
	GAME_ASSERT(i >= 0 && i < MAX_LIGHTS);

	if (pname == GL_POSITION)
	{
		GAME_ASSERT(params[3] == 0);		// only directional lights are supported

			// GL transforms lights with the matrix that is current when they are set

		const float* m = gModelView.stack[gModelView.top].value;
		float x = m[0] * params[0] + m[4] * params[1] + m[ 8] * params[2];
		float y = m[1] * params[0] + m[5] * params[1] + m[ 9] * params[2];
		float z = m[2] * params[0] + m[6] * params[1] + m[10] * params[2];
		float length = SDL_sqrtf(x*x + y*y + z*z);
		float scale = length > 0 ? 1.0f / length : 0;

		gLightDir[i][0] = x * scale;
		gLightDir[i][1] = y * scale;
		gLightDir[i][2] = z * scale;
		gLightSerial++;
	}
	else if (pname == GL_DIFFUSE)
	{
		SDL_memcpy(gLightColor[i], params, sizeof(gLightColor[i]));
		gLightSerial++;
	}
}


#pragma mark - Textures

/********************** TEXTURES ************************/

static Texture* GetTexture(GLuint name)
{
	if (name >= gTextureCapacity)
	{
		GLuint newCapacity = SDL_max(name + 1, gTextureCapacity * 2 + 256);
		gTextures = (Texture*) SDL_realloc(gTextures, newCapacity * sizeof(Texture));
		GAME_ASSERT(gTextures);
		SDL_memset(gTextures + gTextureCapacity, 0, (newCapacity - gTextureCapacity) * sizeof(Texture));
		gTextureCapacity = newCapacity;
	}
	return &gTextures[name];
}

void GLC_BindTexture(GLenum target, GLuint name)
{
	(void) target;
	if (name != gBoundTexture)
	{
		gBoundTexture = name;
		glBindTexture(GL_TEXTURE_2D, name);
	}
}

void GLC_DeleteTextures(GLsizei n, const GLuint* names)
{
	for (int i = 0; i < n; i++)
	{
		if (names[i] == gBoundTexture)
			gBoundTexture = 0;
		SDL_memset(GetTexture(names[i]), 0, sizeof(Texture));
	}
	glDeleteTextures(n, names);
}

void GLC_TexParameteri(GLenum target, GLenum pname, GLint param)
{
	(void) target;
	Texture* t = GetTexture(gBoundTexture);
	GLint* have;

	switch (pname)
	{
		case GL_TEXTURE_WRAP_S:
		case GL_TEXTURE_WRAP_T:
			have = &t->wrap[pname == GL_TEXTURE_WRAP_T];
			if (!t->isPowerOf2)					// GLES2 can only repeat textures whose sides are powers of 2
				param = GL_CLAMP_TO_EDGE;
			break;

		case GL_TEXTURE_MIN_FILTER:
			have = &t->filter[0];
			break;

		case GL_TEXTURE_MAG_FILTER:
			have = &t->filter[1];
			break;

		default:
			return;
	}

	if (*have != param)
	{
		*have = param;
		glTexParameteri(GL_TEXTURE_2D, pname, param);
	}
}

void GLC_TexImage2D(GLenum target, GLint level, GLint internalFormat, GLsizei w, GLsizei h, GLint border, GLenum format, GLenum type, const void* pixels)
{
	const int numPixels = w * h;
	bool wantAlpha = internalFormat != GL_RGB && format != GL_RGB;
	void* converted = NULL;

	(void) target;
	(void) border;

	if (format == GL_BGRA && type == GL_UNSIGNED_SHORT_1_5_5_5_REV)
	{
		const uint16_t* in = (const uint16_t*) pixels;
		uint16_t* out = (uint16_t*) SDL_malloc(numPixels * 2);
		GAME_ASSERT(out);
		converted = out;

		if (wantAlpha)		// ARGB1555 to RGBA5551
		{
			for (int i = 0; i < numPixels; i++)
				out[i] = (in[i] << 1) | (in[i] >> 15);
			format = GL_RGBA;
			type = GL_UNSIGNED_SHORT_5_5_5_1;
		}
		else				// XRGB1555 to RGB565
		{
			for (int i = 0; i < numPixels; i++)
				out[i] = ((in[i] & 0x7FE0) << 1) | ((in[i] & 0x0200) >> 4) | (in[i] & 0x001F);
			format = GL_RGB;
			type = GL_UNSIGNED_SHORT_5_6_5;
		}
	}
	else if (type == GL_UNSIGNED_BYTE && (format == GL_BGRA || (format == GL_RGBA && !wantAlpha)))
	{
		const uint8_t* in = (const uint8_t*) pixels;
		uint8_t* out = (uint8_t*) SDL_malloc(numPixels * 4);
		GAME_ASSERT(out);
		converted = out;

		const int r = format == GL_BGRA ? 2 : 0;
		for (int i = 0; i < numPixels * 4; i += 4)
		{
			out[i + 0] = in[i + r];
			out[i + 1] = in[i + 1];
			out[i + 2] = in[i + 2 - r];
			out[i + 3] = wantAlpha ? in[i + 3] : 255;
		}
		format = GL_RGBA;
	}
	else
	{
		GAME_ASSERT_MESSAGE(type == GL_UNSIGNED_BYTE && (format == GL_RGB || format == GL_RGBA), "unsupported texture format");
	}

			// In GLES2, the internal format must be the same as the source format

	glTexImage2D(GL_TEXTURE_2D, level, format, w, h, 0, format, type, converted ? converted : pixels);
	SDL_free(converted);

	Texture* t = GetTexture(gBoundTexture);
	t->hasAlpha = wantAlpha;
	t->isPowerOf2 = 0 == (w & (w - 1)) && 0 == (h & (h - 1));

	if (!t->isPowerOf2)
	{
		GLC_TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		GLC_TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}
}


#pragma mark - Drawing

/********************** PREPARE TO DRAW ************************/
//
// Sends all the current state to the driver.
//
// attribs: bit n is set if we have an array for vertex attribute n
//

static void PrepareToDraw(uint32_t attribs)
{
			/* ACTUAL STATE */

	if ((gCaps ^ gCapsInDriver) & CAPS_ACTUAL)
	{
		FlushCap(CAP_BLEND, GL_BLEND);
		FlushCap(CAP_CULL_FACE, GL_CULL_FACE);
		FlushCap(CAP_DEPTH_TEST, GL_DEPTH_TEST);
		gCapsInDriver = gCaps;
	}

	FlushDepthMask();

	if ((gCaps & CAP_BLEND)
		&& (gBlendFunc[0] != gBlendFuncInDriver[0] || gBlendFunc[1] != gBlendFuncInDriver[1]))
	{
		gBlendFuncInDriver[0] = gBlendFunc[0];
		gBlendFuncInDriver[1] = gBlendFunc[1];
		glBlendFunc(gBlendFunc[0], gBlendFunc[1]);
	}

			/* CHOOSE SHADER */

	int variant = 0;
	bool canBeTransparent = (attribs & (1 << ATTRIB_COLOR)) && (gCaps & CAP_BLEND);

	if ((gCaps & CAP_TEXTURE_2D) && gBoundTexture != 0)
	{
		variant |= VARIANT_TEXTURE;
		canBeTransparent |= gTextures[gBoundTexture].hasAlpha;
	}

	if (gCaps & CAP_ALPHA_TEST)
	{
		if (gAlphaFunc == GL_EQUAL)
			variant |= VARIANT_ALPHA_IS1;
		else if (canBeTransparent)	// "discard" is slow on many GPUs, so avoid it for opaque stuff
			variant |= VARIANT_ALPHA_NOT0;
	}

	if (gCaps & CAP_LIGHTING)
	{
		int numLights = 0;
		while (numLights < MAX_LIGHTS && (gCaps & (CAP_LIGHT0 << numLights)))	// the game always enables lights in order
			numLights++;

		variant |= VARIANT_LIT;
		variant |= numLights << VARIANT_LIGHTS_SHIFT;
		if (numLights > 0 && (gCaps & CAP_NORMALIZE))
			variant |= VARIANT_NORMALIZE;
	}

	Program* p = GetProgram(variant);
	if (p != gCurrentProgram)
	{
		gCurrentProgram = p;
		glUseProgram(p->program);
	}

			/* UPDATE UNIFORMS IF THEY HAVE CHANGED SINCE THIS PROGRAM LAST SAW THEM */

	if (p->matrixSerial != gMatrixSerial)
	{
		p->matrixSerial = gMatrixSerial;

		const Matrix* modelView = &gModelView.stack[gModelView.top];
		Matrix mvp;
		Multiply(&mvp, &gProjection.stack[gProjection.top], modelView);
		glUniformMatrix4fv(p->uMVP, 1, GL_FALSE, mvp.value);

		if (p->uNormalMatrix >= 0)			// inverse transpose of the modelview matrix
		{
			const float* m = modelView->value;
			float n[9] =
			{
				m[5]*m[10] - m[6]*m[9],		m[6]*m[8] - m[4]*m[10],		m[4]*m[9] - m[5]*m[8],
				m[2]*m[9] - m[1]*m[10],		m[0]*m[10] - m[2]*m[8],		m[1]*m[8] - m[0]*m[9],
				m[1]*m[6] - m[2]*m[5],		m[2]*m[4] - m[0]*m[6],		m[0]*m[5] - m[1]*m[4],
			};
			float det = m[0]*n[0] + m[1]*n[1] + m[2]*n[2];
			float scale = det != 0 ? 1.0f / det : 0;
			for (int i = 0; i < 9; i++)
				n[i] *= scale;
			glUniformMatrix3fv(p->uNormalMatrix, 1, GL_FALSE, n);
		}
	}

	if ((variant & VARIANT_LIT) && p->lightSerial != gLightSerial)
	{
		p->lightSerial = gLightSerial;
		glUniform3fv(p->uAmbient, 1, gAmbientLight);

		int numLights = variant >> VARIANT_LIGHTS_SHIFT;
		if (numLights > 0)
		{
			glUniform3fv(p->uLightDir, numLights, &gLightDir[0][0]);
			glUniform3fv(p->uLightColor, numLights, &gLightColor[0][0]);
		}
	}

			/* SET CONSTANTS FOR MISSING ARRAYS */

	if (!(attribs & (1 << ATTRIB_COLOR)) && 0 != SDL_memcmp(gColorInDriver, gCurrentColor, sizeof(gCurrentColor)))
	{
		SDL_memcpy(gColorInDriver, gCurrentColor, sizeof(gCurrentColor));
		glVertexAttrib4f(ATTRIB_COLOR, gCurrentColor[0], gCurrentColor[1], gCurrentColor[2], gCurrentColor[3]);
	}
	if ((variant & VARIANT_LIT) && !(attribs & (1 << ATTRIB_NORMAL)))
		glVertexAttrib3f(ATTRIB_NORMAL, 0, 0, 1);
	if ((variant & VARIANT_TEXTURE) && !(attribs & (1 << ATTRIB_UV)))
		glVertexAttrib2f(ATTRIB_UV, gCurrentUV[0], gCurrentUV[1]);
}

/********************** ENABLE ARRAYS ************************/

static void BindVertexArray(GLuint name)
{
	if (name != gVertexArrayInDriver)
	{
		gVertexArrayInDriver = name;
		gBindVertexArray(name);
	}
}

// Enables or disables arrays in the current vertex array object. Returns the new state.
static uint32_t FlushAttribs(uint32_t want, uint32_t have)
{
	for (int i = 0; i < NUM_ATTRIBS; i++)
	{
		uint32_t bit = 1u << i;
		if ((want ^ have) & bit)
		{
			if (want & bit)
				glEnableVertexAttribArray(i);
			else
				glDisableVertexAttribArray(i);
		}
	}
	return want;
}

static void PrepareToStream(uint32_t attribs)
{
	BindVertexArray(0);
	gAttribsInDriver = FlushAttribs(attribs, gAttribsInDriver);
}


/********************** IMMEDIATE MODE ************************/

static uint8_t FloatToByte(float f)
{
	return (uint8_t) (SDL_clamp(f, 0.0f, 1.0f) * 255.0f + 0.5f);
}

void GLC_Color4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a)
{
	gCurrentColor[0] = r;
	gCurrentColor[1] = g;
	gCurrentColor[2] = b;
	gCurrentColor[3] = a;
}

void GLC_TexCoord2f(GLfloat u, GLfloat v)
{
	gCurrentUV[0] = u;
	gCurrentUV[1] = v;
}

void GLC_Begin(GLenum mode)
{
	gImmediateMode = mode;
	gNumImmediateVertices = 0;
}

void GLC_Vertex3f(GLfloat x, GLfloat y, GLfloat z)
{
	if (gNumImmediateVertices == MAX_IMMEDIATE_VERTICES)		// this is a multiple of 4 and of 2
	{
		GLC_End();
		GLC_Begin(gImmediateMode);
	}

	ImmediateVertex* v = &gImmediateVertices[gNumImmediateVertices++];
	v->x = x;
	v->y = y;
	v->z = z;
	v->u = gCurrentUV[0];
	v->v = gCurrentUV[1];
	for (int i = 0; i < 4; i++)
		v->color[i] = FloatToByte(gCurrentColor[i]);
}

void GLC_End(void)
{
	if (gNumImmediateVertices == 0)
		return;

	const uint32_t attribs = (1 << ATTRIB_POSITION) | (1 << ATTRIB_UV) | (1 << ATTRIB_COLOR);
	PrepareToDraw(attribs);
	PrepareToStream(attribs);

	gNextStreamBuffer = (gNextStreamBuffer + 1) % NUM_STREAM_BUFFERS;
	glBindBuffer(GL_ARRAY_BUFFER, gStreamVertexBuffers[gNextStreamBuffer]);
	glBufferData(GL_ARRAY_BUFFER, gNumImmediateVertices * sizeof(ImmediateVertex), gImmediateVertices, GL_STREAM_DRAW);

	glVertexAttribPointer(ATTRIB_POSITION, 3, GL_FLOAT, GL_FALSE, sizeof(ImmediateVertex), (void*) offsetof(ImmediateVertex, x));
	glVertexAttribPointer(ATTRIB_UV, 2, GL_FLOAT, GL_FALSE, sizeof(ImmediateVertex), (void*) offsetof(ImmediateVertex, u));
	glVertexAttribPointer(ATTRIB_COLOR, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(ImmediateVertex), (void*) offsetof(ImmediateVertex, color));

	if (gImmediateMode == GL_QUADS)
	{
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gQuadIndexBuffer);
		glDrawElements(GL_TRIANGLES, gNumImmediateVertices / 4 * 6, GL_UNSIGNED_SHORT, NULL);
	}
	else
	{
		glDrawArrays(gImmediateMode, 0, gNumImmediateVertices);
	}
}


/********************** VERTEX ARRAYS ************************/

static int GetAttribFromClientState(GLenum array)
{
	switch (array)
	{
		case GL_VERTEX_ARRAY:			return ATTRIB_POSITION;
		case GL_NORMAL_ARRAY:			return ATTRIB_NORMAL;
		case GL_TEXTURE_COORD_ARRAY:	return ATTRIB_UV;
		case GL_COLOR_ARRAY:			return ATTRIB_COLOR;
		default:
			DoFatalAlert("Unsupported client state");
	}
}

void GLC_EnableClientState(GLenum array)
{
	gClientStates |= 1 << GetAttribFromClientState(array);
}

void GLC_DisableClientState(GLenum array)
{
	gClientStates &= ~(1 << GetAttribFromClientState(array));
}

void GLC_ArrayPointer(GLenum array, GLenum type, const void* pointer)
{
	gClientArrays[GetAttribFromClientState(array)] = pointer;
	if (array == GL_COLOR_ARRAY)
		gClientColorType = type;
}

/********************** UPLOAD MESH ************************/
//
// Copies the current vertex arrays and the indices to the given GPU buffers, and leaves these buffers bound.
//

static void UploadMesh(GLuint vertexBuffer, GLuint indexBuffer, GLenum usage, int numIndices, const GLuint* indices, GLintptr offsets[NUM_ATTRIBS])
{
	static const int kAttribSizes[NUM_ATTRIBS] = { 12, 12, 8, 4 };

			/* CONVERT INDICES TO 16 BITS */

	if (numIndices > gIndexScratchSize)
	{
		gIndexScratchSize = numIndices * 2;
		gIndexScratch = (uint16_t*) SDL_realloc(gIndexScratch, gIndexScratchSize * sizeof(uint16_t));
		GAME_ASSERT(gIndexScratch);
	}

	GLuint maxIndex = 0;
	for (int i = 0; i < numIndices; i++)
	{
		GLuint index = indices[i];
		if (index > maxIndex)
			maxIndex = index;
		gIndexScratch[i] = (uint16_t) index;
	}
	GAME_ASSERT_MESSAGE(maxIndex <= 0xFFFF, "mesh has too many vertices");

	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, numIndices * sizeof(uint16_t), gIndexScratch, usage);

			/* GATHER VERTEX ARRAYS */

	const int numVertices = maxIndex + 1;
	size_t size = 0;

	for (int i = 0; i < NUM_ATTRIBS; i++)
	{
		offsets[i] = size;
		if (gClientStates & (1 << i))
			size += numVertices * kAttribSizes[i];
	}

	if (size > gScratchSize)
	{
		gScratchSize = size * 2;
		gScratch = (uint8_t*) SDL_realloc(gScratch, gScratchSize);
		GAME_ASSERT(gScratch);
	}

	for (int i = 0; i < NUM_ATTRIBS; i++)
	{
		if (!(gClientStates & (1 << i)))
			continue;

		uint8_t* out = gScratch + offsets[i];

		if (i == ATTRIB_COLOR && gClientColorType == GL_FLOAT)
		{
			const float* in = (const float*) gClientArrays[i];
			for (int j = 0; j < numVertices * 4; j++)
				out[j] = FloatToByte(in[j]);
		}
		else
		{
			SDL_memcpy(out, gClientArrays[i], numVertices * kAttribSizes[i]);
		}
	}

	glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
	glBufferData(GL_ARRAY_BUFFER, size, gScratch, usage);
}

static void SetArrayOffsets(const GLintptr offsets[NUM_ATTRIBS])
{
	glVertexAttribPointer(ATTRIB_POSITION, 3, GL_FLOAT, GL_FALSE, 0, (void*) offsets[ATTRIB_POSITION]);
	if (gClientStates & (1 << ATTRIB_NORMAL))
		glVertexAttribPointer(ATTRIB_NORMAL, 3, GL_FLOAT, GL_FALSE, 0, (void*) offsets[ATTRIB_NORMAL]);
	if (gClientStates & (1 << ATTRIB_UV))
		glVertexAttribPointer(ATTRIB_UV, 2, GL_FLOAT, GL_FALSE, 0, (void*) offsets[ATTRIB_UV]);
	if (gClientStates & (1 << ATTRIB_COLOR))
		glVertexAttribPointer(ATTRIB_COLOR, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, (void*) offsets[ATTRIB_COLOR]);
}

void GLC_DrawElements(GLenum mode, GLsizei count, GLenum type, const void* indices)
{
	GAME_ASSERT(mode == GL_TRIANGLES && type == GL_UNSIGNED_INT);

	if (count <= 0)
		return;

	GLintptr offsets[NUM_ATTRIBS];

	PrepareToDraw(gClientStates);
	PrepareToStream(gClientStates);

	gNextStreamBuffer = (gNextStreamBuffer + 1) % NUM_STREAM_BUFFERS;
	UploadMesh(gStreamVertexBuffers[gNextStreamBuffer], gStreamIndexBuffers[gNextStreamBuffer], GL_STREAM_DRAW, count, (const GLuint*) indices, offsets);
	SetArrayOffsets(offsets);
	glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_SHORT, NULL);
}

/********************** STATIC MESHES ************************/

void GLC_DrawElementsCached(GLsizei count, const GLuint* indices, GLCMeshCache* cache)
{
	if (count <= 0)
		return;

	PrepareToDraw(gClientStates);

			/* SEE IF THE ARRAYS WE NEED ARE ON THE GPU ALREADY */

	bool valid = cache->vertexBuffer != 0 && cache->numIndices == count;
	for (int i = 0; valid && i < NUM_ATTRIBS; i++)
	{
		if ((gClientStates & (1 << i)) && cache->arrays[i] != gClientArrays[i])
			valid = false;
	}

			/* IF THEY'RE SET UP TOO, THERE'S NOTHING LEFT TO DO */

	if (gGenVertexArrays)
	{
		if (valid && cache->attribs == gClientStates)
		{
			BindVertexArray(cache->vertexArrayObject);
			glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_SHORT, NULL);
			return;
		}

		if (!cache->vertexArrayObject)
			gGenVertexArrays(1, &cache->vertexArrayObject);
		BindVertexArray(cache->vertexArrayObject);
		cache->attribs = FlushAttribs(gClientStates, cache->attribs);
	}
	else
	{
		PrepareToStream(gClientStates);
	}

	if (valid)
	{
		glBindBuffer(GL_ARRAY_BUFFER, cache->vertexBuffer);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, cache->indexBuffer);
	}
	else
	{
		if (!cache->vertexBuffer)
		{
			glGenBuffers(1, &cache->vertexBuffer);
			glGenBuffers(1, &cache->indexBuffer);
		}

		UploadMesh(cache->vertexBuffer, cache->indexBuffer, GL_STATIC_DRAW, count, indices, cache->offsets);
		cache->numIndices = count;
		for (int i = 0; i < NUM_ATTRIBS; i++)
			cache->arrays[i] = (gClientStates & (1 << i)) ? gClientArrays[i] : NULL;
	}

	SetArrayOffsets(cache->offsets);
	glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_SHORT, NULL);
}

void GLC_DisposeMeshCache(GLCMeshCache* cache)
{
	if (cache->vertexBuffer)
	{
		glDeleteBuffers(1, &cache->vertexBuffer);
		glDeleteBuffers(1, &cache->indexBuffer);
	}
	if (cache->vertexArrayObject)
	{
		if (gVertexArrayInDriver == cache->vertexArrayObject)
			gVertexArrayInDriver = 0;
		gDeleteVertexArrays(1, &cache->vertexArrayObject);
	}
	SDL_memset(cache, 0, sizeof(*cache));
}

#endif	// USE_GLES2_SHIM
