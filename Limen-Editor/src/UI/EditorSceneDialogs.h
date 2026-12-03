#pragma once

#include <filesystem>
#include <functional>

namespace LimenEditor
{
    enum class EditorSceneDialogResult
    {
        Accepted,
        Cancelled,
        Unavailable
    };

    // 由 Editor 主线程在窗口事件轮询结束后调用。只有 Accepted 会改写 outPath。
    [[nodiscard]] EditorSceneDialogResult ChooseSceneToOpen(
        const std::filesystem::path &initialDirectory,
        std::filesystem::path &outPath);

    [[nodiscard]] EditorSceneDialogResult ChooseSceneToSave(
        const std::filesystem::path &initialDirectory,
        const std::filesystem::path &suggestedFileName,
        std::filesystem::path &outPath);

    enum class EditorUnsavedSceneAction
    {
        Save,
        Discard,
        Cancel
    };

    [[nodiscard]] EditorUnsavedSceneAction ConfirmUnsavedScene();

    // 将关闭请求交给原生主线程事件循环，等待窗口回调返回后再弹出确认框。
    void DeferEditorCloseRequest(std::function<void()> request);
    void CancelDeferredEditorCloseRequest();
}
