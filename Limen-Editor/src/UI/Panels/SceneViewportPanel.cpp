//
// Created by chenlong on 2026/11/21.
//

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <glm/matrix.hpp>
#include <glm/geometric.hpp>

#include "SceneViewportPanel.h"


#include "Limen/Application/Window.h"
#include "Limen/Events/MouseEvent.h"
#include "Limen/Input/Input.h"
#include "Limen/Renderer/Mesh.h"
#include "Limen/Renderer/PerspectiveCameraController.h"
#include "Limen/Scene/SceneRenderer.h"
#include "Project/EditorSession.h"
#include "Render/EditorUIRenderer.h"
#include "UI/EditorTransformGizmo.h"
#include "UI/EditorViewportProjection.h"


namespace LimenEditor
{
    namespace
    {
        constexpr float kViewportNearPlane = 0.1f;
        constexpr float kViewportFarPlane = 100.0f;
        constexpr float kAxisHandleLength = 76.0f; // 逻辑窗口单位，按视点深度换算到世界空间。
        constexpr float kRotationHandleRadius = 58.0f;
        constexpr float kMinimumProjectedAxisLength = 8.0f;
        constexpr float kGizmoHitRadius = 7.5f; // 包住 10×10 方形端点的四角。
        constexpr std::size_t kGizmoRingSegments = 40;
    }

    SceneViewportPanel::~SceneViewportPanel() = default;

    bool SceneViewportPanel::Init()
    {
        Limen::SceneRendererSpecification spec;
        spec.Width = 1;
        spec.Height = 1;
        spec.ClearColor = {0.0075f, 0.0105f, 0.0145f, 1.0f};
        spec.DebugName = "Editor Scene Viewport";
        spec.EnableSelectionOutline = true;

        m_Renderer = Limen::CreateScope<Limen::SceneRenderer>(spec);
        m_CameraController = Limen::CreateScope<
            Limen::PerspectiveCameraController>(45.0f, 1.0f, kViewportNearPlane, kViewportFarPlane);

        if (!m_Renderer || !m_CameraController)
        {
            LM_CORE_ERROR(
                "[SceneViewportPanel::Init]: Error, SceneRender or PerspectiveCameraController creating failed");
            Shutdown();
            return false;
        }
        // 初始相机放在立方体前方，保证新建对象可见。
        m_CameraController->GetCamera().SetPosition({0.0f, 0.0f, 4.0f});
        return true;
    }

    void SceneViewportPanel::Shutdown()
    {
        m_GizmoDrag = {};
        m_CameraController.reset();
        m_Renderer.reset();
    }

