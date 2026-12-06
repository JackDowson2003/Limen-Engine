//
// Created by chenlong on 2026/12/6.
//

#pragma once

#include <filesystem>
#include "Limen/Core/Core.h"

namespace Limen
{
    class AssetRegistry;
    struct ProjectConfiguration;
    struct ProjectConfigurationError;

    // 借用已加载的项目配置和资产注册表，解析启动场景的绝对路径。
    // 未配置启动场景时返回 true 并清空 output，由客户端决定是否允许空场景。
    // 解析失败时填写 error，并保留 output 的原值。
    [[nodiscard]] LIMEN_API bool TryResolveProjectStartupScene(
        const ProjectConfiguration &project,
        const AssetRegistry &registry,
        std::filesystem::path &output,
        ProjectConfigurationError &error
        );
}