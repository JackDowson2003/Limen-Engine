//
// Created by chenlong on 2026/11/21.
//
#include "UI/Panels/DetailsPanel.h"

#include <algorithm>
#include <iomanip>
#include <limits>
#include <sstream>
#include <string_view>
#include <variant>

#include <glm/trigonometric.hpp>

#include "Limen/Application/Window.h"
#include "Limen/Input/Input.h"
#include "Limen/Renderer/FontAtlas.h"
#include "Limen/Scene/SceneComponent.h"
#include "Project/EditorSession.h"
#include "Render/EditorUIRenderer.h"
#include "UI/Panels/DetailsComponentText.h"
#include "UI/EditorTheme.h"
#include "UI/Panels/SidePanelDrawing.h"

namespace LimenEditor
{
    namespace
    {
        constexpr std::string_view kLocationLabel = "Location";

        std::string FormatFloat(const double value)
        {
            std::ostringstream output;
            output.imbue(std::locale::classic());
            output << std::fixed << std::setprecision(2) << value;
            return output.str();
        }

        std::string FormatVector(const glm::dvec3 &value)
        {
            return FormatFloat(value.x) + ", " + FormatFloat(value.y) + ", " + FormatFloat(value.z);
        }

        std::string FormatAxisValue(const double value, const int precision)
        {
            std::ostringstream output;
            output.imbue(std::locale::classic());
            output << std::setprecision(precision) << value;
            return output.str();
        }

        float DrawSectionHeader(
            const Limen::Window &window,
            const EditorUIRenderer &renderer,
            const Limen::FontAtlas &fontAtlas,
            const EditorTheme &theme,
            const UIRect &rect,
            const float y,
            const std::string_view label)
        {
            const float lineHeight = fontAtlas.GetLineHeight();
            const float left = rect.X + theme.PanelPadding;
            const float contentWidth = rect.Width - theme.PanelPadding * 2.0f;
            const float headingWidth = renderer.MeasureTextWidth(fontAtlas, label) + 12.0f;
            SidePanelDrawing::DrawText(window, renderer, fontAtlas, {left, y},
                                       theme.TextSecondary, contentWidth, label);
            if (contentWidth > headingWidth)
                renderer.DrawSolidRect(window, {left + headingWidth, y + lineHeight * 0.5f},
                                       {contentWidth - headingWidth, 1.0f}, theme.PanelBorder);
            return y + lineHeight + 7.0f;
        }

        float DrawPropertyRow(
            const Limen::Window &window,
            const EditorUIRenderer &renderer,
            const Limen::FontAtlas &fontAtlas,
            const EditorTheme &theme,
            const UIRect &rect,
            const float y,
            const std::string_view name,
            const std::string_view value)
        {
            const float lineHeight = fontAtlas.GetLineHeight();
            const float left = rect.X + theme.PanelPadding;
            const float contentWidth = rect.Width - theme.PanelPadding * 2.0f;
            // 栏宽不足时把值放到下一行，保持两部分都能阅读。
            const bool stack = contentWidth < 144.0f;
            const float labelWidth = stack ? contentWidth
                : std::max(renderer.MeasureTextWidth(fontAtlas, name), std::min(78.0f, contentWidth * 0.36f));
            const float valueOffset = stack ? 0.0f : labelWidth + 10.0f;
            const float valueY = y + (stack ? lineHeight + 2.0f : 0.0f);
            SidePanelDrawing::DrawText(window, renderer, fontAtlas, {left, y},
                                       theme.TextMuted, labelWidth, name);
            SidePanelDrawing::DrawText(window, renderer, fontAtlas, {left + valueOffset, valueY},
                                       theme.TextPrimary, contentWidth - valueOffset, value);
            return y + (stack ? lineHeight * 2.0f + 2.0f : lineHeight) + theme.SectionSpacing;
        }
    }