    void SceneViewportPanel::Update(
        EditorSession &session,
        const Limen::Window &window,
        const Limen::DeltaTime &deltaTime,
        const UIRect &centerRect)
    {
        if (!m_Renderer || !m_CameraController)
        {
            LM_CORE_ERROR("[SceneViewportPanel::Update]: SceneRender or CameraController is null");
            return;
        }
        m_CenterRect = centerRect;
        if (centerRect.Width <= 0.0f || centerRect.Height <= 0.0f)
        {
            CancelNavigation();
            return;
        }

        // hover 使用逻辑窗口坐标，离开视口后由控制器恢复光标
        const auto [mouseX,mouseY] = Limen::Input::GetMousePos();

        m_IsHovered = m_CenterRect.Contains(mouseX, mouseY);

        // 选择变化或原生窗口丢失左键时退出预览。正常释放会先走事件提交路径。
        if (m_GizmoDrag.Object.isValid() &&
            (m_GizmoDrag.Object != session.GetSelectedObjectID() ||
             !Limen::Input::IsMouseButtonPressed(Limen::MouseButton::Left)))
            m_GizmoDrag = {};

        m_CameraController->SetMouseLookEnabled(
            !m_GizmoDrag.Object.isValid() && (m_IsHovered || m_IsNavigating));
        m_CameraController->OnUpdate(deltaTime);

        const float logicalWidth = static_cast<float>(window.GetWindowWidth());
        const float logicalHeight = static_cast<float>(window.GetWindowHeight());
        if (logicalWidth <= 0.0f || logicalHeight <= 0.0f)
            return;

        const auto [Width, Height] = CalculateViewportPixelSize(
            logicalWidth,
            logicalHeight,
            m_CenterRect,
            window.GetWidth(),
            window.GetHeight()
        );
        const auto &spec = m_Renderer->GetSpecification();
        if (spec.Width != Width || spec.Height != Height)
        {
            m_Renderer->Resize(Width, Height);
            m_CameraController->GetCamera().SetAspectRatio(
                static_cast<float>(Width) /
                static_cast<float>(Height)
            );
        }
        const auto &selection = session.GetSelectedObjectIDs();
        const auto render = [&](const Limen::Scene &scene)
        {
            m_Renderer->Render(scene, m_CameraController->GetCamera(),
                               {selection.getData(), selection.getSize()});
        };

        if (m_GizmoDrag.Object.isValid())
        {
            UpdateTransformPreview(mouseX, mouseY);
            // 同一次场景渲染的阴影、主颜色和选择轮廓读取同一份候选 TRS。
            if (session.WithObjectTransformPreview(m_GizmoDrag.Object, m_GizmoDrag.Before,
                                                   m_GizmoDrag.Preview, render))
                return;
            m_GizmoDrag = {}; // 对象或已提交的 TRS 变化，丢弃失效的拖动基准。
        }
        render(session.GetScene());
    }

    // 同一份投影数据同时用于绘制和命中。三维方向独立保存，用于世界空间拖动。
    struct SceneViewportPanel::ProjectedGizmo
    {
        struct RingPoint
        {
            glm::vec2 Screen{};
            float DistanceSquared = 0.0f; // 用于选择侧视投影中重叠的圆弧。
            bool Visible = false;
        };

        struct Axis
        {
            GizmoAxis ID;
            glm::vec3 Direction;
            glm::vec4 Color;
            glm::vec2 ScreenEnd{};
            bool Visible = false;
            RingPoint Ring[kGizmoRingSegments]{};
        };

        Limen::SceneObjectID Object{};
        glm::vec2 Pivot{};
        float WorldLength = 0.0f;
        GizmoAxis Hit = GizmoAxis::None;
        glm::vec2 HitTangent{};
        Axis Axes[3] = {
            {.ID = GizmoAxis::X, .Direction = {1.0f, 0.0f, 0.0f}, .Color = {0.94f, 0.28f, 0.28f, 1.0f}},
            {.ID = GizmoAxis::Y, .Direction = {0.0f, 1.0f, 0.0f}, .Color = {0.30f, 0.82f, 0.36f, 1.0f}},
            {.ID = GizmoAxis::Z, .Direction = {0.0f, 0.0f, 1.0f}, .Color = {0.28f, 0.52f, 1.00f, 1.0f}},
        };
    };

    bool SceneViewportPanel::TrySetGizmoMode(const GizmoMode mode) noexcept
    {
        if (m_GizmoDrag.Object.isValid() || m_IsNavigating)
            return false;

        m_GizmoMode = mode;
        return true;
    }

    bool SceneViewportPanel::CancelTransformGizmo() noexcept
    {
        if (!m_GizmoDrag.Object.isValid())
            return false;

        m_GizmoDrag = {};
        return true;
    }

    const Limen::SceneTransform *SceneViewportPanel::TryGetTransformPreview(
        const Limen::SceneObjectID object) const noexcept
    {
        if (!object.isValid() || m_GizmoDrag.Object != object)
            return nullptr;

        return &m_GizmoDrag.Preview;
    }

