#include "UI/EditorUILayout.h"

#include <algorithm>
#include <cmath>

namespace LimenEditor
{
    namespace
    {
        constexpr std::size_t SlotIndex(const EditorDockSlot slot) noexcept
        {
            return static_cast<std::size_t>(slot);
        }

        constexpr std::size_t kDockSlotCount = SlotIndex(EditorDockSlot::None);
        constexpr float kMinMainWidth = 400.0f;
        constexpr float kMinColumnWidth = 160.0f;
        constexpr float kMinPanelHeight = 78.0f;
        constexpr float kColumnSplitterWidth = 6.0f;
        constexpr float kHorizontalSplitterHeight = 4.0f;
        constexpr float kEmptyDropZoneSize = 72.0f;

        bool HasArea(const UIRect &rect) noexcept
        {
            return rect.Width > 0.0f && rect.Height > 0.0f;
        }

        float GetRatio(const float ratio, const float fallback) noexcept
        {
            return std::isfinite(ratio) ? std::clamp(ratio, 0.0f, 1.0f) : fallback;
        }

        float GetColumnWidth(const float requested, const float automaticWidth, const float available) noexcept
        {
            const float preferred = std::isfinite(requested) && requested > 0.0f ? requested : automaticWidth;
            return std::clamp(preferred, kMinColumnWidth, std::max(kMinColumnWidth, available));
        }
    }

    bool EditorDockPlacement::Swap(const EditorDockPanel source, const EditorDockPanel target) noexcept
    {
        if (target == EditorDockPanel::None)
            return false;

        for (const auto slot : kEditorDockSlots)
            if (m_Panels[SlotIndex(slot)] == target)
                return Move(source, slot);
        return false;
    }

    bool EditorDockPlacement::Move(const EditorDockPanel panel, const EditorDockSlot target) noexcept
    {
        const auto destination = SlotIndex(target);
        if (panel == EditorDockPanel::None || destination >= kDockSlotCount || m_Panels[destination] == panel)
            return false;

        for (auto &placedPanel : m_Panels)
        {
            if (placedPanel == panel)
            {
                std::swap(placedPanel, m_Panels[destination]);
                return true;
            }
        }
        return false;
    }

    UIRect EditorUILayoutResult::GetDockPanelRect(const EditorDockPanel panel) const noexcept
    {
        switch (panel)
        {
            case EditorDockPanel::Scene:
                return {ViewportToolbar.X, ViewportToolbar.Y, Center.Width,
                        Center.Height + ViewportToolbar.Height};
            case EditorDockPanel::Outliner: return Outliner;
            case EditorDockPanel::Details: return Inspector;
            case EditorDockPanel::Content: return Content;
            case EditorDockPanel::None: return {};
        }
        return {};
    }

    EditorDockPanel EditorUILayoutResult::FindDockPanelAt(const float x, const float y) const noexcept
    {
        for (const auto panel : kEditorDockPanels)
            if (GetDockPanelRect(panel).Contains(x, y))
                return panel;
        return EditorDockPanel::None;
    }

    UIRect EditorUILayoutResult::GetDockDropRect(const EditorDockSlot slot) const noexcept
    {
        const auto index = SlotIndex(slot);
        return DockingEnabled && index < kDockSlotCount ? m_DockDropRects[index] : UIRect{};
    }

    EditorDockPanel EditorUILayoutResult::GetDockSlotPanel(const EditorDockSlot slot) const noexcept
    {
        const auto index = SlotIndex(slot);
        return index < kDockSlotCount ? m_DockSlotPanels[index] : EditorDockPanel::None;
    }

    EditorDockSlot EditorUILayoutResult::FindDockSlotAt(const float x, const float y) const noexcept
    {
        if (!DockingEnabled || FindDockSplitterAt(x, y) != EditorDockSplitter::None)
            return EditorDockSlot::None;

        // 空侧栏和底槽覆盖边缘，应先于它们下面的主槽命中，即使主槽也为空。
        for (const auto slot : kEditorDockSlots)
            if (slot != EditorDockSlot::Main && GetDockSlotPanel(slot) == EditorDockPanel::None &&
                GetDockDropRect(slot).Contains(x, y))
                return slot;
        for (const auto slot : kEditorDockSlots)
            if (GetDockDropRect(slot).Contains(x, y))
                return slot;
        return EditorDockSlot::None;
    }

