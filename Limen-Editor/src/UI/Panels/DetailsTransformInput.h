#pragma once

#include <cmath>
#include <cstddef>
#include <limits>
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
    // Details 的长度显示约定。场景读写使用引擎世界单位。
    inline constexpr double kDetailsCentimetersPerWorldUnit = 100.0;

    // 以 double 换算，覆盖所有有限的 float 世界坐标。
    [[nodiscard]] inline glm::dvec3 GetDetailsLocationInCentimeters(const glm::vec3 &location)
    {
        return glm::dvec3{location} * kDetailsCentimetersPerWorldUnit;
    }

    // 返回 Details 的编辑单位。位置用厘米，旋转用度，缩放是倍率。
    [[nodiscard]] inline glm::dvec3 GetDetailsTransformValues(
        const DetailsTransformField field,
        const Limen::SceneTransform &transform)
    {
        switch (field)
        {
            case DetailsTransformField::Location: return GetDetailsLocationInCentimeters(transform.Location);
            case DetailsTransformField::Rotation: return glm::dvec3{glm::degrees(glm::eulerAngles(transform.Rotation))};
            case DetailsTransformField::Scale: return glm::dvec3{transform.Scale};
        }
        return {};
    }

    // 每次只提交一轴，将 Details 的输入单位换算为场景数据。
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
        double parsedValue = 0.0;
        if (!(input >> parsedValue) || !std::isfinite(parsedValue))
            return false;
        input >> std::ws;
        if (!input.eof())
            return false;

        if (field == DetailsTransformField::Location)
            parsedValue /= kDetailsCentimetersPerWorldUnit;
        if (std::abs(parsedValue) > std::numeric_limits<float>::max())
            return false;

        const auto value = static_cast<float>(parsedValue);
        const auto component = static_cast<glm::vec3::length_type>(axis);
        switch (field)
        {
            case DetailsTransformField::Location:
                transform.Location[component] = value;
                return true;
            case DetailsTransformField::Rotation:
            {
                glm::vec3 degrees{GetDetailsTransformValues(field, transform)};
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