    bool SceneViewportPanel::TryBeginTransformGizmo(const EditorSession &session, float x, float y)
    {
        if (m_GizmoDrag.Object.isValid())
            return true;
        if (!m_Renderer || m_Renderer->GetFinalColorAttachmentHandle() == 0)
            return false;

        const auto gizmo = BuildTransformGizmo(session, m_CenterRect, {x, y});
        if (gizmo.Hit == GizmoAxis::None)
            return false;

        // 点击命中后消费左键，即使当前投影的角度不足以建立拖动基准。
        Limen::SceneTransform before;
        glm::vec3 origin{};
        glm::vec3 direction{};
        if (!session.TryGetSelectedObjectTransform(before) ||
            !TryBuildWorldRay(x, y, origin, direction))
            return true;

        for (const auto &axis : gizmo.Axes)
        {
            if (axis.ID != gizmo.Hit)
                continue;

            GizmoDrag drag{
                .Object = gizmo.Object,
                .Axis = gizmo.Hit,
                .Mode = m_GizmoMode,
                .Before = before,
                .Preview = before,
                .WorldAxis = axis.Direction,
                .HandleWorldLength = gizmo.WorldLength,
                .StartMouse = {x, y},
                .ScreenTangent = gizmo.HitTangent
            };

            if (drag.Mode == GizmoMode::Rotate)
            {
                // 侧视时圆环投影接近直线，使用命中处的屏幕切线保持该轴可操作。
                drag.RotationUsesPlane = TryGetGizmoRotationRadial(
                    origin, direction, before.Location, axis.Direction, drag.LastRadial);
            }
            else if (!TryGetAxisPosition(origin, direction, before.Location,
                                         axis.Direction, drag.StartAxisPosition))
            {
                return true;
            }

            m_GizmoDrag = drag;
            return true;
        }

        return true;
    }

