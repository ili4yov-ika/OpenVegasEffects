# 示例与参考资料

<p align="center">
  <a href="README.md">English</a> |
  <a href="README.zh.md">简体中文</a> |
  <a href="README.ja.md">日本語</a> |
  <a href="README.ru.md">Русский</a>
</p>

开发用的资料；这里的内容都不参与构建。

| 文件夹 | 内容 |
|--------|------|
| `VEGAS_Effects/` | 参考应用程序 (VEGAS Effects 5.0.2) 的本地副本：二进制文件、原生 `.hfpl` 插件 (`Plugins/`)、翻译、环境贴图和反编译的源码 (`decompile-src/`)。它**不在仓库中** (`SAMPLES/.gitignore`)；要运行逆向工程工具以及需要参考程序插件的测试，请把已安装的副本放在这里 |
| [`vegfx_projects/`](vegfx_projects/) | 示例包括 `project_1`（在参考程序中制作的 2D 项目）、`project_2`（3D 模型）和 [`project_3`](vegfx_projects/project_3/)（旋转立方体的五个面显示文字，另一个面播放正方形视频，配有两条带音频特效的音乐轨道）。立方体项目由测试 `buildProject3` 生成。 |
| [`screenshots/`](screenshots/) | 参考程序的截图及逐像素分析，是界面的依据 |

示例项目的媒体文件 (`*.mp3`、`*.mp4`、`*.png`、`*.psd`) 除非特意添加，否则会被
`vegfx_projects/.gitignore` 忽略。
