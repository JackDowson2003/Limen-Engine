#version 410 core

layout(location = 0) out vec4 o_Mask;

uniform int u_IsSelected;

void main()
{
    // 通过深度测试的表面决定这一像素的遮罩值。
    float mask = u_IsSelected != 0 ? 1.0 : 0.0;
    o_Mask = vec4(vec3(mask), 1.0);
}