    SceneViewportPanel::ProjectedGizmo SceneViewportPanel::BuildTransformGizmo(
        const EditorSession &session, const UIRect &rect, glm::vec2 mouse) const
    {
        ProjectedGizmo gizmo;
        Limen::SceneTransform transform;
        if (!m_CameraController || !session.TryGetSelectedObjectTransform(transform))
            return gizmo;

        const auto object = session.GetSelectedObjectID();
        if (const auto *preview = TryGetTransformPreview(object))
            transform = *preview;

        const auto &camera = m_CameraController->GetCamera();
        const auto &viewProjection = camera.GetViewProjectionMatrix();
        if (!TryProjectWorldPointToScreen(viewProjection, rect, transform.Location, gizmo.Pivot))
            return gizmo;

        // 以轴心深度和相机垂直视野为基准，使手柄随相机远近保持大致相同的屏幕大小。
        const float clipW = (viewProjection * glm::vec4{transform.Location, 1.0f}).w;
        const float projectionScale = camera.GetProjectionMatrix()[1][1];
        const float logicalLength = m_GizmoMode == GizmoMode::Rotate ? kRotationHandleRadius : kAxisHandleLength;
        gizmo.WorldLength = 2.0f * clipW * logicalLength / (rect.Height * projectionScale);
        if (!std::isfinite(gizmo.WorldLength) || gizmo.WorldLength <= 0.0f)
            return gizmo;
        gizmo.Object = object;

        constexpr float hitRadiusSquared = kGizmoHitRadius * kGizmoHitRadius;
        const glm::vec2 mouseOffset = mouse - gizmo.Pivot;
        const bool canHit = !m_IsNavigating && !m_GizmoDrag.Object.isValid() &&
            rect.Contains(mouse.x, mouse.y) && glm::dot(mouseOffset, mouseOffset) > hitRadiusSquared;
        float bestDistanceSquared = hitRadiusSquared;
        float bestDepth = std::numeric_limits<float>::infinity();

        const auto considerSegment = [&](GizmoAxis id, glm::vec2 from, glm::vec2 to, float depth)
        {
            if (!canHit)
                return;

            const glm::vec2 segment = to - from;
            const float lengthSquared = glm::dot(segment, segment);
            if (lengthSquared < 0.01f || !std::isfinite(lengthSquared))
                return;

            const glm::vec2 offsetFromStart = mouse - from;
            const float t = std::clamp(glm::dot(offsetFromStart, segment) / lengthSquared, 0.0f, 1.0f);
            const glm::vec2 offset = offsetFromStart - t * segment;
            const float distanceSquared = glm::dot(offset, offset);
            // 重叠圆弧的屏幕距离相同时，优先使用靠近相机一侧的切线。
            constexpr float overlapTolerance = 0.15f;
            if (distanceSquared >= hitRadiusSquared ||
                (distanceSquared >= bestDistanceSquared - overlapTolerance &&
                 (std::abs(distanceSquared - bestDistanceSquared) > overlapTolerance || depth >= bestDepth)))
                return;
            bestDistanceSquared = distanceSquared;
            bestDepth = depth;
            gizmo.Hit = id;
            gizmo.HitTangent = segment / std::sqrt(lengthSquared);
        };

        for (auto &axis : gizmo.Axes)
        {
            // 平移、旋转沿世界轴，缩放沿对象局部轴，方向与 Details 的 Scale 分量一致。
            if (m_GizmoMode == GizmoMode::Scale)
                axis.Direction = glm::normalize(transform.Rotation) * axis.Direction;

            if (m_GizmoMode != GizmoMode::Rotate)
            {
                const glm::vec3 worldEnd = transform.Location + axis.Direction * gizmo.WorldLength;
                if (!TryProjectWorldPointToScreen(viewProjection, rect, worldEnd, axis.ScreenEnd))
                    continue;

                const glm::vec2 segment = axis.ScreenEnd - gizmo.Pivot;
                const float lengthSquared = glm::dot(segment, segment);
                if (!std::isfinite(lengthSquared) ||
                    lengthSquared < kMinimumProjectedAxisLength * kMinimumProjectedAxisLength)
                    continue;

                axis.Visible = true;
                const glm::vec3 toCamera = worldEnd - camera.GetPosition();
                considerSegment(axis.ID, gizmo.Pivot, axis.ScreenEnd, glm::dot(toCamera, toCamera));
                continue;
            }

            // 两个正交基向量位于轴的法平面，按右手方向采样同一条圆环。
            const glm::vec3 seed = axis.ID == GizmoAxis::Y
                ? glm::vec3{1.0f, 0.0f, 0.0f} : glm::vec3{0.0f, 1.0f, 0.0f};
            const glm::vec3 u = glm::normalize(glm::cross(axis.Direction, seed));
            const glm::vec3 v = glm::cross(axis.Direction, u);
            for (std::size_t index = 0; index < kGizmoRingSegments; ++index)
            {
                constexpr float angleStep = 2.0f * std::numbers::pi_v<float> / kGizmoRingSegments;
                const float angle = static_cast<float>(index) * angleStep;
                const glm::vec3 worldPoint =
                    transform.Location + gizmo.WorldLength * (std::cos(angle) * u + std::sin(angle) * v);
                auto &point = axis.Ring[index];
                point.Visible = TryProjectWorldPointToScreen(viewProjection, rect, worldPoint, point.Screen);
                const glm::vec3 toCamera = worldPoint - camera.GetPosition();
                point.DistanceSquared = glm::dot(toCamera, toCamera);
            }

            for (std::size_t index = 0; index < kGizmoRingSegments; ++index)
            {
                const auto &from = axis.Ring[index];
                const auto &to = axis.Ring[(index + 1) % kGizmoRingSegments];
                if (from.Visible && to.Visible)
                {
                    axis.Visible = true;
                    considerSegment(axis.ID, from.Screen, to.Screen,
                                    (from.DistanceSquared + to.DistanceSquared) * 0.5f);
                }
            }
        }

        return gizmo;
    }

