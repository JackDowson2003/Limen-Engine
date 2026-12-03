//
// Created by chenlong on 2026/8/11.
//
#include <algorithm>
#include <chrono>

#include "Limen/Renderer/Renderer2D.h"
#include "Limen/Renderer/Renderer.h"
#include "Limen/Renderer/GPUProfiler.h"

#include "Limen/Core/Log.h"
#include "Limen/Renderer/Material.h"
#include "Limen/Renderer/Mesh.h"
#include "Limen/Renderer/Camera.h"
#include "Limen/Scene/Light.h"

namespace Limen
{
    namespace
    {
        /**
         * Renderer第一版能够上传给普通Uniform数组的最大点光源数量。
         *
         * 必须与BlinnPhong.frag中的LIMEN_MAX_POINT_LIGHTS保持一致。
         * 后续建立Shader配置系统后，再消除这份重复定义。
         */
        constexpr uint32_t MaxPointLightCount = 4;

        struct SceneData
        {
            bool IsActive = false;
            glm::mat4 ViewProjection{1.0f};
            glm::vec3 CameraPosition{0.0f};
            // 当前场景提交期间共用的动画时间，单位为秒。
            float RenderTimeSeconds = 0.0f;
            DirectionalLight MainDirectionalLight;

            // 当前活动场景的常量环境光。
            AmbientLight SceneAmbientLight;

            /**
             * @brief 当前活动场景中的全部点光源快照。
             *
             * BeginScene时从Scene复制进来，
             * 后续所有Submit读取同一份光源数据。
             */
            LArray<PointLight> PointLights;

            /**
             * 世界空间到平行光裁剪空间的矩阵。
             *
             * 主场景Shader使用它计算当前片元在Shadow Map中的位置。
             */
            glm::mat4 DirectionalLightViewProjection{1.0f};

            /**
             * 当前场景实际使用的Shadow Map纹理槽。
             *
             * 该值由BeginScene的调用方提供；Renderer只负责缓存并上传，
             * 不负责选择或绑定Shadow Map。
             */
            uint32_t ShadowMapTextureSlot = 1;
        };

        // g_ g is " global "
        SceneData g_SceneData;

        // Renderer 独占 Profiler, 其中 GPU Query 必须在 Context 销毁前释放
        Scope<GPUProfiler> g_GPUProfiler;
    }

    void Renderer::BeginScene(const Camera &camera)
    {
        // 2D 和旧路径暂时不提供光源 因此使用 DirectionalLight
        BeginScene(camera, AmbientLight{}, DirectionalLight{}, {});
    }

    void Renderer::BeginScene(const Camera &camera, const DirectionalLight &directionalLight)
    {
        BeginScene(camera, AmbientLight{}, directionalLight, {});
    }

    void Renderer::BeginScene(const Camera &camera, const DirectionalLight &directionalLight,
                              const LArray<PointLight> &pointLights)
    {
        BeginScene(camera, AmbientLight{}, directionalLight, pointLights);
    }

    void Renderer::BeginScene(const Camera &camera, const AmbientLight &ambientLight,
                              const DirectionalLight &directionalLight, const LArray<PointLight> &pointLights)
    {
        BeginScene(camera,ambientLight,directionalLight,pointLights,glm::mat4(1.0f),1);
    }