    UIRect EditorUILayoutResult::GetDockSplitterRect(const EditorDockSplitter splitter) const noexcept
    {
        switch (splitter)
        {
            case EditorDockSplitter::LeftColumn: return LeftColumnSplitter;
            case EditorDockSplitter::RightColumn: return RightColumnSplitter;
            case EditorDockSplitter::LeftStack: return LeftStackSplitter;
            case EditorDockSplitter::RightStack: return DetailsSplitter;
            case EditorDockSplitter::Tray: return ContentSplitter;
            case EditorDockSplitter::None: return {};
        }
        return {};
    }

    EditorDockSplitter EditorUILayoutResult::FindDockSplitterAt(const float x, const float y) const noexcept
    {
        for (const auto splitter : kEditorDockSplitters)
            if (GetDockSplitterRect(splitter).Contains(x, y))
                return splitter;
        return EditorDockSplitter::None;
    }

    EditorUILayoutResult CalculateEditorUILayout(
        const float logicalWidth, const float logicalHeight, const bool showContent, const bool viewportExpanded,
        const EditorDockSizing &sizing, const EditorDockPlacement &placement)
    {
        EditorUILayoutResult result{};
        if (!std::isfinite(logicalWidth) || !std::isfinite(logicalHeight) ||
            logicalWidth <= 0.0f || logicalHeight <= 0.0f)
            return result;

        constexpr float kCompactTopHeight = 62.0f;
        constexpr float kStackedTopHeight = 92.0f;
        constexpr float kStatusHeight = 30.0f;
        constexpr float kViewportToolbarHeight = 35.0f;
        constexpr float kMinViewportHeightWithToolbar = 32.0f;

        const float preferredTopHeight = logicalWidth >= kEditorWideToolbarWidth
            ? kCompactTopHeight : kStackedTopHeight;
        const float statusHeight = std::min(kStatusHeight, logicalHeight);
        const float statusY = logicalHeight - statusHeight;
        const float topHeight = std::min(preferredTopHeight, statusY);
        result.Top = {0.0f, 0.0f, logicalWidth, topHeight};
        result.Status = {0.0f, statusY, logicalWidth, statusHeight};

        const float bodyHeight = statusY - topHeight;
        if (bodyHeight <= 0.0f)
            return result;

        constexpr auto main = SlotIndex(EditorDockSlot::Main);
        constexpr auto tray = SlotIndex(EditorDockSlot::Tray);
        constexpr auto leftTop = SlotIndex(EditorDockSlot::LeftTop);
        constexpr auto leftBottom = SlotIndex(EditorDockSlot::LeftBottom);
        constexpr auto rightTop = SlotIndex(EditorDockSlot::RightTop);
        constexpr auto rightBottom = SlotIndex(EditorDockSlot::RightBottom);

        EditorDockPanel panels[kDockSlotCount]{};
        const auto assignVisiblePanels = [&](const EditorDockPlacement &positions)
        {
            for (const auto slot : kEditorDockSlots)
            {
                const auto index = SlotIndex(slot);
                const auto panel = positions[index];
                // Content Drawer 按面板身份控制显示，其他面板保持在各自的槽位。
                panels[index] = !showContent && panel == EditorDockPanel::Content ? EditorDockPanel::None : panel;
            }
        };
        const auto hasPanel = [&](const std::size_t index) { return panels[index] != EditorDockPanel::None; };
        assignVisiblePanels(placement);

        // 没有足够宽度展示自定义布局时，临时恢复默认槽位，避免丢失 Scene。
        // 只改变本次计算的结果，窗口放大后继续使用原来的排列和尺寸。
        const float sideBudget = logicalWidth - kMinMainWidth;
        const bool fitsColumn = sideBudget >= kMinColumnWidth &&
            bodyHeight >= 2.0f * kMinPanelHeight + kHorizontalSplitterHeight;
        const bool fitsTwoColumns = sideBudget >= 2.0f * kMinColumnWidth;
        const bool leftPlaced = hasPanel(leftTop) || hasPanel(leftBottom);
        const bool rightPlaced = hasPanel(rightTop) || hasPanel(rightBottom);
        const bool useCompactPlacement = viewportExpanded || !fitsColumn ||
            (leftPlaced && rightPlaced && !fitsTwoColumns);
        if (useCompactPlacement)
            assignVisiblePanels(EditorDockPlacement{});

        if (viewportExpanded)
            for (std::size_t index = 1; index < kDockSlotCount; ++index)
                panels[index] = EditorDockPanel::None;

        const bool showLeft = fitsColumn && !viewportExpanded && (hasPanel(leftTop) || hasPanel(leftBottom));
        const bool showRight = fitsColumn && !viewportExpanded && (hasPanel(rightTop) || hasPanel(rightBottom));
        const float autoLeftWidth = std::clamp(logicalWidth * 0.20f, 218.0f, 340.0f);
        const float autoRightWidth = std::clamp(logicalWidth * 0.24f, 270.0f, 405.0f);
        const float leftWidth = showLeft
            ? GetColumnWidth(sizing.LeftColumnWidth, autoLeftWidth, sideBudget - (showRight ? kMinColumnWidth : 0.0f))
            : 0.0f;
        const float rightWidth = showRight
            ? GetColumnWidth(sizing.RightColumnWidth, autoRightWidth, sideBudget - leftWidth) : 0.0f;
        const float rightX = logicalWidth - rightWidth;
        const float mainWidth = rightX - leftWidth;

        // 物理分隔条独立于面板身份，左右列各有自己的宽度和上下比例。
        UIRect slots[kDockSlotCount]{};
        const auto layoutColumn = [&](const std::size_t upper, const std::size_t lower, const float x,
                                      const float width, const float ratio, UIRect &splitter)
        {
            if (hasPanel(upper) && hasPanel(lower))
            {
                const float availableHeight = bodyHeight - kHorizontalSplitterHeight;
                const float upperHeight = std::clamp(availableHeight * ratio, kMinPanelHeight,
                                                     availableHeight - kMinPanelHeight);
                const float splitterY = topHeight + upperHeight;
                slots[upper] = {x, topHeight, width, upperHeight};
                splitter = {x, splitterY, width, kHorizontalSplitterHeight};
                slots[lower] = {x, splitterY + kHorizontalSplitterHeight, width, availableHeight - upperHeight};
                return;
            }
            slots[hasPanel(upper) ? upper : lower] = {x, topHeight, width, bodyHeight};
        };

        if (showLeft)
        {
            layoutColumn(leftTop, leftBottom, 0.0f, leftWidth, GetRatio(sizing.LeftSplitRatio, 0.5f),
                         result.LeftStackSplitter);
            result.LeftColumnSplitter = {leftWidth - kColumnSplitterWidth * 0.5f, topHeight,
                                         kColumnSplitterWidth, bodyHeight};
        }
        if (showRight)
        {
            layoutColumn(rightTop, rightBottom, rightX, rightWidth,
                         GetRatio(sizing.RightSplitRatio, kDefaultEditorRightSplitRatio), result.DetailsSplitter);
            result.RightColumnSplitter = {rightX - kColumnSplitterWidth * 0.5f, topHeight,
                                          kColumnSplitterWidth, bodyHeight};
        }

        constexpr float kMinTrayHeight = 112.0f;
        constexpr float kPreferredMinTrayHeight = 125.0f;
        constexpr float kMinMainHeightWithTray = 150.0f + kViewportToolbarHeight;
        constexpr float kMaxTrayRatio = 0.55f;
        const float availableStackHeight = bodyHeight - kHorizontalSplitterHeight;
        const float maxTrayHeight = std::min(availableStackHeight - kMinMainHeightWithTray,
                                             availableStackHeight * kMaxTrayRatio);
        const bool fitsTray = maxTrayHeight >= kMinTrayHeight && !viewportExpanded;
        const bool showTray = fitsTray && hasPanel(tray);
        const bool sceneNeedsFallback = !showTray && panels[tray] == EditorDockPanel::Scene;
        float mainBottom = statusY;
        if (showTray)
        {
            const float height = std::clamp(availableStackHeight * GetRatio(sizing.ContentHeightRatio, 0.24f),
                                            std::min(kPreferredMinTrayHeight, maxTrayHeight), maxTrayHeight);
            const float y = statusY - height;
            mainBottom = y - kHorizontalSplitterHeight;
            result.ContentSplitter = {leftWidth, mainBottom, mainWidth, kHorizontalSplitterHeight};
            slots[tray] = {leftWidth, y, mainWidth, height};
        }
        else if (sceneNeedsFallback)
        {
            // 底槽在矮窗口收起时，Scene 临时回到仍可绘制的主槽。
            std::swap(panels[main], panels[tray]);
        }

        slots[main] = {leftWidth, topHeight, mainWidth, mainBottom - topHeight};
        result.DockingEnabled = !useCompactPlacement && !sceneNeedsFallback && (fitsTray || !hasPanel(tray));

        for (std::size_t index = 0; index < kDockSlotCount; ++index)
        {
            const UIRect &rect = slots[index];
            if (!HasArea(rect))
                continue;

            result.m_DockDropRects[index] = rect;
            result.m_DockSlotPanels[index] = panels[index];
            switch (panels[index])
            {
                case EditorDockPanel::Scene:
                {
                    const float toolbarHeight = rect.Height >= kViewportToolbarHeight + kMinViewportHeightWithToolbar
                        ? kViewportToolbarHeight : 0.0f;
                    result.ViewportToolbar = {rect.X, rect.Y, rect.Width, toolbarHeight};
                    result.Center = {rect.X, rect.Y + toolbarHeight, rect.Width, rect.Height - toolbarHeight};
                    break;
                }
                case EditorDockPanel::Outliner: result.Outliner = rect; break;
                case EditorDockPanel::Details: result.Inspector = rect; break;
                case EditorDockPanel::Content: result.Content = rect; break;
                case EditorDockPanel::None: break;
            }
        }

        if (!result.DockingEnabled)
            return result;

        // 空的列不占宽度。拖动时在窗口边缘提供上下两块目标，成功放下后展开列。
        const auto addColumnDropTargets = [&](const std::size_t upper, const std::size_t lower,
                                               const float x, const float width, const bool shown,
                                               const bool canOpen)
        {
            if (shown)
            {
                const float edgeHeight = std::min(kEmptyDropZoneSize, bodyHeight * 0.5f);
                if (!hasPanel(upper))
                    result.m_DockDropRects[upper] = {x, topHeight, width, edgeHeight};
                if (!hasPanel(lower))
                    result.m_DockDropRects[lower] = {x, statusY - edgeHeight, width, edgeHeight};
            }
            else if (canOpen)
            {
                const float half = bodyHeight * 0.5f;
                result.m_DockDropRects[upper] = {x, topHeight, width, half};
                result.m_DockDropRects[lower] = {x, topHeight + half, width, bodyHeight - half};
            }
        };
        addColumnDropTargets(leftTop, leftBottom, 0.0f, showLeft ? leftWidth : kEmptyDropZoneSize,
                             showLeft, !showRight || fitsTwoColumns);
        addColumnDropTargets(rightTop, rightBottom, showRight ? rightX : logicalWidth - kEmptyDropZoneSize,
                             showRight ? rightWidth : kEmptyDropZoneSize, showRight, !showLeft || fitsTwoColumns);
        if (fitsTray && !showTray)
        {
            const float edgeInset = std::min(kEmptyDropZoneSize, mainWidth * 0.20f);
            result.m_DockDropRects[tray] = {leftWidth + edgeInset, statusY - kEmptyDropZoneSize,
                                          mainWidth - 2.0f * edgeInset, kEmptyDropZoneSize};
        }
        return result;
    }

