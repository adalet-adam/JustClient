/* Copyright © 2026 BestProject Team */
#include <cmath>

#include <game/client/components/bestclient/motion_blur.h>

void CCommandProcessorFragment_OpenGL3_3::EnsureMotionBlurTexture()
{
	SBcMotionBlurOpenGLState &State = m_MotionBlur;
	if(State.m_aTexture[0] != 0 && State.m_aTexture[1] != 0 && State.m_ColorGradeTexture != 0 && State.m_TexWidth == m_CanvasWidth && State.m_TexHeight == m_CanvasHeight)
		return;

	DestroyMotionBlurTexture();

	State.m_TexWidth = m_CanvasWidth;
	State.m_TexHeight = m_CanvasHeight;

	auto AllocTex = [&](TWGLuint &Texture) {
		glGenTextures(1, &Texture);
		glBindTexture(GL_TEXTURE_2D, Texture);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, State.m_TexWidth, State.m_TexHeight, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
	};

	for(TWGLuint &Texture : State.m_aTexture)
		AllocTex(Texture);
	AllocTex(State.m_ColorGradeTexture);
	glBindTexture(GL_TEXTURE_2D, 0);
	m_LastTex2D = 0;
	State.m_ReadIndex = 0;
}

void CCommandProcessorFragment_OpenGL3_3::DestroyMotionBlurTexture()
{
	SBcMotionBlurOpenGLState &State = m_MotionBlur;
	for(TWGLuint &Texture : State.m_aTexture)
	{
		if(Texture != 0)
			glDeleteTextures(1, &Texture);
		Texture = 0;
	}
	if(State.m_ColorGradeTexture != 0)
	{
		glDeleteTextures(1, &State.m_ColorGradeTexture);
		State.m_ColorGradeTexture = 0;
	}
	State.m_TexWidth = 0;
	State.m_TexHeight = 0;
	State.m_ReadIndex = 0;
	State.m_HistoryValid = false;
	State.m_LastTime = 0;
}

void CCommandProcessorFragment_OpenGL3_3::RenderMotionBlurGL()
{
	SBcMotionBlurOpenGLState &State = m_MotionBlur;
	const int ReadIndex = State.m_ReadIndex;
	const int WriteIndex = 1 - ReadIndex;

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, State.m_aTexture[ReadIndex]);

	if(!State.m_HistoryValid)
	{
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, State.m_TexWidth, State.m_TexHeight);
		glBindTexture(GL_TEXTURE_2D, State.m_aTexture[WriteIndex]);
		glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, State.m_TexWidth, State.m_TexHeight);
		glBindTexture(GL_TEXTURE_2D, 0);
		State.m_HistoryValid = true;
		return;
	}

	(void)BcMotionBlurAdvanceFrameTime(State.m_LastTime);
	const float BlendAlpha = BcMotionBlurBlendAlpha();
	if(BlendAlpha <= 0.005f)
		return;

	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glViewport(0, 0, m_CanvasWidth, m_CanvasHeight);

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	if(m_LastClipEnable)
	{
		glDisable(GL_SCISSOR_TEST);
		m_LastClipEnable = false;
	}

	UseProgram(m_pPrimitiveProgramTextured);
	const float aIdentityPos[8] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
	glUniformMatrix4x2fv(m_pPrimitiveProgramTextured->m_LocPos, 1, true, aIdentityPos);
	m_pPrimitiveProgramTextured->m_LastScreenTL = vec2(0.0f, 0.0f);
	m_pPrimitiveProgramTextured->m_LastScreenBR = vec2(0.0f, 0.0f);

	glBindSampler(0, 0);
	glBindTexture(GL_TEXTURE_2D, State.m_aTexture[ReadIndex]);
	glUniform1i(m_pPrimitiveProgramTextured->m_LocTextureSampler, 0);
	m_pPrimitiveProgramTextured->m_LastTextureSampler = -1;

	const uint8_t Alpha = (uint8_t)std::round(BlendAlpha * 255.0f);
	CCommandBuffer::SVertex aVertices[4];
	aVertices[0].m_Pos = vec2(-1.0f, -1.0f);
	aVertices[0].m_Tex = vec2(0.0f, 0.0f);
	aVertices[1].m_Pos = vec2(1.0f, -1.0f);
	aVertices[1].m_Tex = vec2(1.0f, 0.0f);
	aVertices[2].m_Pos = vec2(1.0f, 1.0f);
	aVertices[2].m_Tex = vec2(1.0f, 1.0f);
	aVertices[3].m_Pos = vec2(-1.0f, 1.0f);
	aVertices[3].m_Tex = vec2(0.0f, 1.0f);
	for(auto &Vertex : aVertices)
	{
		Vertex.m_Color.r = 255;
		Vertex.m_Color.g = 255;
		Vertex.m_Color.b = 255;
		Vertex.m_Color.a = Alpha;
	}

	UploadStreamBufferData(EPrimitiveType::QUADS, aVertices, sizeof(CCommandBuffer::SVertex), 1);
	BindVertexArray(m_aPrimitiveDrawVertexId[m_LastStreamBuffer]);
	if(m_aLastIndexBufferBound[m_LastStreamBuffer] != m_QuadDrawIndexBufferId)
	{
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_QuadDrawIndexBufferId);
		m_aLastIndexBufferBound[m_LastStreamBuffer] = m_QuadDrawIndexBufferId;
	}
	glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
	m_LastStreamBuffer = (m_LastStreamBuffer + 1 >= MAX_STREAM_BUFFER_COUNT ? 0 : m_LastStreamBuffer + 1);

	glBindTexture(GL_TEXTURE_2D, State.m_aTexture[WriteIndex]);
	glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, State.m_TexWidth, State.m_TexHeight);
	glBindTexture(GL_TEXTURE_2D, 0);
	m_LastTex2D = 0;
	m_LastSampler0 = 0;
	State.m_ReadIndex = WriteIndex;

	m_LastBlendMode = EBlendMode::NONE;
}

