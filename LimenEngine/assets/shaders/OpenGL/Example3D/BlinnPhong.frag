#version 410 core

/**
 * 第一版前向渲染最多处理4个点光源。
 *
 * GLSL普通uniform数组的长度必须是编译期常量，
 * 因此不能直接使用u_PointLightCount作为数组长度。
 */
#define LIMEN_MAX_POINT_LIGHTS 4

layout (location = 0) out vec4 color;

/**
 * Vertex Shader输出并经过光栅化插值的数据。
 */
in vec3 v_WorldNormal;
in vec3 v_WorldPosition;
in vec2 v_TexCoord;
in vec4 v_WorldTangent;

// 当前片元在光源裁剪空间中的位置。
in vec4 v_LightSpacePosition;

/**
 * 相机在世界空间中的位置。
 *
 * 用于计算从着色点指向相机的观察方向v。
 */
uniform vec3 u_CameraPosition;

uniform vec3 u_AmbientReflectance;

/**
 * GAMES101中的材质漫反射系数k_d。
 *
 * 它会与Albedo纹理颜色相乘；
 * 使用白色时不会改变纹理原色。
 */
uniform vec3 u_DiffuseReflectance;

/**
 * GAMES101常量环境光I_a的RGB颜色。
 */
uniform vec3 u_AmbientLightColor;

/**
 * GAMES101常量环境光I_a的强度倍率。
 */
uniform float u_AmbientLightIntensity;

/**
 * 主平行光的光线传播方向。
 *
 * 它表示光从光源射向场景的方向。
 */
uniform vec3 u_DirectionalLightDirection;

/**
 * 主平行光的线性 RGB 颜色。
 */
uniform vec3 u_DirectionalLightColor;

/**
 * 主平行光的亮度倍率。
 */
uniform float u_DirectionalLightIntensity;

// Shadow Pass生成的深度纹理。
uniform sampler2D u_ShadowMap;

/**
 * @brief GAMES101 Blinn-Phong模型中的点光源。
 */
struct PointLight
{
    // 点光源在世界空间中的位置。
    vec3 Position;

    // 点光源发出的线性RGB颜色。
    vec3 Color;

    // 点光源的整体强度倍率。
    float Intensity;
};

/**
 * 当前参与着色的点光源数量。
 *
 * 有效范围为：
 * 0到LIMEN_MAX_POINT_LIGHTS。
 */
uniform int u_PointLightCount;

/**
 * 当前场景中的点光源数组。
 *
 * Shader只读取前u_PointLightCount个元素。
 */
uniform PointLight u_PointLights[LIMEN_MAX_POINT_LIGHTS];

/**
 * 当前材质的Albedo纹理。
 *
 * 当前约定从纹理槽0读取。
 */
uniform sampler2D u_AlbedoTexture;

/**
 * Blinn-Phong高光指数p。
 *
 * 数值越大，高光范围越小、越集中；
 * 数值越小，高光范围越大、越柔和。
 */
uniform float u_Shininess;

/**
 * GAMES101中的材质镜面反射系数k_s。
 *
 * RGB分别控制三个颜色通道反射镜面光的强度。
 */
uniform vec3 u_SpecularColor;

/**
 * 当前材质的切线空间Normal Map。
 *
 * R、G、B通道分别编码法线沿Tangent、Bitangent、Normal的分量。
 * 当前Material约定将该纹理绑定到槽1。
 */
uniform sampler2D u_NormalTexture;

// 每个材质都上传自己的强度。同一 Shader 可以依次绘制不同强度的材质。
uniform float u_NormalStrength;

// 方向和速率在材质上定义，同一场景的所有绘制共享同一时间。
uniform vec2 u_AlbedoUVScroll;
uniform float u_RenderTimeSeconds;

/**
 * @brief 计算一个光源对当前着色点产生的Blinn-Phong直接光照。
 *
 * 这个函数不计算环境光，因为环境光只应在整个片元中计算一次，
 * 不能跟随光源数量重复累加。
 *
 * @param k_d
 * 材质漫反射系数。
 *
 * @param k_s
 * 材质镜面反射系数。
 *
 * @param p
 * Blinn-Phong高光指数。
 *
 * @param n
 * 当前着色点的单位法线。
 *
 * @param l
 * 从当前着色点指向光源的单位方向。
 *
 * @param v
 * 从当前着色点指向相机的单位方向。
 *
 * @param lightIntensityAtPoint
 * 实际到达当前着色点的RGB光照强度。
 *
 * 平行光传入：
 * Color * Intensity
 *
 * 点光源传入：
 * Color * Intensity / r²
 *
 * @return
 * 当前光源产生的漫反射与镜面反射之和。
 */
