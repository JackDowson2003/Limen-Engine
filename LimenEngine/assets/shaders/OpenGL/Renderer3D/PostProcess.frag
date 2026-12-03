#version 410 core

in vec2 v_TexCoord;
layout(location = 0) out vec4 o_Color;

uniform sampler2D u_SceneColor;

uniform float u_Exposure;

uniform sampler2D u_SelectionMask;
uniform int u_HasSelectionMask;

float LinearChannelToSRGB(float linearValue)
{
    linearValue = max(linearValue, 0.0);

    if (linearValue <= 0.0031308)
        return linearValue * 12.92;

    return 1.055 * pow(linearValue, 1.0 / 2.4) - 0.055;
}

vec3 LinearToSRGB(vec3 linearColor)
{
    return vec3(
    LinearChannelToSRGB(linearColor.r),
    LinearChannelToSRGB(linearColor.g),
    LinearChannelToSRGB(linearColor.b)
    );
}

vec3 ToneMapReinhard(vec3 hdrColor)
{
    vec3 nonNegativeColor = max(hdrColor,vec3(0.0));
    return nonNegativeColor / (vec3(1.0) + nonNegativeColor);
}

bool IsSelectionEdge()
{
    // 取 mipmap 0 级的尺寸，减 1 得到最大合法索引 lastPixel
    ivec2 lastPixel = textureSize(u_SelectionMask, 0) - ivec2(1);
    // 找到当前片元对应的遮罩像素
    // 对当前片元坐标做钳制（clamp），得到一个保证合法的整数像素索引
    ivec2 pixel = clamp(ivec2(gl_FragCoord.xy), ivec2(0), lastPixel);

    // 这行直接读取遮罩的一个像素 0 是map层级，r是red通道
    // texelFetch是按整数纹素坐标直接取纹素的操作
    if (texelFetch(u_SelectionMask, pixel, 0).r < 0.5)
        return false;

    const int radius = 2;
    for (int y = -radius; y <= radius; ++y)
    {
        for (int x = -radius; x <= radius; ++x)
        {
            if (x * x + y * y > radius * radius)
                continue;

            // 屏幕边缘也只读取遮罩范围内的像素。
            ivec2 neighbor = clamp(pixel + ivec2(x, y), ivec2(0), lastPixel);
            if (texelFetch(u_SelectionMask, neighbor, 0).r < 0.5)
                return true;
        }
    }
    return false;
}

void main()
{
    vec4 sceneColor = texture(u_SceneColor, v_TexCoord);
    vec3 exposedColor = sceneColor.rgb * u_Exposure;
    vec3 displayLinearColor = ToneMapReinhard(exposedColor);

    // Scene 视口的最终图像不透明；Alpha 不再透出 ImGui 底色。
    //  o_Color = vec4(LinearToSRGB(displayLinearColor), 1.0);
    vec3 displayColor = LinearToSRGB(displayLinearColor);
    if (u_HasSelectionMask != 0 && IsSelectionEdge())
        displayColor = vec3(1.0, 0.55, 0.12);

    o_Color = vec4(displayColor, 1.0);
}