#pragma once

// The Switch: GL comes from the frontend through get_proc_address. A dynamic
// core linked against a GL library of its own would call into a copy that the
// frontend's context isn't current in.
// gl3.h is included before this and declares the functions; the pointers have
// their types.

extern decltype(&::glActiveTexture) nx_glActiveTexture;
extern decltype(&::glAttachShader) nx_glAttachShader;
extern decltype(&::glBindBuffer) nx_glBindBuffer;
extern decltype(&::glBindFramebuffer) nx_glBindFramebuffer;
extern decltype(&::glBindTexture) nx_glBindTexture;
extern decltype(&::glBufferData) nx_glBufferData;
extern decltype(&::glCheckFramebufferStatus) nx_glCheckFramebufferStatus;
extern decltype(&::glClear) nx_glClear;
extern decltype(&::glClearColor) nx_glClearColor;
extern decltype(&::glCompileShader) nx_glCompileShader;
extern decltype(&::glCreateProgram) nx_glCreateProgram;
extern decltype(&::glCreateShader) nx_glCreateShader;
extern decltype(&::glDeleteProgram) nx_glDeleteProgram;
extern decltype(&::glDeleteShader) nx_glDeleteShader;
extern decltype(&::glDetachShader) nx_glDetachShader;
extern decltype(&::glDisable) nx_glDisable;
extern decltype(&::glDisableVertexAttribArray) nx_glDisableVertexAttribArray;
extern decltype(&::glDrawArrays) nx_glDrawArrays;
extern decltype(&::glEnable) nx_glEnable;
extern decltype(&::glEnableVertexAttribArray) nx_glEnableVertexAttribArray;
extern decltype(&::glFlush) nx_glFlush;
extern decltype(&::glGenBuffers) nx_glGenBuffers;
extern decltype(&::glGenTextures) nx_glGenTextures;
extern decltype(&::glGetAttribLocation) nx_glGetAttribLocation;
extern decltype(&::glGetError) nx_glGetError;
extern decltype(&::glGetProgramInfoLog) nx_glGetProgramInfoLog;
extern decltype(&::glGetProgramiv) nx_glGetProgramiv;
extern decltype(&::glGetShaderInfoLog) nx_glGetShaderInfoLog;
extern decltype(&::glGetShaderiv) nx_glGetShaderiv;
extern decltype(&::glGetString) nx_glGetString;
extern decltype(&::glGetUniformLocation) nx_glGetUniformLocation;
extern decltype(&::glIsShader) nx_glIsShader;
extern decltype(&::glLinkProgram) nx_glLinkProgram;
extern decltype(&::glMapBufferRange) nx_glMapBufferRange;
extern decltype(&::glPixelStorei) nx_glPixelStorei;
extern decltype(&::glReadPixels) nx_glReadPixels;
extern decltype(&::glShaderSource) nx_glShaderSource;
extern decltype(&::glTexImage2D) nx_glTexImage2D;
extern decltype(&::glTexParameterfv) nx_glTexParameterfv;
extern decltype(&::glTexParameteri) nx_glTexParameteri;
extern decltype(&::glTexSubImage2D) nx_glTexSubImage2D;
extern decltype(&::glUniform1f) nx_glUniform1f;
extern decltype(&::glUniform1i) nx_glUniform1i;
extern decltype(&::glUniform2f) nx_glUniform2f;
extern decltype(&::glUniform4f) nx_glUniform4f;
extern decltype(&::glUniformMatrix4fv) nx_glUniformMatrix4fv;
extern decltype(&::glUnmapBuffer) nx_glUnmapBuffer;
extern decltype(&::glUseProgram) nx_glUseProgram;
extern decltype(&::glVertexAttribPointer) nx_glVertexAttribPointer;
extern decltype(&::glViewport) nx_glViewport;

// true when all of them were found
bool nx_gl_load(void (*(*get_proc_address)(const char*))(void));

#ifndef NX_GL_DEFINE
#define glActiveTexture nx_glActiveTexture
#define glAttachShader nx_glAttachShader
#define glBindBuffer nx_glBindBuffer
#define glBindFramebuffer nx_glBindFramebuffer
#define glBindTexture nx_glBindTexture
#define glBufferData nx_glBufferData
#define glCheckFramebufferStatus nx_glCheckFramebufferStatus
#define glClear nx_glClear
#define glClearColor nx_glClearColor
#define glCompileShader nx_glCompileShader
#define glCreateProgram nx_glCreateProgram
#define glCreateShader nx_glCreateShader
#define glDeleteProgram nx_glDeleteProgram
#define glDeleteShader nx_glDeleteShader
#define glDetachShader nx_glDetachShader
#define glDisable nx_glDisable
#define glDisableVertexAttribArray nx_glDisableVertexAttribArray
#define glDrawArrays nx_glDrawArrays
#define glEnable nx_glEnable
#define glEnableVertexAttribArray nx_glEnableVertexAttribArray
#define glFlush nx_glFlush
#define glGenBuffers nx_glGenBuffers
#define glGenTextures nx_glGenTextures
#define glGetAttribLocation nx_glGetAttribLocation
#define glGetError nx_glGetError
#define glGetProgramInfoLog nx_glGetProgramInfoLog
#define glGetProgramiv nx_glGetProgramiv
#define glGetShaderInfoLog nx_glGetShaderInfoLog
#define glGetShaderiv nx_glGetShaderiv
#define glGetString nx_glGetString
#define glGetUniformLocation nx_glGetUniformLocation
#define glIsShader nx_glIsShader
#define glLinkProgram nx_glLinkProgram
#define glMapBufferRange nx_glMapBufferRange
#define glPixelStorei nx_glPixelStorei
#define glReadPixels nx_glReadPixels
#define glShaderSource nx_glShaderSource
#define glTexImage2D nx_glTexImage2D
#define glTexParameterfv nx_glTexParameterfv
#define glTexParameteri nx_glTexParameteri
#define glTexSubImage2D nx_glTexSubImage2D
#define glUniform1f nx_glUniform1f
#define glUniform1i nx_glUniform1i
#define glUniform2f nx_glUniform2f
#define glUniform4f nx_glUniform4f
#define glUniformMatrix4fv nx_glUniformMatrix4fv
#define glUnmapBuffer nx_glUnmapBuffer
#define glUseProgram nx_glUseProgram
#define glVertexAttribPointer nx_glVertexAttribPointer
#define glViewport nx_glViewport
#endif