vec3 EvaluateBlinnPhongDirectLight(
    vec3 k_d,
    vec3 k_s,
    float p,
    vec3 n,
    vec3 l,
    vec3 v,
    vec3 lightIntensityAtPoint
)
{
    float nDotL = max(0.0, dot(n, l));

    // 如果光线在表面背面时，直接光照贡献为0
    if (nDotL <= 0.0)
    return vec3(0.0);

    vec3 h = normalize(v + l);

    // L_d = k_d * I * max(0, n·l)
    vec3 diffuse = k_d * lightIntensityAtPoint * nDotL;

    float nDotH = max(0.0, dot(n, h));

    // L_s = k_s * I * max(0, n·h) ^p
    vec3 specular = k_s * lightIntensityAtPoint * pow(nDotH, p);

    return diffuse + specular;

}

/**
 * @return
 * 0.0：当前片元被光源照亮；
 * 1.0：当前片元处于阴影中。
 */
float CalculateDirectionalShadow(
    vec4 lightSpacePosition,
    vec3 normal,
    vec3 lightDirection
)
{
    // 裁剪空间经过透视除法，得到NDC坐标。
    vec3 projectedCoordinates = lightSpacePosition.xyz / lightSpacePosition.w;

    // OpenGL NDC范围[-1, 1]转换到纹理范围[0, 1]。
    projectedCoordinates = projectedCoordinates * 0.5 + 0.5;

    // 超过光源远平面的片元不计算阴影。
    if (projectedCoordinates.x < 0.0 ||
    projectedCoordinates.x > 1.0 ||
    projectedCoordinates.y < 0.0 ||
    projectedCoordinates.y > 1.0 ||
    projectedCoordinates.z < 0.0 ||
    projectedCoordinates.z > 1.0)
    {
        return 0.0;
    }

    // Shadow Map中光源当时看到的最近深度。
    float closestDepth = texture(u_ShadowMap, projectedCoordinates.xy).r;

    // 当前主场景片元到光源的深度。
    float currentDepth = projectedCoordinates.z;

    // 减少浮点误差造成的Shadow Acne
    // 同一个表面在两次渲染中的深度可能有微小误差
    // so we need to control error in what we can receive
    // 法线与表面到光源方向越接近垂直，表面越倾斜，需要的 bias 越大。
    // if n^t * l = 0, so they're vertical, we need to set a bias for some error caused by precision error
    float bias = max(0.005 * (1.0 - dot(normal, lightDirection)), 0.0005);

    return currentDepth - bias > closestDepth ? 1.0 : 0.0;
}