void CCommandProcessorFragment_OpenGL3_3::Cmd_BeforeSwap()
{
	SBcMotionBlurOpenGLState &State = m_MotionBlur;
	const bool Enabled = BcMotionBlurEnabled();
	if(Enabled != State.m_EnabledLastFrame)
	{
		State.m_HistoryValid = false;
		State.m_LastTime = 0;
		State.m_EnabledLastFrame = Enabled;
	}
	const bool ColorGradeEnabled = m_pColorGradeProgram != nullptr &&
		(g_Config.m_JcVulkanVibrance > 0 || g_Config.m_JcVulkanSharpness > 0);

	if((!Enabled && !ColorGradeEnabled) || m_CanvasWidth == 0 || m_CanvasHeight == 0)
		return;

	EnsureMotionBlurTexture();
	if(Enabled)
		RenderMotionBlurGL();

	if(ColorGradeEnabled && State.m_ColorGradeTexture != 0)
	{
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glViewport(0, 0, m_CanvasWidth, m_CanvasHeight);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, State.m_ColorGradeTexture);
		glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, State.m_TexWidth, State.m_TexHeight);

		glDisable(GL_BLEND);
		if(m_LastClipEnable)
		{
			glDisable(GL_SCISSOR_TEST);
			m_LastClipEnable = false;
		}

		UseProgram(m_pColorGradeProgram);
		const float aIdentityPos[8] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
		glUniformMatrix4x2fv(m_pColorGradeProgram->m_LocPos, 1, true, aIdentityPos);
		m_pColorGradeProgram->m_LastScreenTL = vec2(0.0f, 0.0f);
		m_pColorGradeProgram->m_LastScreenBR = vec2(0.0f, 0.0f);

		glBindSampler(0, 0);
		glBindTexture(GL_TEXTURE_2D, State.m_ColorGradeTexture);
		glUniform1i(m_pColorGradeProgram->m_LocTextureSampler, 0);
		m_pColorGradeProgram->m_LastTextureSampler = -1;

		const uint8_t VibByte = (uint8_t)std::lround(std::clamp(g_Config.m_JcVulkanVibrance, 0, 100) * 2.55f);
		const uint8_t SharpByte = (uint8_t)std::lround(std::clamp(g_Config.m_JcVulkanSharpness, 0, 100) * 2.55f);
		const uint8_t HdrByte = 0;
		const uint8_t HdrNitsByte = 0;

		CCommandBuffer::SVertex aVertices[4];
		aVertices[0].m_Pos = vec2(-1.0f, -1.0f);
		aVertices[0].m_Tex = vec2(0.0f, 0.0f);
		aVertices[1].m_Pos = vec2(1.0f, -1.0f);
		aVertices[1].m_Tex = vec2(1.0f, 0.0f);
		aVertices[2].m_Pos = vec2(1.0f, 1.0f);
		aVertices[2].m_Tex = vec2(1.0f, 1.0f);
		aVertices[3].m_Pos = vec2(-1.0f, 1.0f);
		aVertices[3].m_Tex = vec2(0.0f, 1.0f);
		for(auto &Vertex : aVertices)
		{
			Vertex.m_Color.r = VibByte;
			Vertex.m_Color.g = SharpByte;
			Vertex.m_Color.b = HdrByte;
			Vertex.m_Color.a = HdrNitsByte;
		}

		UploadStreamBufferData(EPrimitiveType::QUADS, aVertices, sizeof(CCommandBuffer::SVertex), 1);
		BindVertexArray(m_aPrimitiveDrawVertexId[m_LastStreamBuffer]);
		if(m_aLastIndexBufferBound[m_LastStreamBuffer] != m_QuadDrawIndexBufferId)
		{
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_QuadDrawIndexBufferId);
			m_aLastIndexBufferBound[m_LastStreamBuffer] = m_QuadDrawIndexBufferId;
		}
		glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
		m_LastStreamBuffer = (m_LastStreamBuffer + 1 >= MAX_STREAM_BUFFER_COUNT ? 0 : m_LastStreamBuffer + 1);
		glBindTexture(GL_TEXTURE_2D, 0);
		m_LastTex2D = 0;
		m_LastSampler0 = 0;
		m_LastBlendMode = EBlendMode::NONE;
	}
}
