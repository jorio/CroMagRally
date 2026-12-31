//
// glcompat.h
//
// Runs the game's fixed-function OpenGL 1.x calls on OpenGL ES 2 / WebGL 1.
// Only covers what the game uses. See GLCompat.c.
//

#pragma once

#include <stdbool.h>
#include <SDL3/SDL_opengl.h>

#if USE_GLES2_SHIM

		/* FIXED-FUNCTION GL REPLACEMENTS */

void GLC_Boot(void);		// call after creating a GL context

void GLC_Enable(GLenum cap);
void GLC_Disable(GLenum cap);
GLboolean GLC_IsEnabled(GLenum cap);
void GLC_GetFloatv(GLenum pname, GLfloat* params);
void GLC_GetIntegerv(GLenum pname, GLint* params);
void GLC_GetBooleanv(GLenum pname, GLboolean* params);

void GLC_BlendFunc(GLenum src, GLenum dst);
void GLC_AlphaFunc(GLenum func, GLclampf ref);
void GLC_DepthMask(GLboolean flag);
void GLC_Clear(GLbitfield mask);

void GLC_MatrixMode(GLenum mode);
void GLC_LoadIdentity(void);
void GLC_LoadMatrixf(const GLfloat* m);
void GLC_MultMatrixf(const GLfloat* m);
void GLC_PushMatrix(void);
void GLC_PopMatrix(void);
void GLC_Ortho(double l, double r, double b, double t, double n, double f);
void GLC_Translatef(GLfloat x, GLfloat y, GLfloat z);
void GLC_Scalef(GLfloat x, GLfloat y, GLfloat z);
void GLC_Rotatef(GLfloat angle, GLfloat x, GLfloat y, GLfloat z);

void GLC_Lightfv(GLenum light, GLenum pname, const GLfloat* params);
void GLC_LightModelfv(GLenum pname, const GLfloat* params);

void GLC_BindTexture(GLenum target, GLuint name);
void GLC_DeleteTextures(GLsizei n, const GLuint* names);
void GLC_TexParameteri(GLenum target, GLenum pname, GLint param);
void GLC_TexImage2D(GLenum target, GLint level, GLint internalFormat, GLsizei w, GLsizei h, GLint border, GLenum format, GLenum type, const void* pixels);

void GLC_Begin(GLenum mode);
void GLC_End(void);
void GLC_Color4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a);
void GLC_TexCoord2f(GLfloat u, GLfloat v);
void GLC_Vertex3f(GLfloat x, GLfloat y, GLfloat z);

void GLC_EnableClientState(GLenum array);
void GLC_DisableClientState(GLenum array);
void GLC_ArrayPointer(GLenum array, GLenum type, const void* pointer);
void GLC_DrawElements(GLenum mode, GLsizei count, GLenum type, const void* indices);

#if !GLCOMPAT_IMPLEMENTATION
	#define glEnable					GLC_Enable
	#define glDisable					GLC_Disable
	#define glIsEnabled					GLC_IsEnabled
	#define glGetFloatv					GLC_GetFloatv
	#define glGetIntegerv				GLC_GetIntegerv
	#define glGetBooleanv				GLC_GetBooleanv
	#define glBlendFunc					GLC_BlendFunc
	#define glAlphaFunc					GLC_AlphaFunc
	#define glDepthMask					GLC_DepthMask
	#define glClear						GLC_Clear
	#define glMatrixMode				GLC_MatrixMode
	#define glLoadIdentity				GLC_LoadIdentity
	#define glLoadMatrixf				GLC_LoadMatrixf
	#define glMultMatrixf				GLC_MultMatrixf
	#define glPushMatrix				GLC_PushMatrix
	#define glPopMatrix					GLC_PopMatrix
	#define glOrtho						GLC_Ortho
	#define glTranslatef				GLC_Translatef
	#define glScalef					GLC_Scalef
	#define glRotatef					GLC_Rotatef
	#define glLightfv					GLC_Lightfv
	#define glLightModelfv				GLC_LightModelfv
	#define glBindTexture				GLC_BindTexture
	#define glDeleteTextures			GLC_DeleteTextures
	#define glTexParameteri				GLC_TexParameteri
	#define glTexImage2D				GLC_TexImage2D
	#define glBegin						GLC_Begin
	#define glEnd						GLC_End
	#define glColor4f					GLC_Color4f
	#define glColor3f(r,g,b)			GLC_Color4f(r,g,b,1.0f)
	#define glColor4fv(c)				GLC_Color4f((c)[0], (c)[1], (c)[2], (c)[3])
	#define glTexCoord2f				GLC_TexCoord2f
	#define glVertex3f					GLC_Vertex3f
	#define glVertex2f(x,y)				GLC_Vertex3f(x,y,0.0f)
	#define glEnableClientState			GLC_EnableClientState
	#define glDisableClientState		GLC_DisableClientState
	#define glVertexPointer(n,t,s,p)	GLC_ArrayPointer(GL_VERTEX_ARRAY, t, p)
	#define glNormalPointer(t,s,p)		GLC_ArrayPointer(GL_NORMAL_ARRAY, t, p)
	#define glTexCoordPointer(n,t,s,p)	GLC_ArrayPointer(GL_TEXTURE_COORD_ARRAY, t, p)
	#define glColorPointer(n,t,s,p)		GLC_ArrayPointer(GL_COLOR_ARRAY, t, p)
	#define glDrawElements				GLC_DrawElements

	#define glPixelStorei(pname,param)	((void) 0)		// set once in GLC_Boot

		// The game only ever uses these with values that the shaders assume anyway
	#define glMaterialfv(face,pname,p)	((void) (p))
	#define glColorMaterial(face,mode)	((void) 0)
	#define glHint(target,mode)			((void) 0)
	#define glPolygonMode(face,mode)	((void) 0)
	#define glFogi(pname,param)			((void) 0)
	#define glFogf(pname,param)			((void) 0)
	#define glFogfv(pname,params)		((void) 0)
#endif

#endif	// USE_GLES2_SHIM

		/* STATIC MESHES */
		//
		// Geometry that doesn't change from frame to frame can stay on the GPU.
		//

typedef struct
{
	GLuint			vertexBuffer;			// 0 = not uploaded yet
	GLuint			indexBuffer;
	const void*		arrays[4];				// what was uploaded (vertices, normals, UVs, colors)
	GLintptr		offsets[4];
	int				numIndices;
	GLuint			vertexArrayObject;		// 0 if not supported
	uint32_t		attribs;				// arrays that are enabled in the vertex array object
} GLCMeshCache;

#if USE_GLES2_SHIM
void GLC_DrawElementsCached(GLsizei count, const GLuint* indices, GLCMeshCache* cache);
void GLC_DisposeMeshCache(GLCMeshCache* cache);
#else
#define GLC_DrawElementsCached(count, indices, cache)	glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, indices)
#define GLC_DisposeMeshCache(cache)						((void) (cache))
#endif