    EditorUILayoutResult CalculateEditorUILayout(
        const float logicalWidth, const float logicalHeight, const float contentHeightRatio,
        const bool showContent, const bool viewportExpanded, const float rightSplitRatio,
        const EditorDockPlacement &placement)
    {
        return CalculateEditorUILayout(logicalWidth, logicalHeight, showContent, viewportExpanded,
                                       {.ContentHeightRatio = contentHeightRatio, .RightSplitRatio = rightSplitRatio},
                                       placement);
    }

    void ResizeEditorDock(EditorDockSizing &sizing, const EditorUILayoutResult &layout,
                          const EditorDockSplitter splitter, const float x, const float y) noexcept
    {
        const auto rect = layout.GetDockSplitterRect(splitter);
        if (!HasArea(rect))
            return;

        if (splitter == EditorDockSplitter::LeftColumn || splitter == EditorDockSplitter::RightColumn)
        {
            // 分隔条以边界为中心，左上角加半条宽度才是实际的新边界。
            if (!std::isfinite(x) || std::abs(x - rect.X) < 1.0e-4f)
                return;
            const bool left = splitter == EditorDockSplitter::LeftColumn;
            const auto oppositeRect = left ? layout.RightColumnSplitter : layout.LeftColumnSplitter;
            const float totalWidth = layout.Status.Width;
            const float oppositeWidth = !HasArea(oppositeRect) ? 0.0f
                : left ? totalWidth - (oppositeRect.X + oppositeRect.Width * 0.5f)
                       : oppositeRect.X + oppositeRect.Width * 0.5f;
            const float requestedBoundary = x + rect.Width * 0.5f;
            const float availableWidth = std::max(kMinColumnWidth, totalWidth - kMinMainWidth - oppositeWidth);
            const float width = std::clamp(left ? requestedBoundary : totalWidth - requestedBoundary,
                                           kMinColumnWidth, availableWidth);
            if (left)
                sizing.LeftColumnWidth = width;
            else
                sizing.RightColumnWidth = width;
            return;
        }

        const float available = layout.Status.Y - layout.Top.Height - rect.Height;
        if (!std::isfinite(y) || std::abs(y - rect.Y) < 1.0e-4f || available <= 0.0f)
            return;

        // 上下槽位的比例从顶栏往下量，底槽的高度从状态栏往上量。
        if (splitter == EditorDockSplitter::LeftStack)
            sizing.LeftSplitRatio = std::clamp((y - layout.Top.Height) / available, 0.0f, 1.0f);
        else if (splitter == EditorDockSplitter::RightStack)
            sizing.RightSplitRatio = std::clamp((y - layout.Top.Height) / available, 0.0f, 1.0f);
        else if (splitter == EditorDockSplitter::Tray)
            sizing.ContentHeightRatio = std::clamp((layout.Status.Y - y - rect.Height) / available, 0.0f, 1.0f);
    }

