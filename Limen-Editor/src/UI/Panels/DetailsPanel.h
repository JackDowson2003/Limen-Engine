//
// Created by chenlong on 2026/11/21.
//

#pragma once

#include <string>

#include "Limen/Tool/LStaticArray.h"
#include "UI/EditorUILayout.h"
#include "UI/Panels/DetailsTransformInput.h"

namespace Limen
{
    class Window;
    class FontAtlas;
    enum class KeyCode : std::uint16_t;
}

namespace LimenEditor
{
    class EditorSession;
    class EditorUIRenderer;
    struct EditorTheme;

    // Details 借用会话读写选中对象，仅保存文本草稿与绘制命中区域。
    class DetailsPanel final
    {
    public:
        // preview 由调用方按当前选中对象取得，只在本次绘制中借用。
        void Draw(
            const EditorSession &session,
            const Limen::Window &window,
            const EditorUIRenderer &renderer,
            const Limen::FontAtlas &fontAtlas,
            const EditorTheme &theme,
            const UIRect &rect,
            const Limen::SceneTransform *preview = nullptr
        );

        [[nodiscard]] bool OnMousePressed(EditorSession &session, float x, float y);
        [[nodiscard]] bool OnKeyPressed(EditorSession &session, Limen::KeyCode key);
        [[nodiscard]] bool OnKeyTyped(char32_t codepoint);
        [[nodiscard]] bool IsEditing() const noexcept { return m_EditingObject.isValid(); }
        [[nodiscard]] bool CommitEdit(EditorSession &session);
        void CancelEdit();
        void ResetHitAreas() noexcept;

    private:
        // 按 Location、Rotation、Scale 的行顺序保存每个轴的命中区域。
        Limen::LStaticArray<UIRect, 3 * kDetailsTransformAxisCount> m_TransformFields{};
        Limen::SceneObjectID m_PaintedObject{};
        Limen::SceneObjectID m_EditingObject{};
        std::size_t m_ActiveTransformField = 0;
        std::string m_Draft;
        bool m_DraftSelected = false;
        bool m_InvalidDraft = false;
    };
}
