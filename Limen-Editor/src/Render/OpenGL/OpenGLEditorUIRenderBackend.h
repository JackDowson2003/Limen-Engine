#pragma once

#include "../../../include/Render/EditorUIRenderBackend.h"
#include "Limen/Core/Core.h"

namespace Limen
{
    class GraphicsPipeline;
    class VertexArray;
}

namespace LimenEditor
{
    // 仅由 Editor 的 OpenGL 构建配置编译和实例化。
    class OpenGLEditorUIRenderBackend final : public EditorUIRenderBackend
    {
    public:
        ~OpenGLEditorUIRenderBackend() override;

        bool Initialize() override;

        void Shutdown() override;

        void DrawSolidRect(
            const Limen::Window &window,
            const glm::vec2 &position,
            const glm::vec2 &size,
            const glm::vec4 &color
        ) override;

        void DrawRoundedRect(
            const Limen::Window &window,
            const glm::vec2 &position,
            const glm::vec2 &size,
            const glm::vec4 &color,
            float radius
        ) override;

        void DrawTexturedRect(
            const Limen::Window &window,
            const glm::vec2 &position,
            const glm::vec2 &size,
            const Limen::Texture2D &texture
        ) override;

        // 它用直通 Shader 直接采样并输出，不做额外颜色编码
        void DrawNativeTextureRect(
            const Limen::Window &window,
            const glm::vec2 &position,
            const glm::vec2 &size,
            std::uintptr_t textureHandle
        ) override;

        void DrawGlyph(
            const Limen::Window &window,
            const glm::vec2 &position,
            const glm::vec2 &size,
            const glm::vec4 &color,
            const Limen::Texture2D &atlasTexture,
            const glm::vec2 &uvMin,
            const glm::vec2 &uvMax
        ) override;

        void SetClipRect(
            const Limen::Window &window,
            const glm::vec2 &position,
            const glm::vec2 &size
        ) override;

        // 将线段绘制为以两端点为中心线的细四边形，端点和线宽均使用窗口逻辑单位。
        void DrawLine(
            const Limen::Window &window,
            const glm::vec2 &start,
            const glm::vec2 &end,
            float thickness,
            const glm::vec4 &color
            ) override;

    private:
        // position 为局部原点，size 为沿两条局部轴的逻辑尺寸，axis 为单位横轴。
        // radius 在矩形局部坐标中计量，0 表示直角。
        void DrawOrientedRect(
            const Limen::Window &window,
            const glm::vec2 &position,
            const glm::vec2 &size,
            const glm::vec2 &axis,
            const glm::vec4 &color,
            float radius
        ) const;

    private:
        Limen::Scope<Limen::VertexArray> m_VertexArray;

        Limen::Ref<Limen::GraphicsPipeline> m_TexturedPipeline;

        Limen::Ref<Limen::GraphicsPipeline> m_Pipeline;

        Limen::Ref<Limen::GraphicsPipeline> m_NativePipeline;

        Limen::Ref<Limen::GraphicsPipeline> m_GlyphPipeline;
    };
}
