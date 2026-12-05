#pragma once

#include "Limen/Core/Core.h"
#include "glm/vec2.hpp"
#include "glm/vec4.hpp"
#include <string_view>

namespace Limen
{
    class FontAtlas;
    class Window;
    class Texture2D;
}

namespace LimenEditor
{
    class EditorUIRenderBackend;

    class EditorUIRenderer
    {
    public:
        EditorUIRenderer();

        ~EditorUIRenderer();

        bool Initialize();

        void Shutdown();

        // position、size 使用左上角为原点的逻辑窗口坐标。
        void DrawSolidRect(
            const Limen::Window &window,
            const glm::vec2 &position,
            const glm::vec2 &size,
            const glm::vec4 &color
        ) const;

        // 绘制从 start 到 end 的线段。两端点为窗口逻辑坐标，thickness 沿中心线两侧均分。
        void DrawLine(
            const Limen::Window& window,
            const glm::vec2 &start,
            const glm::vec2 &end,
            float thickness,
            const glm::vec4 &color
        ) const;

        // radius 使用逻辑窗口单位，范围从 0 到矩形短边的一半。
        void DrawRoundedRect(
            const Limen::Window &window,
            const glm::vec2 &position,
            const glm::vec2 &size,
            const glm::vec4 &color,
            float radius
        ) const;

        // 普通 UI 图片使用逻辑窗口坐标；texture 只在绘制调用期间借用。
        void DrawTexturedRect(
            const Limen::Window &window,
            const glm::vec2 &position,
            const glm::vec2 &size,
            const Limen::Texture2D &texture
        ) const;

        // 绘制已经是显示编码的纹理：不做任何颜色空间转换，直接采样输出
        void DrawNativeTextureRect(const Limen::Window &window, const glm::vec2 &position,
                                   const glm::vec2 &size, std::uintptr_t textureHandle) const;

        void DrawGlyph(
            const Limen::Window &window,
            const glm::vec2 &position,
            const glm::vec2 &size,
            const glm::vec4 &color,
            const Limen::Texture2D &atlasTexture,
            const glm::vec2 &uvMin,
            const glm::vec2 &uvMax
        ) const;

        void SetClipRect(
            const Limen::Window &window,
            const glm::vec2 &position,
            const glm::vec2 &size
        ) const;

        // 从 position（行盒左上角）开始排版一行文字；未登记字形跳过。
        void DrawText(
            const Limen::Window &window,
            const glm::vec2 &position,
            const glm::vec4 &color,
            const Limen::FontAtlas &atlas,
            std::string_view text
        ) const;

        // 返回单行文字的总水平笔位移动，包含空格。
        [[nodiscard]] float MeasureTextWidth(const Limen::FontAtlas &atlas, std::string_view text) const;

    private:
        Limen::Scope<EditorUIRenderBackend> m_Backend;
    };
}
