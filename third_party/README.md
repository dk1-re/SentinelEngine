# 离线依赖

构建使用本地归档。CMake 在解包前核验 SHA-256。图形依赖的配置见 [Graphics.cmake](../cmake/Graphics.cmake)。

| 归档 | 用途 | 许可 |
| --- | --- | --- |
| [GLFW 3.4](https://codeload.github.com/glfw/glfw/tar.gz/refs/tags/3.4) | Win32 窗口、输入和 OpenGL 上下文 | [GLFW](GLFW.LICENSE) |
| [GLM 1.0.1](https://codeload.github.com/g-truc/glm/tar.gz/refs/tags/1.0.1) | 只用其向量、矩阵和变换头文件 | [GLM](GLM.LICENSE) |
| [Lua 5.4.8](https://www.lua.org/ftp/lua-5.4.8.tar.gz) | [静态嵌入](../cmake/Lua.cmake)的脚本虚拟机、编译器与辅助接口 | [MIT](Lua.LICENSE) |
| GoogleTest 1.14.0 | 单元测试 | [GoogleTest](GoogleTest.LICENSE) |
| [Dear ImGui 1.91.9b docking](https://codeload.github.com/ocornut/imgui/tar.gz/refs/tags/v1.91.9b-docking) | 编辑器停靠、绘制和 GLFW / OpenGL 3 后端 | [MIT](ImGui.LICENSE) |
| [nlohmann JSON 3.11.3](https://raw.githubusercontent.com/nlohmann/json/v3.11.3/single_include/nlohmann/json.hpp) | 场景 JSON 编解码，单头文件保存在 json/nlohmann | [MIT](JSON.LICENSE) |

编辑器使用 Windows 本机的微软雅黑、等线、黑体或宋体。发行包不携带系统字体文件。ImGui 由 [ImGui.cmake](../cmake/ImGui.cmake) 从固定版本的本地归档编译。JSON 单头文件 SHA-256 为 `9bea4c8066ef4a1c206b2be5a36302f8926f7fdc6087af5d20b417d0cf103ea6`。

GLFW 归档内另含生成的 GLAD 3.3 加载头文件和 stb_image_write。分别使用其中的 [Khronos 声明](Khronos.LICENSE)和 [stb MIT 声明](stb.LICENSE)。运行时的网格、关卡、着色器与 PPM 纹理由本项目提供。

## GoogleTest

测试依赖来自 [GoogleTest v1.14.0](https://github.com/google/googletest/releases/tag/v1.14.0)。本目录保留了[原始源码归档](https://codeload.github.com/google/googletest/tar.gz/refs/tags/v1.14.0)和 [BSD 许可证](GoogleTest.LICENSE)。

CMake 在本地校验归档并将其解包到构建目录。只有测试目标链接 GoogleTest。设置 `-DBUILD_TESTING=OFF` 可以跳过该依赖。

```text
SHA256  8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7
```

## 本机推理扩展

[llama.cpp b5046](https://codeload.github.com/ggml-org/llama.cpp/zip/refs/tags/b5046) 的源码归档随工程提供，[构建配置](../extensions/local/CMakeLists.txt)只在单独构建模型插件时使用它。[MIT 文本](llama.LICENSE)随插件附带。

| 文件 | SHA-256 |
| --- | --- |
| llama.cpp-b5046.zip | 628626865cdc521bcfcbd3f11dd1ca8a229e13899132847138814e88d060ebf6 |
| qwen2.5-0.5b-instruct-q4_k_m.gguf | 74a4da8c9fdbcd15bd1f6d01d621410d31c6fc00986f5eb687824e7b93d7a9db |

权重来自 [Qwen2.5-0.5B-Instruct-GGUF](https://huggingface.co/Qwen/Qwen2.5-0.5B-Instruct-GGUF/tree/9217f5db79a29953eb74d5343926648285ec7e67)，随本地模型演示包提供，文件在分发时改名为 qwen.gguf。[模型许可](Qwen.LICENSE)取自[原始模型仓库](https://huggingface.co/Qwen/Qwen2.5-0.5B-Instruct/blob/main/LICENSE)。可用哈希校验两种官方分发渠道取得的文件。