    void SceneViewportPanel::UpdateTransformPreview(const float x, const float y)
    {
        auto &drag = m_GizmoDrag;
        auto candidate = drag.Before;

        // 已捕获的左键继续使用视口相机，光标越过面板边界时仍能连续采样。
        glm::vec3 origin{};
        glm::vec3 direction{};
        if (!TryBuildWorldRay(x, y, origin, direction, false))
            return;

        if (drag.Mode == GizmoMode::Rotate)
        {
            if (drag.RotationUsesPlane)
            {
                glm::vec3 radial{};
                if (!TryGetGizmoRotationRadial(origin, direction, drag.Before.Location,
                                              drag.WorldAxis, radial))
                    return;

                // 累加相邻采样的有符号角度，经过 ±π 时不跳到另一侧。
                drag.RotationRadians = std::remainder(
                    drag.RotationRadians + SignedGizmoRotationRadians(drag.LastRadial, radial, drag.WorldAxis),
                    2.0f * std::numbers::pi_v<float>);
                drag.LastRadial = radial;
            }
            else
            {
                const glm::vec2 mouseOffset = glm::vec2{x, y} - drag.StartMouse;
                drag.RotationRadians = std::remainder(
                    glm::dot(mouseOffset, drag.ScreenTangent) / kRotationHandleRadius,
                    2.0f * std::numbers::pi_v<float>);
            }

            // 左乘增量表示绕世界轴旋转。原地按压保留原始四元数及撤销状态。
            if (std::abs(drag.RotationRadians) > 1.0e-6f)
                candidate.Rotation = glm::normalize(
                    glm::angleAxis(drag.RotationRadians, drag.WorldAxis) * drag.Before.Rotation);
        }
        else
        {
            float axisPosition = 0.0f;
            if (!TryGetAxisPosition(origin, direction, drag.Before.Location, drag.WorldAxis, axisPosition))
                return;

            const float delta = axisPosition - drag.StartAxisPosition;
            if (drag.Mode == GizmoMode::Translate)
                candidate.Location += drag.WorldAxis * delta;
            else
            {
                // GizmoAxis 的 X、Y、Z 从 1 开始，转成 Scale 的下标 0、1、2。
                const auto component = static_cast<glm::vec3::length_type>(drag.Axis) - 1;
                candidate.Scale[component] = ScaleGizmoAxisComponent(
                    drag.Before.Scale[component], delta, drag.HandleWorldLength);
            }
        }

        if (candidate.IsFinite())
            drag.Preview = candidate;
    }

    void SceneViewportPanel::FinishTransformGizmo(EditorSession *session)
    {
        // 释放事件可能比上一帧的采样更新，因此在提交前再读一次光标。
        const auto [x, y] = Limen::Input::GetMousePos();
        UpdateTransformPreview(x, y);

        const auto drag = m_GizmoDrag;
        m_GizmoDrag = {};
        Limen::SceneTransform current;
        if (!session || session->GetSelectedObjectID() != drag.Object ||
            !session->TryGetSelectedObjectTransform(current))
            return;

        // 如果拖动期间已有另一条编辑写入对象，保留那次编辑的结果。
        if (current.Location != drag.Before.Location ||
            current.Rotation != drag.Before.Rotation ||
            current.Scale != drag.Before.Scale)
            return;

        // 渲染预览已恢复场景原值，这里可以由现有会话接口提交一次并登记 Undo。
        if (!session->CommitSelectedObjectTransform(drag.Preview))
            LM_CORE_WARN("[SceneViewportPanel] Failed to commit transform drag");
    }

