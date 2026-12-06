//
// Created by chenlong on 2026/11/21.
//

#pragma once

#include "glm/mat4x4.hpp"
#include "glm/vec2.hpp"
#include "glm/vec3.hpp"

#include "Limen/Core/Core.h"
#include "Limen/Math/AxisAlignedBoundingBox.h"
#include "Limen/Scene/SceneTransform.h"
#include "Limen/Scene/SceneIdentity.h"
#include "UI/EditorUILayout.h"

namespace Limen
{
    class PerspectiveCameraController;
    class SceneRenderer;
    class Event;
    class DeltaTime;
    class Window;
}

namespace LimenEditor
{
    class EditorUIRenderer;
    class EditorSession;

    // 工具栏和视口快捷键共同控制的变换模式。
    enum class GizmoMode { Translate, Rotate, Scale };

    // 拥有场景视口的离屏渲染器和相机控制器，从 EditorSession 借用场景与选择。
    class SceneViewportPanel final
    {
    public:
        // 创建空视口，图形资源在窗口图形 Context 就绪后由 Init 创建。
        SceneViewportPanel() = default;

        // 析构由视口独占的资源。正常退出时由 EditorUILayer 先在 Context 有效期间调用 Shutdown。
        ~SceneViewportPanel();

        // 离屏渲染器和相机由当前视口独占，禁止复制构造。
        SceneViewportPanel(const SceneViewportPanel&) = delete;
        // 保持视口资源的独占所有权，禁止复制赋值。
        SceneViewportPanel& operator=(const SceneViewportPanel&) = delete;

        // 在图形 Context 有效时创建启用选中轮廓的场景渲染器和透视相机控制器。
        // 返回 true 表示渲染器和控制器已建立，失败时释放本次获得的资源。
        bool Init();
        // 释放视口拥有的相机和离屏渲染资源，在图形 Context 销毁前调用。
        void Shutdown();

        // 每帧在 UI 绘制前更新鼠标悬停和相机，根据逻辑视口与窗口像素比例调整离屏目标。
        // deltaTime 的单位为秒，centerRect 使用左上角原点的窗口逻辑坐标。
        // 从 session 借用场景与选择，拖动时通过会话提交同步渲染预览。
        void Update(
            EditorSession& session,
            const Limen::Window& window,
            const Limen::DeltaTime& deltaTime,
            const UIRect& centerRect
        );

        // 在 UI 阶段贴出场景纹理，再叠加单选对象的当前变换手柄。
        // centerRect 使用窗口逻辑坐标。session 可为空，单选信息只在本次绘制时借用。
        void Draw(
            const Limen::Window &window,
            const EditorUIRenderer &renderer,
            const UIRect &centerRect,
            const EditorSession *session
        ) const;

        // 处理相机导航输入。视口内按下右键或中键开启导航，释放右键或中键结束导航。
        // 滚轮在光标位于视口且正在导航时转给相机。返回 true 表示视口已处理该事件。
        bool OnEvent(EditorSession *session, Limen::Event &event);

        // 用逻辑窗口坐标命中当前模式的手柄。返回 true 时左键由 Gizmo 消费。
        [[nodiscard]]
        bool TryBeginTransformGizmo(
            const EditorSession& session,
            float x,
            float y
        );

        // 视口拥有当前模式。相机导航和拖动期间保持原模式。
        [[nodiscard]] GizmoMode GetGizmoMode() const noexcept { return m_GizmoMode; }
        bool TrySetGizmoMode(GizmoMode mode) noexcept;

        // 取消拖动候选；下一帧按已提交的 TRS 绘制。返回是否取消了一次拖动。
        bool CancelTransformGizmo() noexcept;

        // Details 可在同一帧借用对应对象的拖动候选。返回值在视口状态更新前有效。
        // 没有活动拖动或对象身份不同，则返回 nullptr。
        [[nodiscard]] const Limen::SceneTransform *TryGetTransformPreview(Limen::SceneObjectID object) const noexcept;

        // 用窗口逻辑坐标 x、y 构造射线，拾取最近命中的对象并更新 session 的选择。
        // toggle 为 true 时切换命中对象的选择状态，普通点击空白时清空选择。
        // 返回 true 表示拾取操作已处理，包括射线穿过空白的情况。
        bool PickAndSelect(
            EditorSession &session,
            float x,
            float y,
            bool toggle
        );