    void DetailsPanel::Draw(
        const EditorSession &session,
        const Limen::Window &window,
        const EditorUIRenderer &renderer,
        const Limen::FontAtlas &fontAtlas,
        const EditorTheme &theme,
        const UIRect &rect,
        const Limen::SceneTransform *preview)
    {
        ResetHitAreas();
        if (IsEditing() && m_EditingObject != session.GetSelectedObjectID())
            CancelEdit();
        if (rect.Width <= 0.0f || rect.Height <= 0.0f)
        {
            CancelEdit();
            return;
        }

        const float lineHeight = fontAtlas.GetLineHeight();
        const float left = rect.X + theme.PanelPadding;
        const float contentWidth = rect.Width - theme.PanelPadding * 2.0f;

        renderer.SetClipRect(
            window,
            {rect.X, rect.Y},
            {rect.Width, rect.Height});

        SidePanelDrawing::DrawHeader(window, renderer, fontAtlas, theme, rect, "Details");

        float contentY = rect.Y + theme.PanelHeaderHeight + theme.SectionSpacing;
        const uint32_t selectedCount = session.GetSelectedObjectCount();

        if (selectedCount == 0)
        {
            SidePanelDrawing::DrawText(window, renderer, fontAtlas, {left, contentY},
                                       theme.TextMuted, contentWidth, "Select an object to inspect");
        } else if (selectedCount > 1)
        {
            const std::string countText =
                std::to_string(selectedCount) + " objects selected";
            SidePanelDrawing::DrawText(window, renderer, fontAtlas, {left, contentY},
                                       theme.TextPrimary, contentWidth, countText);
            contentY += lineHeight + theme.SectionSpacing;

            contentY = DrawSectionHeader(
                window,
                renderer,
                fontAtlas,
                theme,
                rect,
                contentY,
                "Transform");

            const Limen::LArray<Limen::SceneObjectID> &selected =
                session.GetSelectedObjectIDs();
            glm::mat4 first{1.0f};
            bool available = selected.getSize() > 0 &&
                             session.TryGetObjectTransform(selected[0], first);
            bool sameTransform = available;
            for (uint32_t i = 1; available && i < selected.getSize(); ++i)
            {
                glm::mat4 other{1.0f};
                if (!session.TryGetObjectTransform(selected[i], other))
                {
                    available = false;
                    break;
                }
                if (!(other == first))
                    sameTransform = false;
            }

            contentY = DrawPropertyRow(
                window,
                renderer,
                fontAtlas,
                theme,
                rect,
                contentY,
                kLocationLabel,
                !available
                    ? "Unavailable"
                    : (sameTransform
                           ? FormatVector(GetDetailsLocationInCentimeters(glm::vec3(first[3])))
                           : "Multiple values"));
        } else
        {
            Limen::LString label;
            const std::string labelText =
                session.TryGetSelectedObjectLabel(label) && !label.empty()
                    ? std::string(label.data(), label.size())
                    : "Unnamed object";
            SidePanelDrawing::DrawText(window, renderer, fontAtlas, {left, contentY},
                                       theme.TextPrimary, contentWidth, labelText);
            contentY += lineHeight + theme.SectionSpacing;

            contentY = DrawSectionHeader(
                window,
                renderer,
                fontAtlas,
                theme,
                rect,
                contentY,
                "Transform");

            Limen::SceneTransform transform;
            if (session.TryGetSelectedObjectTransform(transform))
            {
                // 拖动中显示视口已渲染的候选 TRS。当前输入框优先显示草稿，提交仍通过会话。
                const auto &displayTransform = preview ? *preview : transform;
                constexpr Limen::LStaticArray<std::string_view, kDetailsTransformAxisCount> axisNames{"X", "Y", "Z"};
                const Limen::LStaticArray<glm::vec4, kDetailsTransformAxisCount> axisColors{
                    glm::vec4{0.96f, 0.63f, 0.60f, 1.0f},
                    glm::vec4{0.62f, 0.81f, 0.59f, 1.0f},
                    glm::vec4{0.60f, 0.74f, 0.98f, 1.0f}
                };
                constexpr float fieldGap = 4.0f;
                constexpr float fieldPadding = 5.0f;
                const float labelWidth = std::max(82.0f, renderer.MeasureTextWidth(fontAtlas, kLocationLabel) + fieldGap);
                // 窄栏把属性名移到上方，给三轴输入框预留整行宽度。
                const bool stack = contentWidth < 270.0f;
                const float fieldsOffset = stack ? 0.0f : labelWidth;
                const float fieldWidth = (contentWidth - fieldsOffset - 2.0f * fieldGap) /
                                         static_cast<float>(kDetailsTransformAxisCount);
                const float fieldHeight = lineHeight + 6.0f;
                const auto [mouseX, mouseY] = Limen::Input::GetMousePos();
                m_PaintedObject = session.GetSelectedObjectID();

                const auto drawTransformRow = [&](const DetailsTransformField field, const std::string_view name)
                {
                    const float labelY = contentY + (stack ? 0.0f : 3.0f);
                    SidePanelDrawing::DrawText(window, renderer, fontAtlas, {left, labelY},
                                               theme.TextMuted, stack ? contentWidth : labelWidth - fieldGap, name);

                    const float fieldsY = contentY + (stack ? lineHeight + 4.0f : 0.0f);
                    // 裁掉的输入框不注册命中范围，避免点击不可见的控件。
                    if (fieldWidth > 30.0f && fieldsY + fieldHeight <= rect.Y + rect.Height)
                    {
                        const glm::dvec3 values = GetDetailsTransformValues(field, displayTransform);
                        const auto rowStart = static_cast<std::size_t>(field) * kDetailsTransformAxisCount;
                        for (std::size_t axis = 0; axis < kDetailsTransformAxisCount; ++axis)
                        {
                            const auto index = rowStart + axis;
                            const float fieldX = left + fieldsOffset + static_cast<float>(axis) * (fieldWidth + fieldGap);
                            UIRect &box = m_TransformFields[index];
                            box = {fieldX, fieldsY, fieldWidth, fieldHeight};
                            const bool focused = IsEditing() && m_ActiveTransformField == index;
                            const auto background = focused ? theme.SelectionBackground :
                                (box.Contains(mouseX, mouseY) ? theme.ButtonHoverBackground : theme.TopBarBackground);
                            renderer.DrawRoundedRect(window, {box.X, box.Y}, {box.Width, box.Height}, background, 4.0f);

                            const auto axisName = axisNames[axis];
                            const float axisX = fieldX + fieldPadding;
                            const float textY = fieldsY + 3.0f;
                            renderer.DrawText(window, {axisX, textY}, axisColors[axis], fontAtlas, axisName);
                            const float valueX = axisX + renderer.MeasureTextWidth(fontAtlas, axisName) + fieldGap;
                            const auto display = focused ? m_Draft + (m_DraftSelected ? "" : "|")
                                : FormatAxisValue(values[static_cast<glm::vec3::length_type>(axis)], 6);
                            SidePanelDrawing::DrawText(window, renderer, fontAtlas, {valueX, textY},
                                focused && m_InvalidDraft ? theme.MissingText : theme.TextPrimary,
                                box.X + box.Width - fieldPadding - valueX, display);
                        }
                    }
                    contentY = fieldsY + fieldHeight + theme.RowSpacing;
                };
                drawTransformRow(DetailsTransformField::Location, kLocationLabel);
                drawTransformRow(DetailsTransformField::Rotation, "Rotation °");
                drawTransformRow(DetailsTransformField::Scale, "Scale");
                // 分隔条拖动或窗口缩小后，已经不可见的输入框应释放键盘焦点。
                if (IsEditing() && m_TransformFields[m_ActiveTransformField].Width == 0.0f)
                    CancelEdit();
                if (IsEditing())
                {
                    SidePanelDrawing::DrawText(window, renderer, fontAtlas, {left, contentY},
                        m_InvalidDraft ? theme.MissingText : theme.TextMuted, contentWidth,
                        m_InvalidDraft ? "Enter a finite number" : "Enter to apply   Esc to cancel");
                    contentY += lineHeight + theme.SectionSpacing;
                }
            }
            else
            {
                contentY = DrawPropertyRow(window, renderer, fontAtlas, theme, rect, contentY,
                                           kLocationLabel, "Unavailable");
            }

            contentY = DrawSectionHeader(
                window,
                renderer,
                fontAtlas,
                theme,
                rect,
                contentY,
                "Components");

            uint32_t componentCount = 0;
            const Limen::SceneObjectID selected =
                session.GetSelectedObjectID();
            session.ForEachObjectComponent(
                selected,
                [&](const Limen::SceneObjectComponent &component)
                {
                    ++componentCount;
                    if (contentY >= rect.Y + rect.Height)
                        return;

                    std::string modelDisplayName;
                    if (const auto *model =
                            std::get_if<Limen::ModelRendererComponent>(
                                &component.Data))
                    {
                        Limen::AssetRecord record;
                        if (session.GetAssetRegistry().TryFind(
                                model->ModelAssetID,
                                record))
                        {
                            modelDisplayName.assign(
                                record.LogicalPath.data(),
                                record.LogicalPath.size());
                            if (record.Status ==
                                Limen::AssetRecordStatus::Missing)
                            {
                                modelDisplayName += " [missing]";
                            }
                        }
                    }

                    const DetailsComponentDescription description =
                        DescribeSceneObjectComponent(
                            component,
                            modelDisplayName);
                    const float textIndent = 13.0f;
                    const float textWidth = contentWidth - textIndent;
                    if (textWidth > 0.0f)
                        renderer.DrawRoundedRect(window, {left, contentY + (lineHeight - 5.0f) * 0.5f},
                                                 {5.0f, 5.0f}, theme.Accent, 2.5f);
                    SidePanelDrawing::DrawText(window, renderer, fontAtlas, {left + textIndent, contentY},
                                               theme.TextPrimary, textWidth, description.Title);
                    contentY += lineHeight;
                    SidePanelDrawing::DrawText(window, renderer, fontAtlas, {left + textIndent, contentY},
                                               theme.TextMuted, textWidth, description.Summary);
                    contentY += lineHeight;
                    if (!description.Detail.empty())
                    {
                        SidePanelDrawing::DrawText(window, renderer, fontAtlas, {left + textIndent, contentY},
                                                   theme.TextMuted, textWidth, description.Detail);
                        contentY += lineHeight;
                    }
                    contentY += theme.SectionSpacing;
                });

            if (componentCount == 0)
                SidePanelDrawing::DrawText(window, renderer, fontAtlas, {left, contentY},
                                           theme.TextMuted, contentWidth, "No components");
        }

        renderer.SetClipRect(window, {0.0f, 0.0f}, {0.0f, 0.0f});
    }