    void SceneViewportPanel::Draw(const Limen::Window &window, const EditorUIRenderer &renderer,
                                  const UIRect &centerRect, const EditorSession *session) const
    {
        if (!m_Renderer || centerRect.Width <= 0.0f || centerRect.Height <= 0.0f)
            return;

        // 先贴后处理输出，再绘制编辑手柄。手柄颜色使用 UI 色彩，独立于场景曝光。
        const std::uintptr_t handle = m_Renderer->GetFinalColorAttachmentHandle();
        if (handle == 0)
            return;
        renderer.DrawNativeTextureRect(window, {centerRect.X, centerRect.Y},
                                       {centerRect.Width, centerRect.Height}, handle);
        if (!session)
            return;

        const auto [x, y] = Limen::Input::GetMousePos();
        const auto gizmo = BuildTransformGizmo(*session, centerRect, {x, y});
        if (!gizmo.Object.isValid())
            return;

        const GizmoAxis highlighted = m_GizmoDrag.Object == gizmo.Object ? m_GizmoDrag.Axis : gizmo.Hit;
        const auto &pivot = gizmo.Pivot;
        renderer.SetClipRect(window, {centerRect.X, centerRect.Y}, {centerRect.Width, centerRect.Height});

        const auto drawAxis = [&](const ProjectedGizmo::Axis &axis, const glm::vec4 &color)
        {
            if (m_GizmoMode == GizmoMode::Rotate)
            {
                for (std::size_t index = 0; index < kGizmoRingSegments; ++index)
                {
                    const auto &from = axis.Ring[index];
                    const auto &to = axis.Ring[(index + 1) % kGizmoRingSegments];
                    if (from.Visible && to.Visible)
                        renderer.DrawLine(window, from.Screen, to.Screen, 2.5f, color);
                }
                return;
            }

            const auto &end = axis.ScreenEnd;
            renderer.DrawLine(window, pivot, end, 3.0f, color);
            if (m_GizmoMode == GizmoMode::Scale)
            {
                constexpr float halfSide = 5.0f;
                renderer.DrawSolidRect(window, end - glm::vec2{halfSide},
                                       glm::vec2{2.0f * halfSide}, color);
                return;
            }

            // 移动手柄的箭头翼在屏幕空间展开，短轴同步缩短箭头，避免盖住轴心。
            const glm::vec2 segment = end - pivot;
            const float length = glm::length(segment);
            const glm::vec2 forward = segment / length;
            const glm::vec2 side{-forward.y, forward.x};
            const float headLength = std::min(12.0f, length * 0.45f);
            const glm::vec2 base = end - forward * headLength;
            const glm::vec2 wing = side * (headLength * 0.52f);
            renderer.DrawLine(window, base + wing, end, 3.0f, color);
            renderer.DrawLine(window, base - wing, end, 3.0f, color);
        };

        const ProjectedGizmo::Axis *active = nullptr;
        for (const auto &axis : gizmo.Axes)
        {
            if (!axis.Visible)
                continue;
            if (axis.ID == highlighted)
                active = &axis;
            else
                drawAxis(axis, axis.Color);
        }
        // 高亮轴最后绘制，避免重叠手柄盖住鼠标当前抓住的轴。
        if (active)
            drawAxis(*active, {1.0f, 0.82f, 0.22f, 1.0f});

        constexpr float pivotRadius = 3.5f;
        renderer.DrawRoundedRect(window, pivot - glm::vec2{pivotRadius}, glm::vec2{2.0f * pivotRadius},
                                 {0.94f, 0.94f, 0.94f, 1.0f}, pivotRadius);
        renderer.SetClipRect(window, {}, {});
    }

    bool SceneViewportPanel::OnEvent(EditorSession *session, Limen::Event &event)
    {
        // 滚轮只在光标位于视口内时交给相机控制器
        if (event.GetEventType() == Limen::EventType::MouseScrolled)
        {
            if (!m_CameraController || !m_IsHovered || !m_IsNavigating)
                return false;
            m_CameraController->OnEvent(event);
            return true;
        }

        Limen::EventDispatcher dispatcher(event);
        bool handled = false;

        dispatcher.Dispatch<Limen::MouseButtonPressedEvent>(
            [this, &handled](const Limen::MouseButtonPressedEvent &press)
            {
                const auto button = press.GetButton();
                // Gizmo 正在处理拖动时，右键和中键不能开启相机导航。
                if (m_GizmoDrag.Object.isValid() ||
                    (button != Limen::MouseButton::Right && button != Limen::MouseButton::Middle)
                )
                    return false;
                const auto [x, y] = Limen::Input::GetMousePos();
                if (!m_CenterRect.Contains(x, y))
                    return false;

                m_IsNavigating = true;
                handled = true;
                return true;
            }
        );
        if (handled)
            return true;
        dispatcher.Dispatch<Limen::MouseButtonReleasedEvent>(
            [this, session, &handled](const Limen::MouseButtonReleasedEvent &release)
            {
                const auto button = release.GetButton();
                // 被 Gizmo 捕获的左键由它结束，即使光标已经移到视口外。
                if (button == Limen::MouseButton::Left && m_GizmoDrag.Object.isValid())
                {
                    FinishTransformGizmo(session);
                    handled = true;
                    return true;
                }
                if ((button != Limen::MouseButton::Right && button != Limen::MouseButton::Middle) ||
                    !m_IsNavigating)
                    return false;

                m_IsNavigating = false;
                handled = true;
                return true;
            });

        return handled;
    }

