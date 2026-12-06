#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

namespace LimenEditor
{
    // 在以 pivot 为圆心、axis 为法线的旋转平面上求鼠标指向的单位径向。
    // rayDirection 和 axis 都是单位向量。视线掠过平面、交点在射线后方或径向
    // 太短时返回 false 并保留 outRadial，调用方可继续使用上一次有效采样。
    [[nodiscard]] inline bool TryGetGizmoRotationRadial(
        const glm::vec3 &rayOrigin,
        const glm::vec3 &rayDirection,
        const glm::vec3 &pivot,
        const glm::vec3 &axis,
        glm::vec3 &outRadial) noexcept
    {
        // 视线接近平行于旋转平面时，细小的鼠标位移会造成很大的求交变化。
        constexpr float minPlaneAlignment = 0.08f;
        const float alignment = glm::dot(rayDirection, axis);
        if (!std::isfinite(alignment) || std::abs(alignment) < minPlaneAlignment)
            return false;

        // 直接在相对轴心的坐标下求交，t 从射线起点沿射线正向计量。
        const glm::vec3 offset = rayOrigin - pivot;
        const float distance = -glm::dot(offset, axis) / alignment;
        if (!std::isfinite(distance) || distance < 0.0f)
            return false;

        glm::vec3 radial = offset + distance * rayDirection;
        // 消掉浮点误差残留的法向分量，让两次径向可直接进行平面角度计算。
        radial -= glm::dot(radial, axis) * axis;
        const float squaredLength = glm::dot(radial, radial);
        constexpr float minSquaredRadius = 1.0e-12f;
        if (!std::isfinite(squaredLength) || squaredLength <= minSquaredRadius)
            return false;

        outRadial = radial / std::sqrt(squaredLength);
        return true;
    }

    // 两个单位径向共面，axis 为单位法线。按右手定则返回 from 到 to 的有符号弧度。
    [[nodiscard]] inline float SignedGizmoRotationRadians(
        const glm::vec3 &from, const glm::vec3 &to, const glm::vec3 &axis) noexcept
    {
        // atan2 同时使用有符号正弦和余弦，保留方向并覆盖超过 90° 的旋转。
        return std::atan2(glm::dot(axis, glm::cross(from, to)), glm::dot(from, to));
    }

    // axisDelta 与 handleWorldLength 都用世界单位。按照整段手柄长度换算比例，
    // 因此相机远近改变手柄的世界尺寸时，拖动仍有接近的缩放手感。
    [[nodiscard]] inline float ScaleGizmoAxisComponent(
        const float before, const float axisDelta, const float handleWorldLength) noexcept
    {
        if (!std::isfinite(before) || !std::isfinite(axisDelta) ||
            !std::isfinite(handleWorldLength) || handleWorldLength <= 0.0f || axisDelta == 0.0f)
            return before;

        const double normalizedDelta = static_cast<double>(axisDelta) / handleWorldLength;
        constexpr double maxFactor = 100.0;
        // 零分量无法通过乘法恢复，允许沿正方向拉伸重新得到正缩放。
        if (before == 0.0f)
            return static_cast<float>(std::clamp(normalizedDelta, 0.0, maxFactor));

        // 正比例保持已有镜像方向。限制结果范围，避免极端数值变成零或无穷大。
        constexpr double minFactor = 0.01;
        constexpr double minMagnitude = std::numeric_limits<float>::denorm_min();
        constexpr double maxMagnitude = std::numeric_limits<float>::max();
        const double factor = std::clamp(1.0 + normalizedDelta, minFactor, maxFactor);
        const double magnitude = std::clamp(std::abs(static_cast<double>(before)) * factor,
                                            minMagnitude, maxMagnitude);
        return std::copysign(static_cast<float>(magnitude), before);
    }
}
