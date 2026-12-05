//
// Created by chenlong on 2026/10/15.
//
#include <glad/gl.h>
#include <algorithm>
#include <cmath>
#include <cstdint>


#include "Render/OpenGL/OpenGLEditorUIRenderBackend.h"
#include "Limen/Application/Window.h"
#include "Limen/Core/Log.h"
#include "Limen/Renderer/Renderer.h"
#include "Limen/RHI/GraphicsPipeline.h"
#include "Limen/RHI/IndexBuffer.h"
#include "Limen/RHI/Shader.h"
#include "Limen/RHI/VertexArray.h"
#include "Limen/Renderer/RendererCommand.h"
#include "Limen/RHI/Texture.h"

namespace LimenEditor
{
    namespace
    {
        constexpr char kVertexSource[] = R"(#version 410 core
            uniform vec2 u_WindowSize;
            uniform vec2 u_RectPosition;
            uniform vec2 u_RectSize;
            // 纹理和字形程序共用此顶点源码，默认横轴保持沿窗口 X 方向。
            uniform vec2 u_RectAxis = vec2(1.0,0.0);

            out vec2 v_TexCoord;

            const vec2 kCorners[4] = vec2[4](
                vec2(0.0, 1.0),
                vec2(1.0, 1.0),
                vec2(1.0, 0.0),
                vec2(0.0, 0.0)
            );

            void main()
            {
                // 将 [0, 1] 内的四个角点按尺寸放大为矩形的局部逻辑坐标。
                vec2 local = kCorners[gl_VertexID] * u_RectSize;
                vec2 sideAxis = vec2(-u_RectAxis.y, u_RectAxis.x);
                // 用横轴和垂直侧轴将局部坐标放到窗口中，再加上矩形原点。
                // 把刚算出的局部距离换成窗口里的位移
                vec2 windowPosition =
                    u_RectPosition + local.x * u_RectAxis + local.y * sideAxis;

                // 逻辑坐标以左上角为原点，转换为裁剪坐标时翻转 Y。
                vec2 clipPosition = vec2(
                    2.0 * windowPosition.x / u_WindowSize.x - 1.0,
                    1.0 - 2.0 * windowPosition.y / u_WindowSize.y
                );

                gl_Position = vec4(clipPosition, 0.0, 1.0);
                v_TexCoord = vec2(kCorners[gl_VertexID].x, 1.0 - kCorners[gl_VertexID].y);
            })";

        constexpr char kFragmentSource[] = R"(#version 410 core
            in vec2 v_TexCoord;
            uniform vec4 u_Color;
            uniform vec2 u_RectSize;
            uniform float u_CornerRadius;
            layout(location = 0) out vec4 o_Color;