/**
u_AmbientReflectance
    = k_a
    = 材质属性
    = 物体能反射多少环境光

u_AmbientLightColor × u_AmbientLightIntensity
    = I_a
    = 场景属性
    = 场景中存在多少环境光
*/
void main()
{
/**
     * 对Albedo纹理进行采样。
     *
     * RGB用于材质漫反射系数k_d；
     * Alpha用于最终输出透明度。
     */
    vec4 albedoSample;
    bvec2 scrollingAxes = notEqual(u_AlbedoUVScroll, vec2(0.0));
    if (any(scrollingAxes))
    {
        // 采样向后偏移，图案才会沿正速度方向移动。仅循环参与动画的轴。
        vec2 scrolledUV = v_TexCoord - fract(u_AlbedoUVScroll * u_RenderTimeSeconds);
        vec2 sampleUV = mix(v_TexCoord, fract(scrolledUV), scrollingAxes);
        // 使用折返前的偏导，在周期边界也能选择正确的 mip 层。
        albedoSample = textureGrad(u_AlbedoTexture, sampleUV, dFdx(v_TexCoord), dFdy(v_TexCoord));
    }
    else
        albedoSample = texture(u_AlbedoTexture, v_TexCoord);

    // GAMES101中的材质漫反射系数。
    vec3 k_d = albedoSample.rgb * u_DiffuseReflectance;

    // 当前使用Albedo的15%近似环境光反射系数。
    vec3 k_a = u_AmbientReflectance;

    // 材质镜面反射系数。
    vec3 k_s = u_SpecularColor;

/**
     * Blinn-Phong高光指数。
     *
     * 越大，高光越集中；
     * 越小，高光越宽。
     */
    float p = u_Shininess;

    // 环境光强度I_a。
    vec3 ambientLightIntensity = u_AmbientLightColor * u_AmbientLightIntensity;

/**
     * 平行光强度I。
     *
     * 当前使用平行光，所以没有1/r²距离衰减。
     */
    vec3 lightIntensity = u_DirectionalLightColor * u_DirectionalLightIntensity;

    // 由顶点法线插值得到的当前片元世界空间法线。
    vec3 N = normalize(v_WorldNormal);

    // 插值后的T可能不再与N严格垂直，因此再次正交化。
    vec3 T = v_WorldTangent.xyz;
    T = normalize(T - N * dot(N, T));

    // w编码±1手性；插值后只取符号，恢复为离散的手性值。
    float tangentHandedness =
    v_WorldTangent.w < 0.0
    ? -1.0
    : 1.0;
    // 使用N、T和手性重建世界空间Bitangent。
    vec3 B = normalize(cross(N, T)) * tangentHandedness;

    // GLSL矩阵构造参数是列，因此三列分别为T、B、N。
    mat3 tangentToWorld = mat3(T, B, N);

    vec3 n = N;
    if (u_NormalStrength > 0.0)
    {
        // RGB 解码为切线空间的 XYZ。给 XY 乘强度，再转换到世界空间。
        vec3 tangentSpaceNormal = texture(u_NormalTexture, v_TexCoord).rgb * 2.0 - 1.0;
        // 统一缩放三个分量会在归一化时抵消，并避免大倍率放大中间值。
        tangentSpaceNormal.xy *= min(u_NormalStrength, 1.0);
        tangentSpaceNormal.z /= max(u_NormalStrength, 1.0);
        vec3 worldNormal = tangentToWorld * tangentSpaceNormal;
        if (dot(worldNormal, worldNormal) > 0.0)
            n = normalize(worldNormal);
    }

/*
     * Direction 表示光从光源射向场景；
     * Blinn-Phong 中的 l 表示从表面点指向光源，
     * 因此两者方向相反。
     */
    vec3 l = normalize(-u_DirectionalLightDirection);

/**
     * v：从着色点指向相机的单位方向。
     */
    vec3 v = normalize(u_CameraPosition - v_WorldPosition);

    // L_a = k_a * I_a
    vec3 ambient = k_a * ambientLightIntensity;

    float directionalShadow =
    CalculateDirectionalShadow(
        v_LightSpacePosition,
        n,
        l
    );

    vec3 directionalLightContribution =
    (1.0 - directionalShadow) *
    EvaluateBlinnPhongDirectLight(
        k_d,
        k_s,
        p,
        n,
        l,
        v,
        lightIntensity
    );

/**
     * 所有点光源产生的直接光照总和。
     *
     * 每个点光源的直接光照包含：
     * 漫反射 + 镜面反射。
     */
    vec3 pointLightContribution = vec3(0.0);

    for (int pointLightIndex = 0; pointLightIndex < u_PointLightCount; pointLightIndex++)
    {
        /**
         * 从当前着色点p指向点光源位置的向量。
         *
         * lightVector = lightPosition - fragmentPosition
         */
        vec3 lightVector = u_PointLights[pointLightIndex].Position - v_WorldPosition;

        /**
         * r² = lightVector · lightVector
         *
         * 使用较小的下限，避免着色点恰好位于光源位置时除以0。
         */
        float distanceSquared = max(
            dot(lightVector, lightVector),
            0.0001
        );

        /**
         * l：从当前着色点指向点光源的单位方向。
         *
         * lightVector / length(lightVector)
         * 等价于：
         * lightVector * 1 / sqrt(distanceSquared)
         */
        vec3 pointLightDirection = lightVector * inversesqrt(distanceSquared);

        /**
         * GAMES101中的距离平方反比衰减：
         *
         * I / r²
         */
        vec3 pointLightIntensity =
        u_PointLights[pointLightIndex].Color *
        u_PointLights[pointLightIndex].Intensity /
        distanceSquared;

        /**
         * 当前点光源的l和I/r²已经计算完成，
         * 交给通用函数计算漫反射与镜面反射。
         */
        pointLightContribution +=
        EvaluateBlinnPhongDirectLight(
            k_d,
            k_s,
            p,
            n,
            pointLightDirection,
            v,
            pointLightIntensity
        );
    }

    vec3 linearColor = ambient + directionalLightContribution + pointLightContribution;

    color = vec4(linearColor, albedoSample.a);
}
