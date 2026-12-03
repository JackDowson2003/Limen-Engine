//
// Created by chenlong on 2026/8/20.
//

#include <cmath>
#include <chrono>

#include <glm/ext/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/quaternion.hpp>


#include "Limen/Application/Application.h"
#include "Example3DLayer.h"
#include "imgui.h"
#include "Limen/Asset/AssetManager.h"
#include "Limen/Asset/ModelMaterialBuilder.h"
#include "Limen/Core/Log.h"
#include "Limen/Input/Input.h"
#include "Limen/Renderer/Renderer.h"
#include "Limen/RHI/GraphicsPipeline.h"
#include "Limen/RHI/Framebuffer.h"
#include "Limen/RHI/Texture.h"

namespace SandBox
{
    Example3DLayer::Example3DLayer()
        : Layer("3D Layer"),
          m_CameraController(
              45.f, 1600.f / 900.f, 0.1f, 100.f
          )
    {
        /**
         * @brief 立方体顶点数据。
         *
         * 每条顶点记录包含：
         *
         * Position：模型局部坐标，3个float；
         * Normal：模型局部空间法线，3个float；
         * TexCoord：二维纹理坐标，2个float，范围通常为[0, 1]。
         *
         * 每条顶点记录总共8个float。
         * Tangent不保存在该数组中，稍后按面写入MeshVertex。
         *
         * 立方体虽然只有8个不同的位置，但需要24条顶点记录。
         * 因为同一个角在三个面上具有不同的法线和UV。
         */
        constexpr float cubeVertices[] = {
            // Position                  // Normal             // TexCoord

            // 前面：z = +0.5
            -0.5f, -0.5f, 0.5f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
            0.5f, -0.5f, 0.5f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f,
            0.5f, 0.5f, 0.5f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f,
            -0.5f, 0.5f, 0.5f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f,

            // 后面：z = -0.5
            0.5f, -0.5f, -0.5f, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f,
            -0.5f, -0.5f, -0.5f, 0.0f, 0.0f, -1.0f, 1.0f, 0.0f,
            -0.5f, 0.5f, -0.5f, 0.0f, 0.0f, -1.0f, 1.0f, 1.0f,
            0.5f, 0.5f, -0.5f, 0.0f, 0.0f, -1.0f, 0.0f, 1.0f,

            // 左面：x = -0.5
            -0.5f, -0.5f, -0.5f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            -0.5f, -0.5f, 0.5f, -1.0f, 0.0f, 0.0f, 1.0f, 0.0f,
            -0.5f, 0.5f, 0.5f, -1.0f, 0.0f, 0.0f, 1.0f, 1.0f,
            -0.5f, 0.5f, -0.5f, -1.0f, 0.0f, 0.0f, 0.0f, 1.0f,

            // 右面：x = +0.5
            0.5f, -0.5f, 0.5f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            0.5f, -0.5f, -0.5f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f,
            0.5f, 0.5f, -0.5f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f,
            0.5f, 0.5f, 0.5f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f,

            // 上面：y = +0.5
            -0.5f, 0.5f, 0.5f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f,
            0.5f, 0.5f, 0.5f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f,
            0.5f, 0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f,
            -0.5f, 0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f,

            // 下面：y = -0.5
            -0.5f, -0.5f, -0.5f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f,
            0.5f, -0.5f, -0.5f, 0.0f, -1.0f, 0.0f, 1.0f, 0.0f,
            0.5f, -0.5f, 0.5f, 0.0f, -1.0f, 0.0f, 1.0f, 1.0f,
            -0.5f, -0.5f, 0.5f, 0.0f, -1.0f, 0.0f, 0.0f, 1.0f
        };

        /**
         * 立方体索引：6 个面 × 每面 2 个三角形 × 每个三角形 3 个索引
         * = 36 个索引。每个面的绕序均与该面的外法线一致。
         */
        constexpr uint32_t cubeIndices[] = {
            0, 1, 2, 2, 3, 0,
            4, 5, 6, 6, 7, 4,
            8, 9, 10, 10, 11, 8,
            12, 13, 14, 14, 15, 12,
            16, 17, 18, 18, 19, 16,
            20, 21, 22, 22, 23, 20
        };

        /*
         * 六个面的切线方向。
         *
         * 数组顺序必须与cubeVertices中的面顺序一致；
         * xyz表示纹理U增大的方向，w表示重建Bitangent所需的手性符号。
         */
        constexpr glm::vec4 cubeFaceTangents[] =
        {
            {1.0f, 0.0f, 0.0f, 1.0f}, // 前面
            {-1.0f, 0.0f, 0.0f, 1.0f}, // 后面
            {0.0f, 0.0f, 1.0f, 1.0f}, // 左面
            {0.0f, 0.0f, -1.0f, 1.0f}, // 右面
            {1.0f, 0.0f, 0.0f, 1.0f}, // 上面
            {1.0f, 0.0f, 0.0f, 1.0f} // 下面
        };

        Limen::MeshData cubeData;

        for (uint32_t i = 0; i < sizeof(cubeVertices) / sizeof(float); i += 8)
        {
            const uint32_t vertexIndex = i / 8;
            const uint32_t faceIndex = vertexIndex / 4;

            cubeData.Vertices.push_back(
                //C++20 标准增加了部分“聚合类型圆括号初始化”能力，但不同工具链及模板构造场景的支持并不完全一致。
                //所以不能写Limen::MeshVertex(xxxxx)
                Limen::MeshVertex{
                    .Position = glm::vec3{cubeVertices[i], cubeVertices[i + 1], cubeVertices[i + 2]},
                    .Normal = glm::vec3{cubeVertices[i + 3], cubeVertices[i + 4], cubeVertices[i + 5]},
                    .TexCoord = glm::vec2{cubeVertices[i + 6], cubeVertices[i + 7]},
                    .Tangent = cubeFaceTangents[faceIndex]
                }
            );
        }

        for (uint32_t i = 0; i < sizeof(cubeIndices) / sizeof(uint32_t); ++i)
            cubeData.Indices.emplace_back(cubeIndices[i]);


        m_CubeMesh = Limen::CreateRef<Limen::Mesh>(cubeData);

        //导入外部数据
        m_ImportModel = Limen::AssetManager::LoadModel("models/TestTwoMaterials.obj");

        LM_CORE_ASSERT(
            m_ImportModel,
            "Failed to import TestTwoMaterials.obj"
        );

        // 创建负责当前 Scene Viewport 的场景渲染器。
        Limen::SceneRendererSpecification sceneSpec;

        // RenderPass 只借用 Framebuffer，不转移 unique_ptr 的所有权。
        sceneSpec.Width = m_ViewportWidth;
        sceneSpec.Height = m_ViewportHeight;
        sceneSpec.Samples = 4;
        sceneSpec.ClearColor = glm::vec4(0.1f, 0.1f, 0.1f, 1.0f);
        sceneSpec.DebugName = "Example3D Scene Renderer";
        m_SceneRenderer = Limen::CreateScope<Limen::SceneRenderer>(sceneSpec);

        /**
         * @brief 按当前RendererAPI加载3D Blinn-Phong Shader。
         *
         * 这里只提供后端无关的逻辑路径。ShaderLibrary会在OpenGL下
         * 自动选择OpenGL/Example3D/BlinnPhong.vert和.frag；以后选择
         * Direct3D 12时会改为DirectX12目录中的.vs.hlsl和.ps.hlsl。
         */
        const Limen::Ref<Limen::Shader> shader =
                m_ShaderLib->Load(
                    "Example3D/BlinnPhong"
                );
        LM_CORE_ASSERT(
            shader,
            "Failed to create Example3D BlinnPhong shader"
        );

        //region Pipeline config
        Limen::GraphicsPipelineSpecification cubePipelineSpec;

        cubePipelineSpec.ShaderProgram = shader;
        cubePipelineSpec.Topology = Limen::PrimitiveTopology::TriangleList;
        cubePipelineSpec.DepthTestEnabled = true;
        cubePipelineSpec.DepthWriteEnabled = true;
        cubePipelineSpec.DepthCompare = Limen::CompareOperation::Less;
        cubePipelineSpec.Blend = Limen::BlendMode::Opaque;
        cubePipelineSpec.Culling = Limen::CullMode::Back;
        cubePipelineSpec.FrontFaceWinding = Limen::FrontFace::CounterClockwise;
        cubePipelineSpec.DebugName = "Example3D Cube Pipeline";
        //endregion

        const Limen::Ref<Limen::GraphicsPipeline> pipeline = Limen::GraphicsPipeline::Create(
            cubePipelineSpec
        );

        LM_CORE_ASSERT(
            pipeline,
            "Failed to create Example3D cube graphics pipeline"
        );


        /**
         * @brief 加载立方体的Albedo纹理。
         *
         * 参数是相对于程序运行目录的资源路径。
         * CMake会把LimenSandBox/assets复制到可执行文件目录，
         * 因此运行时可以通过assets/textures/...访问。
         */
        const Limen::Ref<Limen::Texture2D> texture = Limen::AssetManager::LoadTexture2D(
            "textures/checkerboard.png",
            Limen::TextureColorSpace::SRGB
        );

        /*
         * 默认白纹理由AssetManager统一创建和管理，
         * 所有没有map_Kd的材质都可以共享它。
         */
        const Limen::Ref<Limen::Texture2D> &defaultWhiteTexture =
                Limen::AssetManager::GetWhiteTexture();

        LM_CORE_ASSERT(
            defaultWhiteTexture,
            "AssetManager default white texture is unavailable"
        );

        /*
         * 示例立方体没有法线贴图，绑定共享平坦法线纹理，
         * 以满足Blinn-Phong Shader的采样契约。
         */
        const Limen::Ref<Limen::Texture2D> &defaultFlatNormalTexture =
                Limen::AssetManager::GetFlatNormalTexture();

        LM_CORE_ASSERT(
            defaultFlatNormalTexture,
            "AssetManager default flat normal texture is unavailable"
        );

        // 使用立方体Pipeline的材质。
        m_CubeMaterial = Limen::CreateRef<Limen::Material>(
            pipeline,
            "Example3D Cube Material"
        );

        LM_CORE_ASSERT(
            m_CubeMaterial,
            "Failed to create Example3D cube material"
        );

        if (m_CubeMaterial)
        {
            m_CubeMaterial->SetTexture(
                "u_AlbedoTexture",
                texture ? texture : defaultWhiteTexture,
                0
            );
            m_CubeMaterial->SetFloat2("u_AlbedoUVScroll", glm::vec2{0.0f});
            /*
             * 设置GAMES101中的材质环境光反射系数k_a。
             *
             * 这是材质属性，表示材质能够反射多少环境光，
             * 因此由Material负责，不属于Scene中的AmbientLight。
             */
            m_CubeMaterial->SetFloat3("u_AmbientReflectance", glm::vec3(0.15f));

            // 设置Blinn-Phong高光指数p。
            m_CubeMaterial->SetFloat(
                "u_Shininess",
                128.f
            );

            /*
             * 白色漫反射系数不会改变Albedo纹理颜色。
             */
            m_CubeMaterial->SetFloat3(
                "u_DiffuseReflectance",
                glm::vec3(1.0f)
            );

            // 设置GAMES101中的材质镜面反射系数k_s。
            m_CubeMaterial->SetFloat3(
                "u_SpecularColor",
                glm::vec3(0.35f)
            );

            m_CubeMaterial->SetTexture(
                "u_NormalTexture",
                defaultFlatNormalTexture,
                1
            );
            m_CubeMaterial->SetFloat("u_NormalStrength", 1.0f);
        }

        m_ImportedMaterials = Limen::ModelMaterialBuilder::BuildBlinnPhong(
            *m_ImportModel,
            pipeline
        );

        // 初始时不允许鼠标控制。
        m_CameraController.SetMouseLookEnabled(false);

        /*
         * 显式设置GAMES101中的常量环境光I_a。
         *
         * 这里使用略微偏冷的颜色和较低强度，
         * 让没有受到直接光照的表面仍然可见，
         * 但不会被环境光整体照得过亮。
         */
        Limen::AmbientLight ambientLight;

        // 环境光的线性 RGB 颜色
        ambientLight.Color = glm::vec3(0.9f, 0.95f, 1.0f);

        // 环境光的整体强度。
        ambientLight.Intensity = 0.35f;

        m_Scene.SetAmbientLight(ambientLight);

        /*
         * 显式设置当前 Scene 的主平行光。
         *
         * 使用偏冷的蓝色，方便确认光源数据确实经过：
         * Scene → SceneRenderer → Renderer → Shader。
         */
        Limen::DirectionalLight mainDirectionalLight;

        // 光从右上前方射向场景。
        mainDirectionalLight.Direction =
                glm::vec3(1.0f, -1.0f, -1.0f);

        // 偏冷色的线性 RGB。
        mainDirectionalLight.Color =
                glm::vec3(0.35f, 0.55f, 1.0f);

        // 当前测试使用普通亮度倍率。
        mainDirectionalLight.Intensity = 1.0f;

        m_Scene.SetDirectionalLight(mainDirectionalLight);

        /*
         * 创建用于测试GAMES101 Blinn-Phong光照的点光源。
         * SceneRenderer会把它与其他场景光源一并交给Renderer。
         */
        Limen::PointLight pointLight;

        // 点光源位于两个立方体的右上前方
        pointLight.Position = glm::vec3(2.0f, 2.0f, 2.0f);

        // 使用白色光，方便观察材质本身的颜色
        pointLight.Color = glm::vec3(1.0f);

        // 后续使用平方衰减
        pointLight.Intensity = 10.0f;

        m_PointLightHandle = m_Scene.AddPointLight(pointLight);

        LM_CORE_ASSERT(
            m_PointLightHandle.IsValid(),
            "Failed to add point light to Scene"
        );

        /*
         * 第二个点光源用于验证：
         *
         * 1. Scene能够保存多个点光源；
         * 2. Renderer能够上传多个结构体Uniform；
         * 3. Shader能够累加多个点光源的贡献。
         */
        Limen::PointLight secondPointLight;

        // 放在场景左上前方，与第一个点光源形成位置差异。
        secondPointLight.Position =
                glm::vec3(-2.0f, 2.0f, 2.0f);

        // 使用偏红色，方便区分两个点光源的贡献。
        secondPointLight.Color =
                glm::vec3(1.0f, 0.15f, 0.05f);

        secondPointLight.Intensity = 10.0f;

        /*
         * 第二个点光源暂时不需要通过ImGui修改，
         * 所以句柄只用来检查添加是否成功，不保存为成员。
         */
        const Limen::ScenePointLightHandle secondPointLightHandle =
                m_Scene.AddPointLight(secondPointLight);

        LM_CORE_ASSERT(
            secondPointLightHandle.IsValid(),
            "Failed to add second point light to Scene"
        );

        /*
         * SceneRenderObject 把资源和物体的世界变换组合起来。
         *
         * Mesh 和 Material 使用 Ref，共享的是同一个资源对象，
         * 不会复制底层 VAO、VBO、IBO、Shader 或纹理。
         */
        Limen::SceneRenderObject cubeObject;

        cubeObject.MeshResource = m_CubeMesh;
        cubeObject.MaterialResource = m_CubeMaterial;
        cubeObject.Transform = glm::mat4(1.0f);

        m_CubeObjectHandle = m_Scene.AddRenderableObject(cubeObject, {});

        LM_CORE_ASSERT(
            m_CubeObjectHandle.IsValid(),
            "Failed to add cube object to Scene"
        );

        /*
         * 第二个立方体共享第一份 Mesh 和 Material。
         *
         * 这里只创建新的 SceneRenderObject，
         * 不会重新创建 VAO、VBO、IBO、Shader 或纹理。
         */
        Limen::SceneRenderObject secondCubeObject;


        secondCubeObject.MeshResource = m_CubeMesh;
        secondCubeObject.MaterialResource = m_CubeMaterial;
        const Limen::SceneTransform secondCubeTransform{
            .Location = {1.5f, 0.f, 0.0f}
        };
        const Limen::SceneObjectHandle secondHandle = m_Scene.
                AddRenderableObject(secondCubeObject, secondCubeTransform);

        LM_CORE_ASSERT(secondHandle.IsValid(), "Create Cube:{} Error", secondHandle.Index);

        secondCubeObject.Transform = glm::mat4(1.0f);

        /*
         * 导入模型整体在世界空间中的变换。
         *
         * TestCube本身以原点为中心；
         * 这里只将它向左移动1.5个单位，与另外两个立方体分开显示。
         */
        constexpr Limen::SceneTransform importedModelTransform =
        {
            .Location = {-1.5f, 0.0f, 0.0f}
        };

        // 一个 Model 可以有多个ModelPart
        // 一个 ModelPart 都需要是一个独立的 SceneRenderObject
        for (const auto &[Name,
                 MeshResource,
                 MaterialSlot,
                 LocalTransform]: m_ImportModel->GetParts())
        {
            LM_CORE_ASSERT(
                MeshResource,
                "Imported model part has no Mesh"
            );

            Limen::SceneRenderObject importedObj;

            // 使用OBJ导入得到的几何资源。
            importedObj.MeshResource = MeshResource;

            /*
             * 没有对应源材质的ModelPart不存在可用的运行时Material，
             * 因此使用立方体材质作为当前示例的回退材质。
             */
            if (MaterialSlot == Limen::ModelPart::InvalidMaterialSlot)
            {
                importedObj.MaterialResource = m_CubeMaterial;
            } else
            {
                const uint32_t materialSlot = MaterialSlot;

                LM_CORE_ASSERT(
                    materialSlot < m_ImportedMaterials.getSize(),
                    "Imported model part '{}' has invalid material slot {}",
                    Name,
                    materialSlot
                );

                /*
                 * Release模式可能关闭断言，因此仍然保护数组访问。
                 */
                if (materialSlot >= m_ImportedMaterials.getSize())
                {
                    LM_CORE_ERROR(
                        "Cannot assign material slot {} to model part '{}'",
                        materialSlot,
                        Name
                    );

                    continue;
                }
                importedObj.MaterialResource = m_ImportedMaterials[materialSlot];
                LM_CORE_ASSERT(
                    importedObj.MaterialResource,
                    "Imported material slot {} is null",
                    materialSlot
                );

                if (!importedObj.MaterialResource)
                    continue;
            }

            /*
             * 先执行ModelPart局部变换，
             * 再执行整个Model的世界变换。
             */
            importedObj.Transform = LocalTransform;

            const Limen::SceneObjectHandle importedObjectHandle = m_Scene.AddRenderableObject(
                importedObj, importedModelTransform);
            LM_CORE_ASSERT(
                importedObjectHandle.IsValid(),
                "Failed to add imported model part to Scene"
            );
        }
    }