        // 根据选中对象的世界包围盒重新取景，空对象和灯光使用各自的世界原点。
        // 成功时仅调整相机位置并返回 true，失败时保留相机状态。
        [[nodiscard]] bool FrameSelection(const EditorSession &session) const;

        // 计算视口中心射线方向上的放置变换。distance 是从相机位置起算的世界距离，须为有限正值。
        // 成功时输出可用于创建对象的 SceneTransform，失败时保留 outTransform 原值。
        [[nodiscard]]
        bool TryGetPlacementTransform(
            Limen::SceneTransform &outTransform,
            float distance = 4.0f) const;

        // 从相机位置沿窗口逻辑坐标 x、y 对应的射线方向计算放置变换。
        // distance 以世界单位计，须为有限正值。距离非正或射线构造失败时保留 outTransform 并返回 false。
        [[nodiscard]]
        bool TryGetPlacementTransformAt(
            float x,
            float y,
            Limen::SceneTransform &outTransform,
            float distance = 4.0f) const;

        // 检查窗口逻辑坐标是否落在当前视口内。相机未创建时返回 false。
        [[nodiscard]]
        bool ContainsPoint(float x, float y) const noexcept;

        // 用视口相机投影世界空间 AABB，并将结果裁剪到视口。
        // 成功时写入窗口逻辑坐标下的左上角和右下角，失败时保留两个输出原值。
        [[nodiscard]]
        bool TryProjectWorldBounds(
            const Limen::AxisAlignedBoundingBox &bounds,
            glm::vec2 &outMin,
            glm::vec2 &outMax) const;

        // 清除悬停、导航和变换拖动。相机正在捕获光标时恢复光标。
        void CancelNavigation();

        // 返回场景渲染器和相机控制器是否都已建立，供每帧更新前检查资源生命周期。
        [[nodiscard]]
        bool IsReady() const noexcept
        {
            return m_Renderer && m_CameraController;
        }

    private:
        // 将窗口逻辑坐标 x、y 反投影为世界射线。
        // 默认限制在视口内。已捕获的拖动可从视口外坐标延伸射线。
        // 成功时输出近裁剪面上的起点和单位方向，失败时保留两个输出原值。
        [[nodiscard]]
        bool TryBuildWorldRay(
            float x,
            float y,
            glm::vec3 &outOrigin,
            glm::vec3 &outDirection,
            bool requireInside = true) const;

        enum class GizmoAxis { None, X, Y, Z };
        struct ProjectedGizmo;
        [[nodiscard]]
        ProjectedGizmo BuildTransformGizmo(
            const EditorSession& session, const UIRect &rect, glm::vec2 mouse
        ) const;

        struct GizmoDrag
        {
            Limen::SceneObjectID Object{};    // 无效 ID 表示当前没有拖动。
            GizmoAxis Axis = GizmoAxis::None;  // 锁定高亮，缩放时也确定要修改的局部分量。
            GizmoMode Mode = GizmoMode::Translate; // 当前是移动、旋转还是放缩
            Limen::SceneTransform Before{};  // 按下时的 TRS，作为每一次采样的基准。
            Limen::SceneTransform Preview{}; // 场景渲染和 Details 显示使用同一份拖动候选。
            glm::vec3 WorldAxis{0.0f};       // 世界方向，缩放轴由局部坐标系旋转而来。
            float HandleWorldLength = 0.0f;  // 按下时的手柄长度，作为缩放灵敏度基准。
            float StartAxisPosition = 0.0f;  // 按下时的轴参数，单位为世界单位。
            glm::vec2 StartMouse{};          // 窗口逻辑坐标，供侧视旋转使用。
            glm::vec2 ScreenTangent{};       // 按下处投影圆弧的正向切线。
            glm::vec3 LastRadial{0.0f};      // 旋转平面内上一次成功采样的单位径向。
            float RotationRadians = 0.0f;
            bool RotationUsesPlane = false;
        };

        // 从当前鼠标更新候选 TRS，求解失败时沿用最后一次有效结果。
        void UpdateTransformPreview(float x, float y);

        // 左键释放时提交一次。session 仅借用，允许为空。
        void FinishTransformGizmo(EditorSession *session);

        GizmoMode m_GizmoMode = GizmoMode::Translate;
        GizmoDrag m_GizmoDrag{};

        Limen::Scope<Limen::SceneRenderer> m_Renderer;
        Limen::Scope<Limen::PerspectiveCameraController> m_CameraController;
        UIRect m_CenterRect{};
        bool m_IsHovered = false;
        bool m_IsNavigating = false;
    };
}