    void Renderer::BeginScene(const Camera &camera, const AmbientLight &ambientLight,
        const DirectionalLight &directionalLight, const LArray<PointLight> &pointLights,
        const glm::mat4 &directionalLightViewProjection, const uint32_t shadowMapTextureSlot)
    {
        if (g_SceneData.IsActive)
        {
            LM_CORE_ERROR("Another scene is already active");
            return;
        }

        g_SceneData.ViewProjection =
            camera.GetViewProjectionMatrix();

        g_SceneData.CameraPosition =
            camera.GetPosition();

        const auto now = std::chrono::steady_clock::now();
        static const auto firstSceneTime = now;
        g_SceneData.RenderTimeSeconds = std::chrono::duration<float>(now - firstSceneTime).count();

        g_SceneData.SceneAmbientLight =
            ambientLight;

        g_SceneData.MainDirectionalLight =
            directionalLight;

        // Renderer 保存本次 BeginScene 的光源快照；复用容量，只复制传入的元素。
        g_SceneData.PointLights.clear();
        g_SceneData.PointLights.reserve(pointLights.getSize());
        for (const PointLight &light : pointLights)
            g_SceneData.PointLights.push_back(light);

        g_SceneData.DirectionalLightViewProjection =
            directionalLightViewProjection;

        g_SceneData.ShadowMapTextureSlot =
            shadowMapTextureSlot;

        g_SceneData.IsActive = true;
    }

    void Renderer::OnWindowResize(const uint32_t width, const uint32_t height)
    {
        if (width == 0 || height == 0)
            return;

        RendererCommand::SetViewport(0, 0, width, height);
    }

    void Renderer::EndScene()
    {
        if (!g_SceneData.IsActive)
        {
            LM_CORE_ASSERT(false, "Renderer::EndScene called without a matching BeginScene");
            return;
        }

        // Present 属于窗口帧生命周期；EndScene() 只关闭逻辑提交区间。
        g_SceneData.IsActive = false;
    }

    void Renderer::Init()
    {
        /*
         * 先创建并初始化底层 RendererAPI。
         *
         * Renderer2D 创建 VAO、VBO、Shader、UBO 和 Pipeline 时，
         * 会通过 RendererCommand 和 RHI 使用当前图形 API。
         */
        RendererCommand::Init();

        // 初始化 GPUProfiler
        g_GPUProfiler = GPUProfiler::Create();

        /*
         * 底层渲染后端和 GraphicsContext 已经可用，
         * 现在可以创建 Renderer2D 的公共 GPU 资源。
         */
        Renderer2D::Init();
    }

    void Renderer::Shutdown()
    {
        /*
         * 先释放依赖底层图形 API 的二维 GPU 资源。
         */
        Renderer2D::Shutdown();

        // 必须在2D 后 ，RendererCommand前释放
        g_GPUProfiler.reset();

        /*
         * 所有高层渲染资源释放后，再销毁底层 RendererAPI。
         */
        RendererCommand::Shutdown();
    }

    void Renderer::BeginFrame()
    {
        // 每帧开始关闭裁剪：任何面板忘记取消，都不能污染后续绘制。
        RendererCommand::SetScissor(false);
        if (g_GPUProfiler)
            g_GPUProfiler->BeginFrame();
    }

    void Renderer::EndFrame()
    {
        if (g_GPUProfiler)
            g_GPUProfiler->EndFrame();
    }

    GPUProfileScopeHandle Renderer::BeginGPUProfileScope(const std::string_view debugName)
    {
        if (!g_GPUProfiler)
            return {};

        return g_GPUProfiler->BeginScope(debugName);
    }

    void Renderer::EndGPUProfileScope(const GPUProfileScopeHandle handle)
    {
        if (g_GPUProfiler)
            g_GPUProfiler->EndScope(handle);
    }

    const GPUProfileFrameResult * Renderer::GetLatestCompletedGPUProfileFrame() noexcept
    {
        if (!g_GPUProfiler)
            return nullptr;

        return &g_GPUProfiler->GetLatestCompletedFrame();
    }

    // 兼容尚未迁移到 GraphicsPipeline 的 2D 示例。
    void Renderer::Submit(
        const Ref<Shader> &shader,
        const VertexArray &vertexArray,
        const glm::mat4 &transform
    )
    {
        if (!g_SceneData.IsActive)
        {
            LM_CORE_ASSERT(false, "Renderer::Submit must be called between BeginScene and EndScene");
            return;
        }

        if (!shader)
        {
            LM_CORE_ASSERT(false, "Renderer::Submit received a null shader");
            return;
        }

        shader->Bind();

        shader->SetMat4(
            "u_ViewProjection",
            g_SceneData.ViewProjection
        );

        shader->SetMat4(
            "u_Transform",
            transform
        );

        shader->SetFloat3(
            "u_CameraPosition",
            g_SceneData.CameraPosition
        );

        vertexArray.Bind();
        RendererCommand::DrawIndexed(vertexArray);
    }