    /**
     *
     * 同步 Viewport 尺寸
            ↓
        处理相机输入
            ↓
        更新相机
            ↓
        把 Scene 和 Camera 交给 SceneRenderer
     * @param deltaTime deltaTime
     */
    void Example3DLayer::OnUpdate(Limen::DeltaTime &deltaTime)
    {
        m_LastSceneRenderCPUMilliseconds = -1.0;
        LM_CORE_ASSERT(m_SceneRenderer, "Scene renderer is not initialized");

        if (!m_SceneRenderer)
            return;

        /*
         * ImGui Scene 面板尺寸改变时，需要同步更新两个不同的对象：
         *
         * SceneRenderer：修改 FBO 颜色、深度和 MSAA 附件尺寸；
         * CameraController：修改透视投影矩阵的宽高比。
         */
        if (const auto &sceneRendererSpec = m_SceneRenderer->GetSpecification();
            m_ViewportWidth > 0 && m_ViewportHeight > 0 &&
            (sceneRendererSpec.Width != m_ViewportWidth ||
             sceneRendererSpec.Height != m_ViewportHeight)
        )
        {
            m_SceneRenderer->Resize(
                m_ViewportWidth,
                m_ViewportHeight
            );

            m_CameraController.OnResize(
                static_cast<float>(m_ViewportWidth),
                static_cast<float>(m_ViewportHeight)
            );
        }

        // 松开右键，结束本次导航。
        if (const bool rightMousePressed = Limen::Input::IsMouseButtonPressed(Limen::MouseButton::Right); !
            rightMousePressed)
        {
            m_ViewportNavigationActive = false;
        }
        // 右键必须从 Scene 面板内部按下，才能开始导航。
        else if (!m_ViewportNavigationActive &&
                 m_ViewportHovered)
        {
            m_ViewportNavigationActive = true;
        }

        m_CameraController.SetMouseLookEnabled(m_ViewportNavigationActive);
        // 必须先更新相机，再让BeginScene复制本帧的ViewProjection。
        m_CameraController.OnUpdate(deltaTime);

        /*
         * 每帧增加的角度 =
         * 每秒旋转角度 × 当前帧经过的秒数。
         *
         * 因此无论是 60 FPS 还是 120 FPS，
         * 一秒累计旋转的角度都是 m_CubeRotationSpeed。
         */
        m_CubeRotationDegrees += m_CubeRotationSpeed * deltaTime.GetSeconds();

        /*
         * 防止程序长时间运行后角度不断增大，
         * 造成浮点数精度逐渐下降。
         *
         * remainder 会把结果保持在大约 [-180, 180]。
         */
        m_CubeRotationDegrees = std::remainder(m_CubeRotationDegrees, 360.0f);

        // Authoring Transform 使用 TRS；本示例只修改旋转。
        Limen::SceneTransform cubeTransform;

        // 绕世界 Y 轴计算 Yaw。
        const float yawRadians = glm::radians(m_CubeRotationDegrees);

        // 绕局部 X 轴计算 Pitch。
        const float pitchRadians = glm::radians(m_CubeRotationDegrees * 0.5f);

        /*
         * 原矩阵代码先绕 Y 旋转，再绕 X 旋转，
         * 等价于 Rx * Ry。
         *
         * 四元数组合必须保持同一顺序：qX * qY，
         * 因为 GLM 对列向量采用 q * v * inverse(q)。
         */
        cubeTransform.Rotation =
                glm::angleAxis(pitchRadians, glm::vec3{1.0f, 0.0f, 0.0f}) *
                glm::angleAxis(yawRadians, glm::vec3{0.0f, 1.0f, 0.0f});

        const bool transformUpdated = m_Scene.SetObjectTransform(m_CubeObjectHandle, cubeTransform);

        LM_CORE_ASSERT(transformUpdated, "Transform update failed");

        if (!transformUpdated)
            return;

        const auto cpuStart = std::chrono::steady_clock::now();

        /*
         * SceneRenderer 内部执行：
         *
         * RenderPass::Begin()
         * Renderer::BeginScene()
         * 遍历 SceneRenderObject 并 Submit()
         * Renderer::EndScene()
         * RenderPass::End()
         */
        m_SceneRenderer->Render(
            m_Scene,
            m_CameraController.GetCamera()
        );
        const auto cpuEnd = std::chrono::steady_clock::now();
        m_LastSceneRenderCPUMilliseconds =
                std::chrono::duration<double, std::milli>(cpuEnd - cpuStart).count();
    }

