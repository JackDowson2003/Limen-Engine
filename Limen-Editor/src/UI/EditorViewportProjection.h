#pragma once

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>

#include <glm/geometric.hpp>
#include <glm/mat3x3.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include "Limen/Math/AxisAlignedBoundingBox.h"
#include "UI/EditorUILayout.h"

namespace LimenEditor
{
    // 检查三维坐标的每个分量，避免非有限值参与视口的投影和取景计算。
    [[nodiscard]] inline bool IsFiniteViewportPoint(const glm::vec3 &point) noexcept
    {
        return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
    }

    // rayOrigin 是鼠标射线在近裁剪面上的世界坐标。
    // rayDirection 和 axis 都是世界空间中的单位向量。
    // 成功时输出相对于 pivot 的有符号轴位置，单位是世界单位。
    // 视线近乎平行于轴，或最近点落在射线起点后方时，保留 outPosition 原值
    // 给定一条射线（rayOrigin + t·rayDirection）和一条轴（pivot + s·axis），求两条直线的最近点，并返回轴上的参数 s（相对于 pivot 的有符号距离）
    [[nodiscard]] inline bool TryGetAxisPosition(
        const glm::vec3 &rayOrigin,
        const glm::vec3 &rayDirection,
        const glm::vec3 &pivot,
        const glm::vec3 &axis,
        float &outPosition
    ) noexcept
    {
        // 从轴心指向射线起点，把两条线放到同一个相对坐标下计算
        const glm::vec offset = rayOrigin - pivot;

        // 两个单位向量的点积表示方向的对齐程度
        const float alignment = glm::dot(rayDirection, axis);
        const float denominator = 1.0f - alignment * alignment;

        // 同向或反向接近平行时，分母接近 0，微小的鼠标变化会被放大
        if (!std::isfinite(denominator) || denominator < 1.0e-4f)
            return false;

        // 把起点偏移投影到射线和轴上，解出两条线的最近点
        const float alongRay = glm::dot(offset, rayDirection);
        // s 是在axis方向上的参数 L(s) = P + sA
        const float s = (glm::dot(offset, axis) - alignment * alongRay) / denominator;
        const float rayDistance = alignment * s - alongRay;

        // rayDistance 小于 0 表示解落在射线起点后方
        if (!std::isfinite(s) || !std::isfinite(rayDistance) || rayDistance < 0.0f)
            return false;

        outPosition = s;
        return true;
    }

    /**
     * @brief 保持相机朝向，计算能将整个世界包围盒纳入透视视锥的相机位置。
     * @param view 当前相机的视图矩阵，取景时复用其中的朝向。
     * @param projection 当前视口的透视投影矩阵，提供横向和纵向视场范围。
     * @param bounds 参与取景的世界空间包围盒。
     * @param nearPlane 近裁剪面到相机的距离，单位是世界单位。
     * @param farPlane 远裁剪面到相机的距离，须大于 nearPlane。
     * @param outPosition 成功时写入新的相机世界位置，失败时保留原值。
     * @return 包围盒有效且能够纳入给定视锥时返回 true。
     */
    [[nodiscard]] inline bool TryCalculateFramingPosition(
        const glm::mat4 &view,
        const glm::mat4 &projection,
        const Limen::AxisAlignedBoundingBox &bounds,
        const float nearPlane,
        const float farPlane,
        glm::vec3 &outPosition) noexcept
    {
        if (!bounds.IsValid() || !IsFiniteViewportPoint(bounds.Min) || !IsFiniteViewportPoint(bounds.Max) ||
            !std::isfinite(nearPlane) || !std::isfinite(farPlane) || nearPlane <= 0.0f || farPlane <= nearPlane)
            return false;

        // 透视投影的两个缩放分量分别等于水平、垂直半视场角正切的倒数。
        const float horizontalScale = projection[0][0];
        const float verticalScale = projection[1][1];
        if (!std::isfinite(horizontalScale) || !std::isfinite(verticalScale) ||
            horizontalScale <= 0.0f || verticalScale <= 0.0f)
            return false;

        const glm::vec3 center = bounds.Min * 0.5f + bounds.Max * 0.5f;
        const glm::vec3 extents = bounds.Max * 0.5f - bounds.Min * 0.5f;
        const glm::mat3 viewRotation{view};
        constexpr float occupiedNdcExtent = 0.82f;
        constexpr float minimumDistance = 1.5f;
        float distance = minimumDistance;
        float minimumCameraZ = 0.0f;
        for (const float x: {-extents.x, extents.x})
        {
            for (const float y: {-extents.y, extents.y})
            {
                for (const float z: {-extents.z, extents.z})
                {
                    const glm::vec3 corner = viewRotation * glm::vec3{x, y, z};
                    if (!IsFiniteViewportPoint(corner))
                        return false;

                    // 相机后退 distance 后，角点的正向深度为 distance - corner.z。
                    const float minimumDepth = std::max({
                        std::abs(corner.x) * horizontalScale / occupiedNdcExtent,
                        std::abs(corner.y) * verticalScale / occupiedNdcExtent,
                        nearPlane * 1.1f
                    });
                    distance = std::max(distance, corner.z + minimumDepth);
                    minimumCameraZ = std::min(minimumCameraZ, corner.z);
                }
            }
        }
        if (distance - minimumCameraZ >= farPlane)
            return false;

        const glm::vec3 backward{view[0][2], view[1][2], view[2][2]};
        const glm::vec3 candidate = center + backward * distance;
        if (!IsFiniteViewportPoint(candidate) || glm::dot(candidate - center, backward) <= 0.0f)
            return false;

        outPosition = candidate;
        return true;
    }