    bool DetailsPanel::OnMousePressed(EditorSession &session, const float x, const float y)
    {
        const bool hasFields = m_PaintedObject.isValid() && m_PaintedObject == session.GetSelectedObjectID();
        auto field = m_TransformFields.size();
        if (hasFields)
        {
            for (std::size_t index = 0; index < m_TransformFields.size(); ++index)
            {
                if (m_TransformFields[index].Contains(x, y))
                {
                    field = index;
                    break;
                }
            }
        }

        if (IsEditing() && field == m_ActiveTransformField)
            return true;
        if (!CommitEdit(session))
            return true;
        if (field == m_TransformFields.size())
            return false;

        Limen::SceneTransform transform;
        if (!session.TryGetSelectedObjectTransform(transform))
            return false;
        m_ActiveTransformField = field;
        const auto property = static_cast<DetailsTransformField>(field / kDetailsTransformAxisCount);
        const auto axis = static_cast<glm::vec3::length_type>(field % kDetailsTransformAxisCount);
        m_Draft = FormatAxisValue(GetDetailsTransformValues(property, transform)[axis],
                                  std::numeric_limits<float>::max_digits10);
        m_EditingObject = m_PaintedObject;
        m_DraftSelected = true;
        return true;
    }

    bool DetailsPanel::OnKeyPressed(EditorSession &session, const Limen::KeyCode key)
    {
        if (!IsEditing())
            return false;
        using Limen::KeyCode;
        if (key == KeyCode::Escape)
            CancelEdit();
        else if (key == KeyCode::Enter || key == KeyCode::KeypadEnter)
            static_cast<void>(CommitEdit(session));
        else if (key == KeyCode::Backspace || key == KeyCode::Delete)
        {
            if (m_DraftSelected)
                m_Draft.clear();
            else if (!m_Draft.empty())
                m_Draft.pop_back();
            m_DraftSelected = false;
            m_InvalidDraft = false;
        }
        return true;
    }

