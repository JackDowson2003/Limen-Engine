#include <cmath>
#include <iostream>

#include "UI/EditorUILayout.h"

namespace
{
    bool CheckNear(const char *name, const float actual, const float expected)
    {
        constexpr float tolerance = 0.001f;
        if (std::abs(actual - expected) <= tolerance)
            return true;

        std::cerr << name << ": expected " << expected << ", got " << actual << '\n';
        return false;
    }

    bool Check(const char *name, const bool condition)
    {
        if (condition)
            return true;

        std::cerr << name << ": failed\n";
        return false;
    }
}

int main()
{
    int failures = 0;

    // 视口与抽屉共用左区，Outliner 和属性面板共用右区。
    const auto normal = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, 0.24f, true, false);
    if (!CheckNear("normal toolbar keeps commands on one row", normal.Top.Height, 62.0f))
        ++failures;
    if (!CheckNear("normal outliner width", normal.Outliner.Width, 384.0f))
        ++failures;
    if (!CheckNear("normal render viewport width", normal.Center.Width, 1216.0f))
        ++failures;
    if (!CheckNear("details shares the outliner width", normal.Inspector.Width, normal.Outliner.Width) ||
        !CheckNear("details shares the outliner column", normal.Inspector.X, normal.Outliner.X) ||
        !CheckNear("right column starts after viewport", normal.Outliner.X, normal.Center.X + normal.Center.Width))
        ++failures;
    if (!CheckNear("viewport toolbar ends at the rendered scene",
                   normal.ViewportToolbar.Y + normal.ViewportToolbar.Height, normal.Center.Y))
        ++failures;
    if (!CheckNear("content splitter touches rendered viewport",
                   normal.Center.Y + normal.Center.Height, normal.ContentSplitter.Y))
        ++failures;
    if (!CheckNear("content spans the viewport", normal.Content.Width, normal.Center.Width) ||
        !CheckNear("outliner borders the right-side splitter",
                   normal.Outliner.Y + normal.Outliner.Height, normal.DetailsSplitter.Y) ||
        !CheckNear("details starts immediately after the right-side splitter",
                   normal.DetailsSplitter.Y + normal.DetailsSplitter.Height, normal.Inspector.Y) ||
        !CheckNear("details reaches the status bar",
                   normal.Inspector.Y + normal.Inspector.Height, normal.Status.Y))
        ++failures;
    if (!CheckNear("outliner uses default right-side split ratio",
                   normal.Outliner.Height, LimenEditor::kDefaultEditorRightSplitRatio *
                   (normal.Status.Y - normal.Top.Height - normal.DetailsSplitter.Height)))
        ++failures;
    if (!CheckNear("content fills its fraction of body after divider",
                   normal.Content.Height, (normal.Status.Y - normal.Top.Height - normal.ContentSplitter.Height) * 0.24f) ||
        !CheckNear("drawer ends at the status bar", normal.Content.Y + normal.Content.Height, normal.Status.Y) ||
        !CheckNear("status bar ends at bottom edge", normal.Status.Y + normal.Status.Height, 900.0f))
        ++failures;

    // 按身份换位，完整槽位负责停靠命中，视口渲染仍扣除其工具栏。
    using LimenEditor::EditorDockPanel;
    LimenEditor::EditorDockPlacement placement;
    if (!Check("scene can swap with outliner", placement.Swap(EditorDockPanel::Scene, EditorDockPanel::Outliner)) ||
        !Check("content can swap with details", placement.Swap(EditorDockPanel::Content, EditorDockPanel::Details)) ||
        !Check("invalid drop does not rewrite placement", !placement.Swap(EditorDockPanel::Scene, EditorDockPanel::None)))
        ++failures;
    const auto rearranged = LimenEditor::CalculateEditorUILayout(
        1600.0f, 900.0f, 0.24f, true, false, LimenEditor::kDefaultEditorRightSplitRatio, placement);
    if (!Check("valid workspace exposes docking targets", rearranged.DockingEnabled) ||
        !CheckNear("moved viewport uses full target slot width", rearranged.Center.Width, normal.Outliner.Width) ||
        !CheckNear("moved viewport starts below its toolbar", rearranged.Center.Y,
                   normal.Outliner.Y + rearranged.ViewportToolbar.Height) ||
        !CheckNear("outliner moved to main area", rearranged.Outliner.Width, normal.Center.Width) ||
        !CheckNear("content moved to right lower slot", rearranged.Content.Y, normal.Inspector.Y) ||
        !CheckNear("details moved to lower main slot", rearranged.Inspector.Y, normal.Content.Y) ||
        !CheckNear("right splitter keeps its physical position", rearranged.DetailsSplitter.X, normal.DetailsSplitter.X))
        ++failures;
    if (!Check("scene toolbar is part of scene dock target",
               rearranged.FindDockPanelAt(rearranged.ViewportToolbar.X + 1.0f,
                                          rearranged.ViewportToolbar.Y + 1.0f) == EditorDockPanel::Scene) ||
        !Check("splitter never acts as drop target",
               rearranged.FindDockPanelAt(rearranged.DetailsSplitter.X + 1.0f,
                                          rearranged.DetailsSplitter.Y + 1.0f) == EditorDockPanel::None))
        ++failures;

    const auto rearrangedDrawerClosed = LimenEditor::CalculateEditorUILayout(
        1600.0f, 900.0f, 0.24f, false, false, LimenEditor::kDefaultEditorRightSplitRatio, placement);
    const auto rearrangedCompact = LimenEditor::CalculateEditorUILayout(
        540.0f, 900.0f, 0.24f, true, false, LimenEditor::kDefaultEditorRightSplitRatio, placement);
    const auto rearrangedExpanded = LimenEditor::CalculateEditorUILayout(
        1600.0f, 900.0f, 0.24f, true, true, LimenEditor::kDefaultEditorRightSplitRatio, placement);
    if (!Check("closed drawer always hides content by identity",
               rearrangedDrawerClosed.Content.Height == 0.0f) ||
        !CheckNear("other panel keeps its bottom slot when content closes",
                   rearrangedDrawerClosed.Inspector.Y, rearranged.Inspector.Y) ||
        !Check("compact layout always retains scene tools", rearrangedCompact.Center.Width == 540.0f &&
               !rearrangedCompact.DockingEnabled) ||
        !Check("expanded scene fills all slots", rearrangedExpanded.Center.Width == 1600.0f &&
               !rearrangedExpanded.DockingEnabled) ||
        !Check("temporary layouts leave chosen placement intact",
               placement[0] == EditorDockPanel::Outliner && placement[1] == EditorDockPanel::Scene))
        ++failures;

    using LimenEditor::EditorDockSizing;
    using LimenEditor::EditorDockSlot;
    using LimenEditor::EditorDockSplitter;
    // 空左列只在拖动时接受停靠，首次布局保留之前的 Scene 和抽屉尺寸。
    if (!Check("empty left edge is a drop target over the scene",
               normal.FindDockSlotAt(12.0f, 100.0f) == EditorDockSlot::LeftTop &&
               normal.FindDockPanelAt(12.0f, 100.0f) == EditorDockPanel::Scene &&
               normal.LeftColumnSplitter.Width == 0.0f))
        ++failures;

    LimenEditor::EditorDockPlacement leftPlacement;
    if (!Check("content moves from tray to an empty left slot",
               leftPlacement.Move(EditorDockPanel::Content, EditorDockSlot::LeftTop)) ||
        !Check("reject a no-op or invalid slot",
               !leftPlacement.Move(EditorDockPanel::Content, EditorDockSlot::LeftTop) &&
               !leftPlacement.Move(EditorDockPanel::Scene, EditorDockSlot::None)))
        ++failures;
    const auto contentLeft = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, true, false, {}, leftPlacement);
    if (!CheckNear("one left panel uses the full workspace height", contentLeft.Content.Height,
                   contentLeft.Status.Y - contentLeft.Top.Height) ||
        !Check("moving the only tray panel collapses that slot",
               contentLeft.ContentSplitter.Height == 0.0f &&
               contentLeft.GetDockDropRect(EditorDockSlot::Tray).Height > 0.0f) ||
        !Check("second left slot accepts a drop within the current column",
               contentLeft.FindDockSlotAt(30.0f, contentLeft.Status.Y - 20.0f) == EditorDockSlot::LeftBottom) ||
        !Check("left column separator is a resize grip, not a drop target",
               contentLeft.FindDockSplitterAt(contentLeft.LeftColumnSplitter.X + 1.0f, 100.0f) ==
                   EditorDockSplitter::LeftColumn &&
               contentLeft.FindDockSlotAt(contentLeft.LeftColumnSplitter.X + 1.0f, 100.0f) == EditorDockSlot::None))
        ++failures;

    if (!Check("details moves below content", leftPlacement.Move(EditorDockPanel::Details, EditorDockSlot::LeftBottom)))
        ++failures;
    const auto stackedLeft = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, true, false, {}, leftPlacement);
    if (!Check("two left panels get a vertical stack splitter",
               stackedLeft.LeftStackSplitter.Width > 0.0f && stackedLeft.DetailsSplitter.Width == 0.0f &&
               stackedLeft.GetDockSlotPanel(EditorDockSlot::LeftTop) == EditorDockPanel::Content &&
               stackedLeft.GetDockSlotPanel(EditorDockSlot::LeftBottom) == EditorDockPanel::Details))
        ++failures;

    auto onlySidePanels = leftPlacement;
    if (!Check("scene can move into a vacant right slot",
               onlySidePanels.Move(EditorDockPanel::Scene, EditorDockSlot::RightBottom)))
        ++failures;
    const auto emptyMain = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, true, false, {}, onlySidePanels);
    if (!Check("vacant tray overlay takes priority over the empty main slot",
               emptyMain.FindDockSlotAt(800.0f, emptyMain.Status.Y - 20.0f) == EditorDockSlot::Tray &&
               emptyMain.FindDockSlotAt(800.0f, 500.0f) == EditorDockSlot::Main))
        ++failures;

    EditorDockSizing sizing;
    LimenEditor::ResizeEditorDock(sizing, stackedLeft, EditorDockSplitter::LeftColumn,
                                 stackedLeft.LeftColumnSplitter.X, stackedLeft.LeftColumnSplitter.Y);
    if (!CheckNear("clicking a column splitter preserves automatic width", sizing.LeftColumnWidth, 0.0f))
        ++failures;
    LimenEditor::ResizeEditorDock(sizing, stackedLeft, EditorDockSplitter::LeftColumn,
                                 stackedLeft.LeftColumnSplitter.X + 100.0f, stackedLeft.LeftColumnSplitter.Y);
    auto resized = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, true, false, sizing, leftPlacement);
    if (!CheckNear("left splitter widens content", resized.Content.Width, stackedLeft.Content.Width + 100.0f) ||
        !CheckNear("left splitter shifts the scene into the remaining space", resized.Center.X,
                   stackedLeft.Center.X + 100.0f) ||
        !CheckNear("left splitter keeps the right column", resized.Outliner.Width, stackedLeft.Outliner.Width))
        ++failures;

    LimenEditor::ResizeEditorDock(sizing, resized, EditorDockSplitter::RightColumn,
                                 resized.RightColumnSplitter.X + 80.0f, resized.RightColumnSplitter.Y);
    LimenEditor::ResizeEditorDock(sizing, resized, EditorDockSplitter::LeftStack,
                                 resized.LeftStackSplitter.X, resized.LeftStackSplitter.Y - 120.0f);
    resized = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, true, false, sizing, leftPlacement);
    if (!CheckNear("right splitter changes only the requested column width", resized.Outliner.Width,
                   stackedLeft.Outliner.Width - 80.0f) ||
        !CheckNear("left stack splitter changes content height", resized.Content.Height,
                   stackedLeft.Content.Height - 120.0f) ||
        !CheckNear("right splitter preserves chosen left width", resized.Content.Width,
                   stackedLeft.Content.Width + 100.0f))
        ++failures;

    LimenEditor::ResizeEditorDock(sizing, resized, EditorDockSplitter::LeftColumn, 10000.0f, 100.0f);
    const auto clampedLeft = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, true, false, sizing, leftPlacement);
    if (!CheckNear("column resize preserves minimum scene width", clampedLeft.Center.Width, 400.0f) ||
        !CheckNear("column resize stops before compressing other column", clampedLeft.Outliner.Width, resized.Outliner.Width))
        ++failures;

    const auto noContentLeft = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, false, false, {}, leftPlacement);
    const auto compactLeft = LimenEditor::CalculateEditorUILayout(680.0f, 900.0f, true, false, {}, leftPlacement);
    const auto expandedLeft = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, true, true, {}, leftPlacement);
    if (!Check("closing left content keeps details and its column",
               noContentLeft.Content.Width == 0.0f && noContentLeft.Inspector.Width == stackedLeft.Inspector.Width &&
               noContentLeft.LeftStackSplitter.Height == 0.0f) ||
        !Check("compact layout preserves scene and suppresses temporary targets",
               compactLeft.Center.Width >= 400.0f && !compactLeft.DockingEnabled) ||
        !Check("expand does not rewrite stored left placements",
               expandedLeft.Center.Width == 1600.0f && leftPlacement[4] == EditorDockPanel::Content &&
               leftPlacement[5] == EditorDockPanel::Details))
        ++failures;

    EditorDockSizing verticalSizing;
    LimenEditor::ResizeEditorDock(verticalSizing, normal, EditorDockSplitter::RightStack,
                                 normal.DetailsSplitter.X, normal.DetailsSplitter.Y + 40.0f);
    LimenEditor::ResizeEditorDock(verticalSizing, normal, EditorDockSplitter::Tray,
                                 normal.ContentSplitter.X, normal.ContentSplitter.Y - 30.0f);
    const auto tallerSlots = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, true, false, verticalSizing);
    if (!CheckNear("right stack follows the dragged Y", tallerSlots.DetailsSplitter.Y, normal.DetailsSplitter.Y + 40.0f) ||
        !CheckNear("tray divider grows the bottom slot", tallerSlots.Content.Height, normal.Content.Height + 30.0f))
        ++failures;

    LimenEditor::EditorDockPlacement sceneInTray;
    if (!Check("scene can move to tray", sceneInTray.Swap(EditorDockPanel::Scene, EditorDockPanel::Content)))
        ++failures;
    const auto compactWithHiddenTray = LimenEditor::CalculateEditorUILayout(
        1600.0f, 390.0f, 0.24f, true, false, LimenEditor::kDefaultEditorRightSplitRatio, sceneInTray);
    if (!Check("when tray collapses vertically scene falls back to main", compactWithHiddenTray.Center.Height > 150.0f &&
               !compactWithHiddenTray.DockingEnabled))
        ++failures;

    const auto hidden = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, 0.24f, false, false);
    if (!Check("closing the drawer clears both geometry and hit area",
               hidden.Content.Height == 0.0f && hidden.ContentSplitter.Height == 0.0f) ||
        !CheckNear("the scene takes space returned by the drawer",
                   hidden.Center.Height, normal.Center.Height + normal.Content.Height + normal.ContentSplitter.Height) ||
        !CheckNear("closing drawer preserves right-side splitter position",
                   hidden.DetailsSplitter.Y, normal.DetailsSplitter.Y))
        ++failures;

    const auto expanded = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, 0.24f, true, true);
    if (!Check("expanded viewport clears other panel hit areas",
               expanded.Outliner.Width == 0.0f && expanded.Inspector.Width == 0.0f &&
               expanded.DetailsSplitter.Height == 0.0f &&
               expanded.Content.Height == 0.0f && expanded.ContentSplitter.Height == 0.0f) ||
        !CheckNear("expanded scene fills window width", expanded.Center.Width, 1600.0f) ||
        !CheckNear("expanded mode still provides toolbar and status",
                   expanded.Center.Y + expanded.Center.Height, expanded.Status.Y) ||
        !Check("expanded toolbar stays visible", expanded.ViewportToolbar.Height > 0.0f))
        ++failures;

    // 更大的窗口优先把额外宽度交给视口。
    const auto enlarged = LimenEditor::CalculateEditorUILayout(3200.0f, 1800.0f, 0.24f, true, false);
    if (!CheckNear("enlarged right column respects its maximum width", enlarged.Outliner.Width, 405.0f) ||
        !CheckNear("enlarged viewport takes remaining width", enlarged.Center.Width, 2795.0f))
        ++failures;
    if (!CheckNear("enlarged bottom edge",
                   enlarged.Status.Y + enlarged.Status.Height, 1800.0f))
        ++failures;

    // 拖到两端也会给资源和实际场景留出可用空间。
    const auto smallDrawer = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, -1.0f, true, false);
    const auto largeDrawer = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, 4.0f, true, false);
    if (!CheckNear("normal window clamps drawer to its minimum height", smallDrawer.Content.Height, 125.0f) ||
        !Check("large drawer preserves enough scene height", largeDrawer.Center.Height >= 150.0f))
        ++failures;

    const auto tallOutliner = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, 0.24f, true, false, 0.72f);
    const auto smallestOutliner = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, 0.24f, true, false, -1.0f);
    const auto smallestDetails = LimenEditor::CalculateEditorUILayout(1600.0f, 900.0f, 0.24f, true, false, 4.0f);
    if (!Check("changing split ratio moves right-side splitter", tallOutliner.DetailsSplitter.Y > normal.DetailsSplitter.Y) ||
        !CheckNear("resizing right panels preserves viewport height", tallOutliner.Center.Height, normal.Center.Height) ||
        !CheckNear("resizing right panels preserves drawer height", tallOutliner.Content.Height, normal.Content.Height) ||
        !CheckNear("outliner keeps a usable height", smallestOutliner.Outliner.Height, 78.0f) ||
        !CheckNear("details keeps a usable height", smallestDetails.Inspector.Height, 78.0f))
        ++failures;

    const auto shortWindow = LimenEditor::CalculateEditorUILayout(800.0f, 130.0f, 0.5f, true, false);
    if (!Check("short window hides drawer and viewport tools before sharing the canvas",
               shortWindow.Content.Height == 0.0f && shortWindow.ContentSplitter.Height == 0.0f &&
               shortWindow.DetailsSplitter.Height == 0.0f && shortWindow.Outliner.Width == 0.0f &&
               shortWindow.ViewportToolbar.Height == 0.0f && shortWindow.Center.Height > 0.0f) ||
        !CheckNear("short window keeps the viewport within its bounds",
                   shortWindow.Center.Y + shortWindow.Center.Height, shortWindow.Status.Y))
        ++failures;

    const auto shallowDrawer = LimenEditor::CalculateEditorUILayout(1600.0f, 390.0f, 0.24f, true, false);
    if (!Check("drawer is omitted when its asset cards would be unusable",
               shallowDrawer.Content.Height == 0.0f && shallowDrawer.Center.Height > 150.0f))
        ++failures;

    const auto narrowWindow = LimenEditor::CalculateEditorUILayout(600.0f, 900.0f, 0.24f, true, false);
    const auto tinyWindow = LimenEditor::CalculateEditorUILayout(540.0f, 900.0f, 0.24f, true, false);
    if (!CheckNear("narrow toolbar reserves a second command row", narrowWindow.Top.Height, 92.0f) ||
        !CheckNear("narrow window protects scene width", narrowWindow.Center.Width, 400.0f) ||
        !CheckNear("very narrow window lets right panels collapse", tinyWindow.Center.Width, 540.0f) ||
        !Check("right-hand splitter hides alongside right panels", tinyWindow.DetailsSplitter.Height == 0.0f))
        ++failures;

    const auto minimized = LimenEditor::CalculateEditorUILayout(800.0f, 0.0f, 0.24f, true, false);
    if (!Check("minimized layout has no active panel geometry",
               !minimized.ContentSplitter.Contains(100.0f, 100.0f) && minimized.Status.Height == 0.0f))
        ++failures;
    if (!Check("splitter includes top-left edge",
               normal.ContentSplitter.Contains(normal.ContentSplitter.X, normal.ContentSplitter.Y)))
        ++failures;
    if (!Check("splitter excludes bottom edge",
               !normal.ContentSplitter.Contains(normal.ContentSplitter.X,
                                                normal.ContentSplitter.Y + normal.ContentSplitter.Height)))
        ++failures;

    // 视口像素尺寸：逻辑矩形按帧缓冲/逻辑比例换算，且至少 1×1。
    const auto scaled = LimenEditor::CalculateViewportPixelSize(
        1600.0f, 900.0f, normal.Center, 3200, 1800);
    if (!Check("viewport width maps with 2x framebuffer scale", scaled.Width == 2432))
        ++failures;
    if (!Check("viewport height maps with 2x framebuffer scale", scaled.Height == 1152))
        ++failures;

    const auto identity = LimenEditor::CalculateViewportPixelSize(
        1600.0f, 900.0f, normal.Center, 1600, 900);
    if (!Check("viewport identity scale keeps logical size",
               identity.Width == 1216 && identity.Height == 576))
        ++failures;

    const auto tiny = LimenEditor::CalculateViewportPixelSize(
        1600.0f, 900.0f, {0.0f, 128.0f, 0.2f, 0.2f}, 1600, 900);
    if (!Check("tiny logical rect clamps to at least 1x1",
               tiny.Width == 1 && tiny.Height == 1))
        ++failures;

    const auto invalid = LimenEditor::CalculateViewportPixelSize(
        0.0f, 900.0f, normal.Center, 1600, 900);
    if (!Check("zero logical window returns 1x1",
               invalid.Width == 1 && invalid.Height == 1))
        ++failures;

    // 列表行命中：首行、行边界、末行外与非法行高。
    if (!Check("row above list returns -1",
               LimenEditor::FindListRowAt(100.0f, 20.0f, 99.0f, 3) == -1))
        ++failures;
    if (!Check("first row starts at firstRowY",
               LimenEditor::FindListRowAt(100.0f, 20.0f, 100.0f, 3) == 0))
        ++failures;
    if (!Check("row inside first slot",
               LimenEditor::FindListRowAt(100.0f, 20.0f, 110.0f, 3) == 0))
        ++failures;
    if (!Check("boundary starts next row",
               LimenEditor::FindListRowAt(100.0f, 20.0f, 120.0f, 3) == 1))
        ++failures;
    if (!Check("last row is reachable",
               LimenEditor::FindListRowAt(100.0f, 20.0f, 150.0f, 3) == 2))
        ++failures;
    if (!Check("row below list returns -1",
               LimenEditor::FindListRowAt(100.0f, 20.0f, 160.0f, 3) == -1))
        ++failures;
    if (!Check("zero row height returns -1",
               LimenEditor::FindListRowAt(100.0f, 0.0f, 110.0f, 3) == -1))
        ++failures;
    if (!Check("zero row count returns -1",
               LimenEditor::FindListRowAt(100.0f, 20.0f, 110.0f, 0) == -1))
        ++failures;

    // Shift 范围选择：使用 Outliner 的行顺序，不依赖选择集合内部顺序。
    const Limen::SceneObjectID idA{1, 1};
    const Limen::SceneObjectID idB{2, 2};
    const Limen::SceneObjectID idC{3, 3};
    const Limen::SceneObjectID idMissing{99, 99};

    Limen::LArray<Limen::SceneObjectID> rows;
    rows.push_back(idA);
    rows.push_back(idB);
    rows.push_back(idC);

    const auto forwardRange =
        LimenEditor::BuildSelectionRange(rows, idA, idC);
    if (!Check("range selects anchor through target",
               forwardRange.getSize() == 3 &&
               forwardRange[0] == idA &&
               forwardRange[1] == idB &&
               forwardRange[2] == idC))
        ++failures;

    const auto reverseRange =
        LimenEditor::BuildSelectionRange(rows, idC, idA);
    if (!Check("reverse range has same normalized order",
               reverseRange.getSize() == 3 &&
               reverseRange[0] == idA &&
               reverseRange[1] == idB &&
               reverseRange[2] == idC))
        ++failures;

    const auto singleRange =
        LimenEditor::BuildSelectionRange(rows, idB, idB);
    if (!Check("same anchor and target selects one row",
               singleRange.getSize() == 1 && singleRange[0] == idB))
        ++failures;

    const auto missingAnchorRange =
        LimenEditor::BuildSelectionRange(rows, idMissing, idB);
    if (!Check("missing anchor falls back to target only",
               missingAnchorRange.getSize() == 1 &&
               missingAnchorRange[0] == idB))
        ++failures;

    const auto missingTargetRange =
        LimenEditor::BuildSelectionRange(rows, idB, idMissing);
    if (!Check("missing target yields empty range",
               missingTargetRange.getSize() == 0))
        ++failures;

    return failures == 0 ? 0 : 1;
}