    bool SceneViewportPanel::PickAndSelect(
        EditorSession &session,
        const float x,
        const float y,
        const bool toggle)
    {
        glm::vec3 origin{};
        glm::vec3 direction{};
        if (!TryBuildWorldRay(x, y, origin, direction))
            return false;

        Limen::SceneObjectID hit{};
        if (session.GetScene().PickObject(origin, direction, hit))
        {
            if (toggle)
                session.ToggleObjectSelection(hit);
            else
                session.SelectObject(hit);
        } else if (!toggle)
        {
            // 点击视口空白处清空对象选择。
            session.ClearSelection();
        }

        return true;
    }

    bool SceneViewportPanel::FrameSelection(const EditorSession &session) const
    {
        const auto &selected = session.GetSelectedObjectIDs();
        if (!m_CameraController || m_IsNavigating || selected.empty() || m_GizmoDrag.Object.isValid())
            return false;

        Limen::LArray<Limen::AxisAlignedBoundingBox> objectBounds(selected.getSize());
        session.GetScene().ForEachRenderableObject(
            [&](Limen::SceneObjectHandle, Limen::SceneObjectID id, const Limen::Ref<Limen::Mesh> &mesh,
                const Limen::Ref<Limen::Material> &, const glm::mat4 &worldTransform)
            {
                const auto found = std::find(selected.begin(), selected.end(), id);
                if (!mesh || found == selected.end())
                    return;

                const auto &localBounds = mesh->GetLocalBounds();
                if (!localBounds.IsValid() || !IsFiniteViewportPoint(localBounds.Min) ||
                    !IsFiniteViewportPoint(localBounds.Max))
                    return;

                for (int column = 0; column < 4; ++column)
                {
                    for (int row = 0; row < 4; ++row)
                    {
                        if (!std::isfinite(worldTransform[column][row]))
                            return;
                    }
                }

                const auto partBounds = localBounds.Transformed(worldTransform);
                if (IsFiniteViewportPoint(partBounds.Min) && IsFiniteViewportPoint(partBounds.Max))
                    objectBounds[static_cast<uint32_t>(found - selected.begin())].Expand(partBounds);
            });

        Limen::AxisAlignedBoundingBox worldBounds;
        for (uint32_t index = 0; index < selected.getSize(); ++index)
        {
            const auto &bounds = objectBounds[index];
            if (bounds.IsValid())
            {
                worldBounds.Expand(bounds);
                continue;
            }

            // 灯光或空对象没有几何包围盒，仍将对象原点纳入取景范围。
            Limen::SceneTransform transform;
            if (session.TryGetObjectTransform(selected[index], transform) &&
                IsFiniteViewportPoint(transform.Location))
                worldBounds.Expand(transform.Location);
        }

        auto &camera = m_CameraController->GetCamera();
        glm::vec3 position;
        if (!TryCalculateFramingPosition(camera.GetViewMatrix(), camera.GetProjectionMatrix(),
                                         worldBounds, kViewportNearPlane, kViewportFarPlane, position))
            return false;

        camera.SetPosition(position);
        return true;
    }