    void Renderer::Submit(
        const GraphicsPipeline &pipeline,
        const VertexArray &vertexArray,
        const glm::mat4 &transform
    )
    {
        if (!g_SceneData.IsActive)
        {
            LM_CORE_ERROR("Renderer::Submit must be called between BeginScene and EndScene");
            return;
        }

        const GraphicsPipelineSpecification &specification = pipeline.GetSpecification();

        if (!specification.ShaderProgram)
        {
            LM_CORE_ERROR("Renderer::Submit received a pipeline without a shader");
            return;
        }

        pipeline.Bind();

        const Ref<Shader> &shader = specification.ShaderProgram;

        shader->SetMat4(
            "u_ViewProjection",
            g_SceneData.ViewProjection
        );

        shader->SetMat4(
            "u_Transform",
            transform
        );

        shader->SetFloat3(
            "u_CameraPosition",
            g_SceneData.CameraPosition
        );


        vertexArray.Bind();
        RendererCommand::DrawIndexed(
            vertexArray,
            specification.Topology
        );
    }

    void Renderer::Submit(const Material &material, const Mesh &mesh, const glm::mat4 &transform)
    {
        // 绘制只能发生在BeginScene和EndScene之间。
        if (!g_SceneData.IsActive)
        {
            LM_CORE_ERROR(
                "Renderer::Submit(Material, Mesh) must be called "
                "between BeginScene and EndScene"
            );
            return;
        }

        /**
         * Material::Bind() 负责：
         *
         * 1. 绑定pipeline和Shader
         * 2. 上传材质的普通参数
         * 3. 绑定纹理并设置sampler槽位
         */
        material.Bind();

        const GraphicsPipeline &pipeline = material.GetPipeline();
        const auto &specification = pipeline.GetSpecification();
        const auto &shader = specification.ShaderProgram;
        if (!shader)
        {
            LM_CORE_ERROR(
                "Material '{}' uses a pipeline without Shader",
                material.GetDebugName()
            );
            return;
        }

        /*
        * 这些参数属于Renderer，而不属于Material：
        *
        * ViewProjection：当前场景相机；
        * Transform：当前绘制物体；
        * CameraPosition：当前场景相机位置；
        * RenderTimeSeconds：本次场景提交共用的动画时间。
        *
        * 放在Material::Bind()之后上传，可以保证Renderer拥有的
        * 每帧、每物体参数不会被材质参数意外覆盖。
        */
        shader->SetMat4(
            "u_ViewProjection",
            g_SceneData.ViewProjection
        );

        shader->SetMat4(
            "u_Transform",
            transform
        );

        shader->SetFloat3(
            "u_CameraPosition",
            g_SceneData.CameraPosition
        );

        shader->SetFloat("u_RenderTimeSeconds", g_SceneData.RenderTimeSeconds);

        // 主场景顶点需要用它计算光源空间位置。
        shader->SetMat4(
            "u_LightViewProjection",
            g_SceneData.DirectionalLightViewProjection
        );

        // 将调用方提供的Shadow Map纹理槽上传给Fragment Shader。
        shader->SetInt(
            "u_ShadowMap",
            g_SceneData.ShadowMapTextureSlot
        );

        /**
         * 环境光属于整个 Scene, 不属于某个 Material 或 Mesh
         *
         * Meterial::Bind() 已经绑定正确的 Shader,
         * 因此这里可以上传当前场景的环境光数据
         */
        const auto&[Color, Intensity] = g_SceneData.SceneAmbientLight;

        shader->SetFloat3("u_AmbientLightColor", Color);
        shader->SetFloat("u_AmbientLightIntensity", Intensity);

        /*
         * 平行光属于场景数据，不属于某个 Material 或 Mesh。
         *
         * Material::Bind() 已经绑定了正确的 Shader，
         * 因此现在可以把本帧缓存的光源参数写入该 Shader。
         */
        const DirectionalLight &directionalLight = g_SceneData.MainDirectionalLight;

        // 光线从光源射向场景的方向。
        shader->SetFloat3(
            "u_DirectionalLightDirection",
            directionalLight.Direction
        );

        // 光源的线性 RGB 颜色。
        shader->SetFloat3(
            "u_DirectionalLightColor",
            directionalLight.Color
        );

        // 平行光的强度
        shader->SetFloat(
            "u_DirectionalLightIntensity",
            directionalLight.Intensity
        );

        // GLSL 数组容量固定为 4；Scene 可保存更多点光源，当前前向渲染只上传前四个。
        const uint32_t pointLightCount = std::min(
            g_SceneData.PointLights.getSize(), MaxPointLightCount);

        // Tell to shader what size of point lights we should deal
        shader->SetInt("u_PointLightCount", pointLightCount);

        /*
         * 按GLSL结构体数组的成员名称，
         * 逐个上传点光源数据。
         */
        for (uint32_t pointLightIndex = 0; pointLightIndex < pointLightCount; ++pointLightIndex)
        {
            const auto &[Position, Color, Intensity] = g_SceneData.PointLights[pointLightIndex];

            /*
             * pointLightIndex为0时，prefix为：
             * u_PointLights[0].
             */
            const LString uniformPrefix =
                    "u_PointLights[" + std::to_string(pointLightIndex) + "].";

            shader->SetFloat3(
                (uniformPrefix + "Position").c_str(),
                Position
            );

            shader->SetFloat3(
                (uniformPrefix + "Color").c_str(),
                Color
            );

            shader->SetFloat(
                (uniformPrefix + "Intensity").c_str(),
                Intensity
            );
        }

        //Mesh使用本次绘制所用的VAO VBO IBO
        const VertexArray &vao = mesh.GetVertexArray();
        vao.Bind();

        RendererCommand::DrawIndexed(vao, specification.Topology);
    }

