#pragma once

#include <cmath>
#include <cstddef>
#include <locale>
#include <sstream>
#include <string_view>

#include <glm/trigonometric.hpp>

#include "Limen/Scene/SceneTransform.h"

namespace LimenEditor
{
    enum class DetailsTransformField
    {
        Location,
        Rotation,
        Scale
    };

    inline constexpr std::size_t kDetailsTransformAxisCount = 3;

    [[nodiscard]] inline glm::vec3 GetDetailsTransformValues(
        const DetailsTransformField field,
        const Limen::SceneTransform &transform)
    {
        switch (field)
        {
            case DetailsTransformField::Location: return transform.Location;
            case DetailsTransformField::Rotation: return glm::degrees(glm::eulerAngles(transform.Rotation));
            case DetailsTransformField::Scale: return transform.Scale;
        }
        return {};
    }

    // 每次只提交一轴。旋转在 UI 中使用角度，场景仍然存储四元数。
    [[nodiscard]] inline bool TryApplyDetailsTransformAxisInput(
        const DetailsTransformField field,
        const std::size_t axis,
        const std::string_view text,
        Limen::SceneTransform &transform)
    {
        if (axis >= kDetailsTransformAxisCount)
            return false;

        std::istringstream input{std::string(text)};
        input.imbue(std::locale::classic());
        float value = 0.0f;
        if (!(input >> value) || !std::isfinite(value))
            return false;
        input >> std::ws;
        if (!input.eof())
            return false;

        const auto component = static_cast<glm::vec3::length_type>(axis);
        switch (field)
        {
            case DetailsTransformField::Location:
                transform.Location[component] = value;
                return true;
            case DetailsTransformField::Rotation:
            {
                auto degrees = GetDetailsTransformValues(field, transform);
                const float wrapped = std::remainder(value, 360.0f);
                if (degrees[component] != value && degrees[component] != wrapped)
                {
                    degrees[component] = wrapped;
                    transform.Rotation = glm::quat(glm::radians(degrees));
                }
                return true;
            }
            case DetailsTransformField::Scale:
                transform.Scale[component] = value;
                return true;
        }
        return false;
    }
}