    bool SceneViewportPanel::TryGetPlacementTransform(
        Limen::SceneTransform &outTransform,
        const float distance) const
    {
        return TryGetPlacementTransformAt(
            m_CenterRect.X + m_CenterRect.Width * 0.5f,
            m_CenterRect.Y + m_CenterRect.Height * 0.5f,
            outTransform,
            distance);
    }

    bool SceneViewportPanel::TryGetPlacementTransformAt(
        const float x,
        const float y,
        Limen::SceneTransform &outTransform,
        const float distance) const
    {
        if (distance <= 0.0f)
            return false;

        glm::vec3 origin{};
        glm::vec3 direction{};
        if (!TryBuildWorldRay(x, y, origin, direction))
            return false;

        // 对象沿鼠标射线放在相机前方指定距离。
        Limen::SceneTransform placement;
        placement.Location =
                m_CameraController->GetCamera().GetPosition() +
                direction * distance;
        outTransform = placement;
        return true;
    }

    bool SceneViewportPanel::ContainsPoint(
        const float x,
        const float y) const noexcept
    {
        return m_CameraController &&
               m_CenterRect.Width > 0.0f &&
               m_CenterRect.Height > 0.0f &&
               m_CenterRect.Contains(x, y);
    }

    bool SceneViewportPanel::TryProjectWorldBounds(
        const Limen::AxisAlignedBoundingBox &bounds,
        glm::vec2 &outMin,
        glm::vec2 &outMax) const
    {
        if (!m_CameraController)
            return false;
        return TryProjectWorldBoundsToScreen(
            m_CameraController->GetCamera().GetViewProjectionMatrix(),
            m_CenterRect,
            bounds,
            outMin,
            outMax);
    }

    bool SceneViewportPanel::TryBuildWorldRay(
        const float x,
        const float y,
        glm::vec3 &outOrigin,
        glm::vec3 &outDirection,
        const bool requireInside) const
    {
        if (!m_CameraController || m_CenterRect.Width <= 0.0f || m_CenterRect.Height <= 0.0f ||
            !std::isfinite(x) || !std::isfinite(y) || (requireInside && !m_CenterRect.Contains(x, y)))
            return false;

        const float localX = (x - m_CenterRect.X) / m_CenterRect.Width;
        const float localY = (y - m_CenterRect.Y) / m_CenterRect.Height;
        // 转换成ndc坐标
        const float ndcX = localX * 2.0f - 1.0f;
        const float ndcY = 1.0f - localY * 2.0f;

        //逆视图投影矩阵,把裁剪空间（NDC）点变换回世界空间
        const glm::mat4 inverseViewProjection = glm::inverse(
            m_CameraController->GetCamera().GetViewProjectionMatrix());
        // 由 NDC 反投影出近、远平面点
        glm::vec4 nearPoint = inverseViewProjection * glm::vec4{ndcX, ndcY, -1.0f, 1.0f};
        glm::vec4 farPoint = inverseViewProjection * glm::vec4{ndcX, ndcY, 1.0f, 1.0f};
        if (!std::isfinite(nearPoint.w) || !std::isfinite(farPoint.w) ||
            nearPoint.w == 0.0f || farPoint.w == 0.0f)
            return false;

        nearPoint /= nearPoint.w;
        farPoint /= farPoint.w;

        const glm::vec3 origin{nearPoint};
        // 从近裁剪面指向远裁剪面，世界空间方向随视口相机姿态变化。
        const glm::vec3 unnormalizedDirection = glm::vec3{farPoint} - origin;
        const float lengthSquared = glm::dot(unnormalizedDirection, unnormalizedDirection);
        if (!IsFiniteViewportPoint(origin) || !std::isfinite(lengthSquared) || lengthSquared <= 0.0f)
            return false;

        outOrigin = origin;
        outDirection = unnormalizedDirection / std::sqrt(lengthSquared);
        return true;
    }

    void SceneViewportPanel::CancelNavigation()
    {
        m_GizmoDrag = {};
        m_IsHovered = false;
        m_IsNavigating = false;
        if (m_CameraController)
            m_CameraController->SetMouseLookEnabled(false);
    }
}