    void Renderer::SubmitFullscreen(const GraphicsPipeline &pipeline, const VertexArray &vertexArray)
    {
        const auto & specification = pipeline.GetSpecification();

        if (!specification.ShaderProgram)
        {
            LM_CORE_ERROR("Renderer::SubmitFullscreen received a pipeline without a shader");
            return;
        }
        pipeline.Bind();
        vertexArray.Bind();

        RendererCommand::DrawIndexed(vertexArray,specification.Topology);
    }

    void Renderer::SubmitDepth(const GraphicsPipeline &shadowPipeline, const Mesh &mesh, const glm::mat4 &lightViewProjection,
                               const glm::mat4 &transform)
    {
        const GraphicsPipelineSpecification& specification = shadowPipeline.GetSpecification();

        LM_CORE_ASSERT(
            specification.ShaderProgram,
            "Renderer::SubmitDepth received a shadowPipeline without Shader"
        );

        if (!specification.ShaderProgram)
            return;

        // 绑定Shadow Shader，并设置深度测试、剔除, 逆时针绘制哈斯顺时针。
        shadowPipeline.Bind();

        const Ref<Shader>& shader = specification.ShaderProgram;

        // 世界空间变换到光源裁剪空间
        shader->SetMat4("u_LightViewProjection", lightViewProjection);

        shader->SetMat4("u_Transform", transform);

        // 获取Mesh内部保存的VAO、VBO和IBO组合。
        const VertexArray& vertexArray = mesh.GetVertexArray();

        vertexArray.Bind();

        // 使用Shadow Pipeline指定的图元类型提交绘制。
        RendererCommand::DrawIndexed(
            vertexArray,
            specification.Topology
        );
    }
}