    void Example3DLayer::OnEvent(Limen::Event &event)
    {
        m_CameraController.OnEvent(event);
    }

    void Example3DLayer::OnImGuiRender()
    {
        //region Scene
        const bool sceneVisible = ImGui::Begin("Scene");

        m_ViewportFocused = sceneVisible && ImGui::IsWindowFocused();

        m_ViewportHovered = sceneVisible && ImGui::IsWindowHovered();

        if (sceneVisible)
        {
            if (const ImVec2 viewportSize = ImGui::GetContentRegionAvail();
                viewportSize.x > 0.0f && viewportSize.y > 0.0f)
            {
                /**
                 * 此处只记录 ImGui 内容区尺寸；下一帧 OnUpdate() 在绘制前
                 * Resize Framebuffer，避免先显示旧尺寸纹理再重新分配附件。
                 */
                m_ViewportWidth = static_cast<uint32_t>(viewportSize.x);

                m_ViewportHeight = static_cast<uint32_t>(viewportSize.y);

                /*
                 * SceneRenderer::Render() 返回前已经结束 RenderPass，
                 * 因此 MSAA 颜色已经 Resolve 到可采样的单采样纹理。
                 */
                if (m_SceneRenderer)
                {
                    const std::uintptr_t colorAttachmentHandle =
                            m_SceneRenderer->GetFinalColorAttachmentHandle();

                    // 0 表示没有有效的纹理
                    if (colorAttachmentHandle != 0)
                    {
                        /*
                         * ImGui 的 OpenGL 后端把 ImTextureID 解释为纹理 ID。
                         * 这层转换只出现在客户端 ImGui 显示代码中，
                         * SceneRenderer 本身仍保持跨图形 API。
                         */
                        const ImTextureID textureID = colorAttachmentHandle;

                        ImGui::Image(ImTextureRef(textureID),
                                     viewportSize,
                                     // OpenGL 纹理坐标原点位于左下角，
                                     // ImGui 图像坐标原点位于左上角，因此翻转 V。
                                     ImVec2(0.0f, 1.0f),
                                     ImVec2(1.0f, 0.0f)
                        );
                    }
                }
            }
        }
        ImGui::End();
        // 固定测试姿态，便于比较渲染改动前后的同一场景。
        if (ImGui::Begin("Regression"))
        {
            if (ImGui::Button("Freeze reference pose"))
            {
                m_CubeRotationDegrees = 0.0f;
                m_CubeRotationSpeed = 0.0f;

                m_CameraController.GetCamera().SetPosition(glm::vec3(0.0f, 0.0f, 3.0f));
                m_CameraController.GetCamera().SetRotation(glm::vec3(0.0f, 0.0f, 0.0f));
            }
            if (ImGui::Button("Check Linear/SRGB cache"))
            {
                const auto srgbA = Limen::AssetManager::LoadTexture2D(
                    "textures/checkerboard.png", Limen::TextureColorSpace::SRGB);
                const auto srgbB = Limen::AssetManager::LoadTexture2D(
                    "textures/checkerboard.png", Limen::TextureColorSpace::SRGB);
                const auto linearA = Limen::AssetManager::LoadTexture2D(
                    "textures/checkerboard.png", Limen::TextureColorSpace::Linear);
                const auto linearB = Limen::AssetManager::LoadTexture2D(
                    "textures/checkerboard.png", Limen::TextureColorSpace::Linear);

                const bool cacheOK =
                        srgbA && srgbB && linearA && linearB &&
                        srgbA == srgbB &&
                        linearA == linearB &&
                        srgbA != linearA;

                if (cacheOK)
                    LM_CORE_INFO("Linear/SRGB texture cache: PASS");
                else
                    LM_CORE_ERROR("Linear/SRGB texture cache: FAIL");
            }

            if (ImGui::Button("Check RGBA16F framebuffer"))
            {
                Limen::FramebufferSpecification spec;
                spec.Width = 8;
                spec.Height = 8;
                spec.Attachments = Limen::FramebufferAttachmentSpecification{
                    Limen::FramebufferAttachmentFormat::RGBA16F,
                    Limen::FramebufferAttachmentFormat::Depth24Stencil8
                };

                spec.Samples = 1;
                const auto singleSample = Limen::Framebuffer::Create(spec);

                spec.Samples = 4;

                if (const auto multiSample = Limen::Framebuffer::Create(spec);
                    singleSample && multiSample &&
                    singleSample->GetColorAttachmentHandle() != 0 &&
                    multiSample->GetColorAttachmentHandle() != 0)
                {
                    LM_CORE_INFO("RGBA16F framebuffer allocation: PASS (MSAA {}x)",
                                 multiSample->GetSpecification().Samples);
                } else
                {
                    LM_CORE_ERROR("RGBA16F framebuffer allocation: FAIL");
                }
            }
        }
        ImGui::End();
        //endregion
        if (ImGui::Begin("Post Process"))
        {
            if (m_SceneRenderer)
            {
                float exposure = m_SceneRenderer->GetExposure();

                if (ImGui::DragFloat(
                    "Exposure",
                    &exposure,
                    0.05f,
                    0.0f,
                    8.0f,
                    "%.2f"))
                {
                    if (!m_SceneRenderer->SetExposure(exposure))
                        LM_CORE_WARN("Rejected invalid post-process exposure: {}", exposure);
                }
            }
        }
        ImGui::End();

        if (ImGui::Begin("Lighting")) //初始化ImGUI
        {
            //region Ambient Light
            ImGui::TextUnformatted("Ambient Light");
            /*
             * Scene始终拥有一个AmbientLight，
             * 因此可以直接取得当前数据的副本，不需要句柄。
             */
            Limen::AmbientLight editableAmbientLight = m_Scene.GetAmbientLight();

            bool ambientLightChanged = false;

            ambientLightChanged |= ImGui::ColorEdit3(
                "Color##AmbientLight",
                glm::value_ptr(editableAmbientLight.Color)
            );

            ambientLightChanged |= ImGui::DragFloat(
                "Intensity##AmbientLight",
                &editableAmbientLight.Intensity,
                0.01f,
                0.0f,
                10.0f,
                "%.2f"
            );

            if (ambientLightChanged)
            {
                m_Scene.SetAmbientLight(
                    editableAmbientLight
                );
            }

            //endregion

            //region directional light
            ImGui::Separator();
            ImGui::TextUnformatted("Directional Light");

            /*
             * Getter 返回 const 引用，不能直接交给 ImGui 修改。
             * 因此先复制一份编辑中的光源数据，
             * 修改成功后再通过 Setter 写回 Scene。
             */
            Limen::DirectionalLight editableLight = m_Scene.GetDirectionalLight();
            bool lightChanged = false;
            /*
             * 使用 |= 而不是 ||：
             * 每个 ImGui 控件都必须执行并绘制，
             * 不能因为前一个控件返回 true 就短路后面的控件。
             */
            lightChanged |= ImGui::DragFloat3("Direction##DirectionalLight",
                                              glm::value_ptr(editableLight.Direction),
                                              0.05f, -1.f, 1.f
            );
            lightChanged |= ImGui::ColorEdit3(
                "Color##DirectionalLight",
                glm::value_ptr(editableLight.Color)
            );
            lightChanged |= ImGui::DragFloat(
                "Intensity##DirectionalLight",
                &editableLight.Intensity,
                0.05f,
                0.0f,
                10.0f,
                "%.2f"
            );
            const float directionLengthSquared = glm::dot(editableLight.Direction, editableLight.Direction);
            if (directionLengthSquared <= 0.000000001f)
            {
                ImGui::TextColored(
                    ImVec4(1.0f, 0.35f, 0.35f, 1.0f),
                    "Direction cannot be zero."
                );
            } else if (lightChanged)
                m_Scene.SetDirectionalLight(editableLight);
            //endregion

            //region Point Light
            ImGui::Separator();
            ImGui::TextUnformatted("Point Light");
            Limen::PointLight light;

            /*
             * 通过句柄取得点光源数据副本。
             * ImGui只修改副本，修改成功后再通过SetPointLight写回Scene。
             */
            if (m_Scene.TryGetPointLight(m_PointLightHandle, light))
            {
                bool pointLightChanged = false;

                /*
                 * Position不设置最小值和最大值，
                 * 因为点光源可以位于世界空间中的任意位置。
                 */
                pointLightChanged |= ImGui::DragFloat3(
                    "Position##PointLight",
                    glm::value_ptr(light.Position),
                    0.05f
                );

                pointLightChanged |= ImGui::ColorEdit3(
                    "Color##PointLight",
                    glm::value_ptr(light.Color)
                );

                pointLightChanged |= ImGui::DragFloat(
                    "Intensity##PointLight",
                    &light.Intensity,
                    0.05f,
                    0.0f,
                    100.0f,
                    "%.2f"
                );

                if (pointLightChanged)
                {
                    const bool pointLightUpdated = m_Scene.SetPointLight(m_PointLightHandle, light);

                    LM_CORE_ASSERT(
                        pointLightUpdated,
                        "Failed to update point light"
                    );
                }
            } else
            {
                ImGui::TextColored(
                    ImVec4(1.0f, 0.35f, 0.35f, 1.0f),
                    "Point light handle is invalid."
                );
            }
            //endregion
        }

        //region shadow Depth32F
        // 显示平行光 Shadow Pass 生成的 Depth32F 深度纹理。
        if (ImGui::Begin("Shadow Map"))
        {
            if (m_SceneRenderer)
            {
                const std::uintptr_t shadowMapHandle =
                        m_SceneRenderer->GetShadowMapHandle();
                if (shadowMapHandle != 0)
                {
                    const ImTextureID textureID = shadowMapHandle;

                    ImGui::Image(
                        ImTextureRef(textureID),
                        ImVec2(256.0f, 256.0f),

                        // OpenGL 和 ImGui 的纵向纹理坐标相反。
                        ImVec2(0.0f, 1.0f),
                        ImVec2(1.0f, 0.0f)
                    );
                }
            }
        }

        // 无论 Begin() 返回 true 还是 false，都必须调用 End()。
        ImGui::End();
        //endregion

        if (ImGui::Begin("Render Timings"))
        {
            const Limen::GPUProfileFrameResult *result =
                    Limen::Renderer::GetLatestCompletedGPUProfileFrame();

            if (result == nullptr)
            {
                ImGui::TextUnformatted("GPU profiler unavailable");
            } else if (!result->Valid)
            {
                ImGui::TextUnformatted("Waiting for completed GPU frame...");
            } else
            {
                ImGui::Text(
                    "Completed frame: %llu",
                    static_cast<unsigned long long>(result->FrameIndex)
                );
                ImGui::Text(
                    "GPU timeline: %.3f ms",
                    result->FrameDurationMilliseconds
                );
            }
            ImGui::Separator();
            if (m_LastSceneRenderCPUMilliseconds < 0.0)
                ImGui::TextUnformatted("CPU scene render call: not measured");
            else
            {
                ImGui::Text(
                    "CPU scene render call (latest): %.3f ms",
                    m_LastSceneRenderCPUMilliseconds);
            }
            ImGui::Separator();

            const double cpuFrameWorkMilliseconds =
                    Limen::Application::GetApp().GetLastCPUFrameWorkMilliseconds();

            if (cpuFrameWorkMilliseconds < 0.0)
            {
                ImGui::TextUnformatted("CPU frame work: not measured");
            } else
            {
                ImGui::Text(
                    "CPU frame work (previous): %.3f ms",
                    cpuFrameWorkMilliseconds
                );
            }
        }
        ImGui::End();


        ImGui::End();
    }
} // SandBox