    ViewportPixelSize CalculateViewportPixelSize(
        const float logicalWindowWidth,
        const float logicalWindowHeight,
        const UIRect &logicalRect,
        const uint32_t framebufferWidth,
        const uint32_t framebufferHeight)
    {
        ViewportPixelSize res{};

        // 任一输入无效时返回最小 1x1, 避免视口尺寸为0
        if (logicalWindowWidth <= 0.0f || logicalWindowHeight <= 0.0f ||
            framebufferWidth == 0 || framebufferHeight == 0 ||
            logicalRect.Width <= 0.0f || logicalRect.Height <= 0.0f
        )
        {
            return res;
        }

        const float scaleX = static_cast<float>(framebufferWidth) / logicalWindowWidth;
        const float scaleY = static_cast<float>(framebufferHeight) / logicalWindowHeight;

        const long width = std::lround(logicalRect.Width * scaleX);
        const long height = std::lround(logicalRect.Height * scaleY);

        res.Width = static_cast<uint32_t>(std::max(1L, width));
        res.Height = static_cast<uint32_t>(std::max(1L, height));
        return res;
    }

    int FindListRowAt(const float firstRowY, const float rowHeight, const float mouseY,
                      const uint32_t rowCount) noexcept
    {
        if (rowHeight <= 0.0f || rowCount == 0 || mouseY < firstRowY)
            return -1;

        const int row = static_cast<int>((mouseY - firstRowY) / rowHeight);
        return row >= 0 && row < static_cast<int>(rowCount) ? row : -1;
    }