    bool DetailsPanel::OnKeyTyped(const char32_t codepoint)
    {
        if (!IsEditing())
            return false;
        // 旧的三轴输入会在提交时判为无效，避免忽略逗号后把多个数字连成一个。
        if ((codepoint >= U'0' && codepoint <= U'9') || codepoint == U'.' || codepoint == U',' || codepoint == U' ' ||
            codepoint == U'+' || codepoint == U'-' || codepoint == U'e' || codepoint == U'E')
        {
            if (m_DraftSelected)
                m_Draft.clear();
            if (m_Draft.size() < 96)
                m_Draft.push_back(static_cast<char>(codepoint));
            m_DraftSelected = false;
            m_InvalidDraft = false;
        }
        return true;
    }

    bool DetailsPanel::CommitEdit(EditorSession &session)
    {
        if (!IsEditing())
            return true;
        if (m_EditingObject != session.GetSelectedObjectID() || m_DraftSelected)
        {
            CancelEdit();
            return true;
        }

        Limen::SceneTransform transform;
        const auto property = static_cast<DetailsTransformField>(m_ActiveTransformField / kDetailsTransformAxisCount);
        const auto axis = m_ActiveTransformField % kDetailsTransformAxisCount;
        if (!session.TryGetSelectedObjectTransform(transform) ||
            !TryApplyDetailsTransformAxisInput(property, axis, m_Draft, transform) ||
            !session.CommitSelectedObjectTransform(transform))
        {
            m_InvalidDraft = true;
            return false;
        }

        CancelEdit();
        return true;
    }

    void DetailsPanel::ResetHitAreas() noexcept
    {
        m_TransformFields = {};
        m_PaintedObject = {};
    }

    void DetailsPanel::CancelEdit()
    {
        m_EditingObject = {};
        m_Draft.clear();
        m_DraftSelected = false;
        m_InvalidDraft = false;
    }
}
