# Repository Guidelines

## 项目结构与模块组织
- include/ - 公开头文件，按域分层: Async, Data, Logic, Server, Utils
- src/ - 与 include 一一对应的实现 (如 include/Utils/Logger.hpp ↔ src/Utils/Logger.cpp)
- security/ - 开发用 TLS 材料 (server.crt, server.key, dh2048.pem)，勿用于生产
- test/ - 测试与数据夹 (如 websocket_capture)
- build/ - 构建产物与运行时文件 (如 build/linux/x86_64/release/Server, database.db, tls_keys.log)
- xmake.lua - 构建脚本; compile_commands.json - 语言服务/工具链索引

## 构建、测试与本地运行
- 配置: `xmake f -m debug` 或 `xmake f -m release`
- 构建: `xmake` (目标名: Server)
- 运行: `xmake run Server` (默认 TLS WebSocket 监听 8080)
- 清理: `xmake clean`
- 生成编译数据库: `xmake project -k compile_commands`

## 代码风格与命名约定
- C++23; 头文件使用 `#pragma once`; 推荐 `auto f() -> T` 的返回类型书写
- 缩进 2 空格; K&R 大括号; 多用 `const` 与 `std::string_view`
- 类型/类: PascalCase; 函数: camelCase; 命名空间: PascalCase; 私有成员: 下划线后缀 (如 `online_users_`)
- 日志: 使用 `log(level, "...", args...)` (见 include/Utils/Logger.hpp)

## 测试指南
- 当前未集成测试目标; 建议在 `test/` 引入 Catch2/doctest, 新增 `target("tests")`
- 命名: `*_test.cpp` (单元) / `*_it.cpp` (集成); 保持夹具小而确定
- 运行: 配置后 `xmake run tests`; 提交前确保关键路径覆盖

## 提交与 Pull Request 指南
- 建议采用 Conventional Commits (`feat:`, `fix:`, `refactor:`, `docs:` 等)
- PR 需包含: 变更说明、动机与影响、运行步骤 (`xmake`, `xmake run Server`), 协议/Schema 变更说明

## 安全与配置提示
- security/ 为开发证书; 生产环境请替换并避免提交真实密钥
- TLS 密钥日志写入 `tls_keys.log`, 仅用于调试; 生产应禁用
- SQLite 文件 `database.db` 生成于工作目录, 属于运行时数据, 不应入库