    /**
     * @brief 将世界空间中的一个点投影到窗口逻辑坐标，供 Gizmo 绘制和命中测试使用。
     * @param viewProjection 视口相机的投影矩阵乘以视图矩阵，将世界坐标变换到齐次裁剪空间。
     * @param viewport 视口在窗口中的逻辑矩形，坐标原点位于窗口左上角。
     * @param worldPoint 要投影的世界坐标，例如选中对象的 Transform.Location。
     * @param outPosition 成功时写入窗口逻辑坐标，失败时保留原值。
     * @return 视口尺寸有效、点位于相机前方且深度在裁剪范围内、投影结果有限时返回 true。
     * @note X、Y 可以落在视口外，由调用方按绘制裁剪或输入命中规则处理。
     */
    [[nodiscard]]
    inline bool TryProjectWorldPointToScreen(
        const glm::mat4 &viewProjection,
        const UIRect &viewport,
        const glm::vec3 &worldPoint,
        glm::vec2 &outPosition
    ) noexcept
    {
        if (!(viewport.Width > 0.0f && viewport.Height > 0.0f))
            return false;

        // 齐次坐标的末项设为 1，使点的位置参与视图矩阵的平移。
        const glm::vec4 clip = viewProjection * glm::vec4(worldPoint, 1.0f);
        // 当前透视相机要求点位于相机前方，且 w 足够大才能安全进行透视除法。
        if (!std::isfinite(clip.w) || clip.w <= 1.0e-6f)
            return false;

        // 透视除法得到 NDC。当前相机的近、远裁剪面分别对应 z = -1 和 z = 1。
        const glm::vec3 ndc{clip / clip.w};

        if (!IsFiniteViewportPoint(ndc) || ndc.z < -1.0f || ndc.z  > 1.0f)
            return false;

        // 将 NDC 的中心原点映射到视口矩形，并翻转 Y 以匹配左上角原点的窗口坐标。
        const glm::vec2 screen{
            viewport.X + (ndc.x * 0.5f + 0.5f) * viewport.Width,
            viewport.Y + (0.5f - ndc.y * 0.5f) * viewport.Height
        };

        if (!std::isfinite(screen.x) || !std::isfinite(screen.y))
            return false;

        outPosition = screen;
        return true;
    }


    // 投影世界空间 AABB 的八个角点，再把所得的二维矩形裁剪到逻辑视口。
    // 角点过于靠近或位于相机后方、视口或包围盒无效、投影矩形与视口无交集时返回 false。
    // 成功时输出窗口逻辑坐标下的左上角和右下角，失败时保留两个输出原值。
    [[nodiscard]] inline bool TryProjectWorldBoundsToScreen(
        const glm::mat4 &viewProjection,
        const UIRect &viewport,
        const Limen::AxisAlignedBoundingBox &bounds,
        glm::vec2 &outMin,
        glm::vec2 &outMax) noexcept
    {
        if (!bounds.IsValid() ||
            viewport.Width <= 0.0f ||
            viewport.Height <= 0.0f)
            return false;

        glm::vec2 projectedMin{
            std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max()
        };
        glm::vec2 projectedMax{
            std::numeric_limits<float>::lowest(),
            std::numeric_limits<float>::lowest()
        };

        for (int x = 0; x < 2; ++x)
        {
            for (int y = 0; y < 2; ++y)
            {
                for (int z = 0; z < 2; ++z)
                {
                    const glm::vec3 corner{
                        x == 0 ? bounds.Min.x : bounds.Max.x,
                        y == 0 ? bounds.Min.y : bounds.Max.y,
                        z == 0 ? bounds.Min.z : bounds.Max.z
                    };
                    const glm::vec4 clip =
                            viewProjection * glm::vec4{corner, 1.0f};
                    if (clip.w <= 1.0e-6f)
                        return false;

                    const glm::vec3 ndc{clip / clip.w};
                    const glm::vec2 screen{
                        viewport.X + (ndc.x * 0.5f + 0.5f) * viewport.Width,
                        viewport.Y + (0.5f - ndc.y * 0.5f) * viewport.Height
                    };
                    projectedMin.x = std::min(projectedMin.x, screen.x);
                    projectedMin.y = std::min(projectedMin.y, screen.y);
                    projectedMax.x = std::max(projectedMax.x, screen.x);
                    projectedMax.y = std::max(projectedMax.y, screen.y);
                }
            }
        }

        const glm::vec2 visibleMin{
            std::max(projectedMin.x, viewport.X),
            std::max(projectedMin.y, viewport.Y)
        };
        const glm::vec2 visibleMax{
            std::min(projectedMax.x, viewport.X + viewport.Width),
            std::min(projectedMax.y, viewport.Y + viewport.Height)
        };
        if (visibleMin.x >= visibleMax.x ||
            visibleMin.y >= visibleMax.y)
            return false;

        outMin = visibleMin;
        outMax = visibleMax;
        return true;
    }
}