    Limen::LArray<Limen::SceneObjectID> BuildSelectionRange(
        const Limen::LArray<Limen::SceneObjectID> &orderedRows,
        const Limen::SceneObjectID anchor,
        const Limen::SceneObjectID target)
    {
        Limen::LArray<Limen::SceneObjectID> result;

        // anchor 是上一次普通点击/增选的行；target 是本次 Shift+点击的行。
        // 两者都必须在当前 Outliner 行顺序中存在，范围才有效。
        int anchorIndex = -1;
        int targetIndex = -1;

        for (uint32_t i = 0; i < orderedRows.getSize(); ++i)
        {
            if (orderedRows[i] == anchor)
                anchorIndex = static_cast<int>(i);
            if (orderedRows[i] == target)
                targetIndex = static_cast<int>(i);
        }

        // 目标行都不存在时没有可选范围。
        if (targetIndex < 0)
            return result;

        // 锚点失效（例如对象刚被删除）时退化为只选当前行。
        if (anchorIndex < 0)
        {
            result.push_back(target);
            return result;
        }

        // 无论向上还是向下拖选，结果都按 Outliner 行顺序从前往后返回。
        const int first = std::min(anchorIndex, targetIndex);
        const int last = std::max(anchorIndex, targetIndex);
        for (int i = first; i <= last; ++i)
            result.push_back(orderedRows[static_cast<uint32_t>(i)]);

        return result;
    }
}