            void main()
            {
                if (u_CornerRadius == 0.0)
                {
                    o_Color = u_Color;
                    return;
                }

                vec2 halfSize = 0.5 * u_RectSize;
                vec2 local = abs((v_TexCoord - 0.5) * u_RectSize);
                vec2 offset = local - halfSize + u_CornerRadius;
                float distanceToEdge = length(max(offset, 0.0))
                    + min(max(offset.x, offset.y), 0.0) - u_CornerRadius;

                // 距离以逻辑窗口单位计算，导数将过渡带宽限制在约一个帧缓冲像素。
                float halfPixel = max(0.5 * fwidth(distanceToEdge), 0.0001);
                float coverage = 1.0 - smoothstep(-halfPixel, halfPixel, distanceToEdge);
                o_Color = vec4(u_Color.rgb, u_Color.a * coverage);
            })";

        constexpr char kTexturedFragmentSource[] = R"(#version 410 core
            in vec2 v_TexCoord;
            uniform sampler2D u_Texture;
            layout(location = 0) out vec4 o_Color;

            float LinearChannelToSRGB(float value)
            {
                value = clamp(value, 0.0, 1.0);
                if (value <= 0.0031308)
                    return value * 12.92;
                return 1.055 * pow(value, 1.0 / 2.4) - 0.055;
            }

            void main()
            {
                vec4 sampled = texture(u_Texture, v_TexCoord);
                // sRGB 纹理采样得到线性 RGB；当前窗口显示路径在 Shader 中编码。
                // Alpha 不是颜色亮度，保持原值。
                o_Color = vec4(
                    LinearChannelToSRGB(sampled.r),
                    LinearChannelToSRGB(sampled.g),
                    LinearChannelToSRGB(sampled.b),
                    sampled.a
                );
            })";

        constexpr char kNativeTextureFragmentSource[] = R"(#version 410 core
            in vec2 v_TexCoord;
            uniform sampler2D u_Texture;
            layout(location = 0) out vec4 o_Color;

            void main()
            {
                // SceneRenderer 最终图已经是显示编码，直接输出，不重复编码。
                o_Color = texture(u_Texture, v_TexCoord);
            })";

        constexpr char kGlyphFragmentSource[] = R"(#version 410 core
            in vec2 v_TexCoord;
            uniform sampler2D u_Texture;
            uniform vec4 u_Color;
            uniform vec2 u_UVMin;
            uniform vec2 u_UVMax;
            layout(location = 0) out vec4 o_Color;

            void main()
            {
                // 把 0..1 的角点坐标映射到字形在图集中的子矩形。
                vec2 glyphUV = u_UVMin + v_TexCoord * (u_UVMax - u_UVMin);
                float glyphAlpha = texture(u_Texture, glyphUV).a;
                o_Color = vec4(u_Color.rgb, glyphAlpha * u_Color.a);
            })";
    }

    OpenGLEditorUIRenderBackend::~OpenGLEditorUIRenderBackend() = default;

    bool OpenGLEditorUIRenderBackend::Initialize()
    {
        m_VertexArray.reset(Limen::VertexArray::Create());
        if (!m_VertexArray)
        {
            LM_ERROR("Editor UI: failed to create vertex array");
            return false;
        }

        // OpenGL Core 使用 VAO 记录索引缓冲的关联。
        m_VertexArray->Bind();
        constexpr uint32_t indices[6] = {0, 1, 2, 2, 3, 0};
        const Limen::Ref<Limen::IndexBuffer> ibo(
            Limen::IndexBuffer::Create(indices, 6)
        );

        if (!ibo)
        {
            LM_ERROR("Editor UI: failed to create index buffer");
            Shutdown();
            return false;
        }

        m_VertexArray->SetIndexBuffer(ibo);
        m_VertexArray->UnBind();

        const Limen::Ref<Limen::Shader> shader =
                Limen::Shader::CreateFromSource(
                    "EditorUI/SolidRect",
                    kVertexSource,
                    kFragmentSource
                );

        if (!shader)
        {
            LM_ERROR("Editor UI: failed to create shader");
            Shutdown();
            return false;
        }

        Limen::GraphicsPipelineSpecification pipelineSpec;
        pipelineSpec.ShaderProgram = shader;
        pipelineSpec.DepthTestEnabled = false;
        pipelineSpec.DepthWriteEnabled = false;
        pipelineSpec.Blend = Limen::BlendMode::AlphaBlend;
        pipelineSpec.Culling = Limen::CullMode::None;
        pipelineSpec.DebugName = "Editor UI Solid Rect";

        m_Pipeline = Limen::GraphicsPipeline::Create(pipelineSpec);
        if (!m_Pipeline)
        {
            LM_ERROR("Editor UI: failed to create graphics pipeline");
            Shutdown();
            return false;
        }

        const Limen::Ref<Limen::Shader> &texturedShader =
                Limen::Shader::CreateFromSource("EditorUI/TexturedRect", kVertexSource, kTexturedFragmentSource);

        if (!texturedShader)
        {
            LM_ERROR("Editor UI: failed to create textured shader");
            Shutdown();
            return false;
        }
        Limen::GraphicsPipelineSpecification texturedSpec = pipelineSpec;
        texturedSpec.ShaderProgram = texturedShader;
        texturedSpec.DebugName = "Editor UI Textured Rect";
        m_TexturedPipeline = Limen::GraphicsPipeline::Create(texturedSpec);

        if (!m_TexturedPipeline)
        {
            LM_ERROR("Editor UI: failed to create textured pipeline");
            Shutdown();
            return false;
        }

        // 创建NativePipeline
        const Limen::Ref<Limen::Shader> &nativeShader =
                Limen::Shader::CreateFromSource("EditorUI/NativeTextureRect", kVertexSource,
                                                kNativeTextureFragmentSource);

        if (!nativeShader)
        {
            LM_ERROR("Editor UI: failed to create native shader");
            Shutdown();
            return false;
        }


        Limen::GraphicsPipelineSpecification nativePipelineSpec = pipelineSpec;
        nativePipelineSpec.ShaderProgram = nativeShader;
        nativePipelineSpec.DebugName = "Editor UI Native Texture Rect";
        m_NativePipeline = Limen::GraphicsPipeline::Create(nativePipelineSpec);

        if (!m_NativePipeline)
        {
            LM_ERROR("Editor UI: failed to create native pipeline");
            Shutdown();
            return false;
        }

        // 创建glyphShader
        const Limen::Ref<Limen::Shader> &glyphShader =
                Limen::Shader::CreateFromSource("EditorUI/Glyph", kVertexSource, kGlyphFragmentSource);

        Limen::GraphicsPipelineSpecification glyphPipeline = pipelineSpec;
        glyphPipeline.ShaderProgram = glyphShader;
        glyphPipeline.DebugName = "Editor UI Glyph";
        m_GlyphPipeline = Limen::GraphicsPipeline::Create(glyphPipeline);

        if (!m_GlyphPipeline)
        {
            LM_ERROR("Editor UI: failed to create ");
            Shutdown();
            return false;
        }

        return true;
    }

    void OpenGLEditorUIRenderBackend::Shutdown()
    {
        m_TexturedPipeline.reset();
        m_Pipeline.reset();
        m_NativePipeline.reset();
        m_VertexArray.reset();
    }

    void OpenGLEditorUIRenderBackend::DrawSolidRect(
        const Limen::Window &window,
        const glm::vec2 &position,
        const glm::vec2 &size,
        const glm::vec4 &color
    )
    {
        DrawRoundedRect(window, position, size, color, 0.0f);
    }

    void OpenGLEditorUIRenderBackend::DrawRoundedRect(
        const Limen::Window &window,
        const glm::vec2 &position,
        const glm::vec2 &size,
        const glm::vec4 &color,
        const float radius
    )
    {
        // 普通矩形显式使用窗口横轴，覆盖同一管线先前绘制斜线时的方向。
        DrawOrientedRect(window, position, size, {1.0f, 0.0f}, color, radius);
    }

    void OpenGLEditorUIRenderBackend::DrawTexturedRect(
        const Limen::Window &window, const glm::vec2 &position,
        const glm::vec2 &size, const Limen::Texture2D &texture)
    {
        if (!m_TexturedPipeline || !m_VertexArray || size.x <= 0.0f || size.y <= 0)
            return;

        const uint32_t fboWidth = window.GetWidth();
        const uint32_t fboHeight = window.GetHeight();
        const uint32_t windowWidth = window.GetWindowWidth();
        const uint32_t windowHeight = window.GetWindowHeight();

        if (fboWidth == 0 || fboHeight == 0 || windowWidth == 0 || windowHeight == 0)
            return;

        Limen::RendererCommand::SetViewport(0, 0, fboWidth, fboHeight);
        m_TexturedPipeline->Bind();
        const auto &shader = m_TexturedPipeline->GetSpecification().ShaderProgram;
        shader->SetFloat2("u_WindowSize", {
                              static_cast<float>(windowWidth),
                              static_cast<float>(windowHeight)
                          });
        shader->SetFloat2("u_RectPosition", position);
        shader->SetFloat2("u_RectSize", size);
        shader->SetInt("u_Texture", 0);
        texture.Bind(0);
        m_VertexArray->Bind();
        Limen::RendererCommand::DrawIndexed(
            *m_VertexArray,
            Limen::PrimitiveTopology::TriangleList,
            6
        );
    }

    void OpenGLEditorUIRenderBackend::DrawNativeTextureRect(const Limen::Window &window, const glm::vec2 &position,
                                                            const glm::vec2 &size, const std::uintptr_t textureHandle)
    {
        if (!m_NativePipeline || !m_VertexArray || size.x <= 0.0f || size.y <= 0)
            return;

        const uint32_t fboWidth = window.GetWidth();
        const uint32_t fboHeight = window.GetHeight();
        const uint32_t windowWidth = window.GetWindowWidth();
        const uint32_t windowHeight = window.GetWindowHeight();

        if (fboWidth == 0 || fboHeight == 0 || windowWidth == 0 || windowHeight == 0)
            return;

        Limen::RendererCommand::SetViewport(0, 0, fboWidth, fboHeight);
        m_NativePipeline->Bind();
        const auto &shader = m_NativePipeline->GetSpecification().ShaderProgram;
        shader->SetFloat2("u_WindowSize", {
                              static_cast<float>(windowWidth),
                              static_cast<float>(windowHeight)
                          });
        shader->SetFloat2("u_RectPosition", position);
        shader->SetFloat2("u_RectSize", size);
        shader->SetInt("u_Texture", 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(textureHandle));
        m_VertexArray->Bind();
        Limen::RendererCommand::DrawIndexed(
            *m_VertexArray,
            Limen::PrimitiveTopology::TriangleList,
            6
        );
    }

    void OpenGLEditorUIRenderBackend::DrawGlyph(const Limen::Window &window, const glm::vec2 &position,
                                                const glm::vec2 &size, const glm::vec4 &color,
                                                const Limen::Texture2D &atlasTexture, const glm::vec2 &uvMin,
                                                const glm::vec2 &uvMax)
    {
        if (!m_GlyphPipeline || !m_VertexArray)
        {
            LM_CORE_ERROR("DrawGlyph: Draw error, environment parameters have null value");
            return;
        }

        // 空白字形尺寸为零是正常情况，静默跳过。
        if (size.x <= 0.0f || size.y <= 0.0f)
            return;

        const uint32_t fboWidth = window.GetWidth();
        const uint32_t fboHeight = window.GetHeight();
        const uint32_t windowWidth = window.GetWindowWidth();
        const uint32_t windowHeight = window.GetWindowHeight();

        if (fboWidth == 0 || fboHeight == 0 ||
            windowWidth == 0 || windowHeight == 0)
            return;

        Limen::RendererCommand::SetViewport(0, 0, fboWidth, fboHeight);
        m_GlyphPipeline->Bind();
        const auto &shader = m_GlyphPipeline->GetSpecification().ShaderProgram;
        shader->SetFloat2("u_WindowSize", {
                              static_cast<float>(windowWidth),
                              static_cast<float>(windowHeight)
                          });
        shader->SetFloat2("u_RectPosition", position);
        shader->SetFloat2("u_RectSize", size);
        shader->SetFloat4("u_Color", color);
        shader->SetFloat2("u_UVMin", uvMin);
        shader->SetFloat2("u_UVMax", uvMax);
        shader->SetInt("u_Texture", 0);
        atlasTexture.Bind(0);
        m_VertexArray->Bind();

        Limen::RendererCommand::DrawIndexed(
            *m_VertexArray,
            Limen::PrimitiveTopology::TriangleList,
            6
        );
    }

    void OpenGLEditorUIRenderBackend::SetClipRect(const Limen::Window &window, const glm::vec2 &position,
                                                  const glm::vec2 &size)
    {
        const uint32_t fboWidth = window.GetWidth();
        const uint32_t fboHeight = window.GetHeight();
        const uint32_t windowWidth = window.GetWindowWidth();
        const uint32_t windowHeight = window.GetWindowHeight();

        if (fboWidth == 0 || fboHeight == 0 ||
            windowWidth == 0 || windowHeight == 0)
            return;

        if (size.x <= 0.0f || size.y <= 0.0f)
        {
            // 空矩形表示取消裁剪
            Limen::RendererCommand::SetScissor(false);
            return;
        }

        // 逻辑左上角的原点 -> 帧缓冲左下角原点像素坐标，并钳制为非负数
        // 主要是UI 是左上角(0, 0), 而OpenGL 是左下角
        const float scaleX = static_cast<float>(fboWidth) / static_cast<float>(windowWidth);
        const float scaleY = static_cast<float>(fboHeight) / static_cast<float>(windowHeight);
        const int x = std::max(0, static_cast<int>(std::lround(position.x * scaleX)));
        const int bottomY = std::max(
            0,
            static_cast<int>(
                std::lround(static_cast<float>(fboHeight) - (position.y + size.y) * scaleY)
            )
        );

        const int width = std::max(0, static_cast<int>(std::lround(size.x * scaleX)));
        const int height = std::max(0, static_cast<int>(std::lround(size.y * scaleY)));
        Limen::RendererCommand::SetScissor(
            true,
            static_cast<uint32_t>(x),
            static_cast<uint32_t>(bottomY),
            static_cast<uint32_t>(width),
            static_cast<uint32_t>(height));
    }

    void OpenGLEditorUIRenderBackend::DrawLine(
        const Limen::Window &window, const glm::vec2 &start,
        const glm::vec2 &end, const float thickness,
        const glm::vec4 &color)
    {
        // se 向量
        const glm::vec2 delta = end - start;
        // 这个值会成为矩形的长边。
        const float length = glm::length(delta);
        // 排除退化线段和无效线宽，再用线长归一化方向。
        if (!std::isfinite(length) || length <= 1.0e-4f || !std::isfinite(thickness) || thickness <= 0.0f)
            return;

        // 	得到单位方向, 之后沿它走 5 个单位，正好从起点走到终点
        const glm::vec2 axis = delta / length;
        // 得到垂直方向
        const glm::vec2 side{-axis.y, axis.x};
        // 从中心线沿侧轴反向移半个线宽，矩形沿侧轴展开后会覆盖中心线两侧
        DrawOrientedRect(window, start - side * (0.5f * thickness), {length, thickness}, axis, color, 0.0f);
    }

    void OpenGLEditorUIRenderBackend::DrawOrientedRect(const Limen::Window &window, const glm::vec2 &position,
                                                       const glm::vec2 &size, const glm::vec2 &axis,
                                                       const glm::vec4 &color, const float radius) const
    {
        if (!m_Pipeline || !m_VertexArray ||
            size.x <= 0.0f || size.y <= 0.0f ||
            !std::isfinite(size.x) || !std::isfinite(size.y))
            return;

        const uint32_t fboWidth = window.GetWidth();
        const uint32_t fboHeight = window.GetHeight();
        const uint32_t windowWidth = window.GetWindowWidth();
        const uint32_t windowHeight = window.GetWindowHeight();

        if (fboWidth == 0 || fboHeight == 0 ||
            windowWidth == 0 || windowHeight == 0)
            return;

        // 逻辑窗口坐标用于 Shader；物理像素尺寸用于 GPU viewport。
        Limen::RendererCommand::SetViewport(0, 0, fboWidth, fboHeight);

        m_Pipeline->Bind();
        const auto &shader = m_Pipeline->GetSpecification().ShaderProgram;
        shader->SetFloat2(
            "u_WindowSize",
            glm::vec2(
                static_cast<float>(windowWidth),
                static_cast<float>(windowHeight)
            )
        );
        shader->SetFloat2("u_RectPosition", position);
        shader->SetFloat2("u_RectSize", size);
        // Uniform 在同一程序的连续绘制间保留，每次提交都上传当前矩形的方向。
        shader->SetFloat2("u_RectAxis", axis);
        shader->SetFloat4("u_Color", color);
        // 圆角半径最多为短边的一半，使圆角落在矩形内部。
        const float maximumRadius = 0.5f * std::min(size.x, size.y);
        const float clampedRadius = radius > 0.0f ? std::min(radius, maximumRadius) : 0.0f;
        shader->SetFloat("u_CornerRadius", clampedRadius);

        m_VertexArray->Bind();
        Limen::RendererCommand::DrawIndexed(
            *m_VertexArray,
            Limen::PrimitiveTopology::TriangleList,
            6
        );
    }
}
