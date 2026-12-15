#pragma once
#include <chrono>
#include <FFGLSDK.h>
#include <ffglex/FFGLFBO.h>
#include <ffglex/FFGLScopedFBOBinding.h>

// Feedback + Fractal + Slit-scan effect for Resolume (FFGL 2.x, OpenGL 4.1).
//
// Per frame:
//   1. Update pass  : live = fractal( input );  prev = transform( feedback buffer ) * decay;
//                     buffer' = mix( mix( live, prev, Feedback ), live, slitMask )
//                     (written into the "write" half of a ping-pong pair of RGBA16F FBOs)
//   2. Present pass : output = mix( input, buffer', Blend )
class FeedbackFractalSlit : public CFFGLPlugin
{
public:
	FeedbackFractalSlit();
	~FeedbackFractalSlit();

	//CFFGLPlugin
	FFResult InitGL( const FFGLViewportStruct* vp ) override;
	FFResult ProcessOpenGL( ProcessOpenGLStruct* pGL ) override;
	FFResult DeInitGL() override;

	FFResult SetFloatParameter( unsigned int dwIndex, float value ) override;
	float GetFloatParameter( unsigned int index ) override;

private:
	bool EnsureBuffers();
	void ClearBuffers();

	ffglex::FFGLShader updateShader;
	ffglex::FFGLShader presentShader;
	ffglex::FFGLScreenQuad quad;
	ffglex::FFGLFBO fbo[ 2 ];//Ping-pong pair. fbo[ readIndex ] holds the previous frame.
	int readIndex;
	bool needsClear;

	// Parameters (raw host values)
	float feedback, zoom, rotation, offsetX, offsetY, decay, colorPersist;
	float fractalDepth, fractalZoom, fractalMode, juliaX, juliaY;
	float slitWidth, scanDirection, scanSpeed, timeOffset;
	float blend;
	bool freeze;

	// Timing
	std::chrono::steady_clock::time_point lastFrameTime;
	bool haveLastFrameTime;
	float smoothedFrameScale;//1.0 == 60 fps
	float scanPhase;         //0..1, integrated from Scan Speed
};
