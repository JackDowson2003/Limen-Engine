#version 410

layout(location = 0) in vec3 a_Position;

uniform mat4 u_ViewProjection;
uniform mat4 u_Transform;

void main()
{
    // 使用视口相机和每个部件的世界变换，让遮罩与主画面对齐。
    gl_Position = u_ViewProjection * u_Transform * vec4(a_Position, 1.0);
}