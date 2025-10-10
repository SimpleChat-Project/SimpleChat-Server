set_languages("c++latest")
-- add_requires("msgpack-c")
add_requires("boost", {configs = {thread = true, system = true, serialization = true, context = true, asio = true}})
add_requires("spdlog")
add_requires("stdexec-git")
add_requires("reflect-cpp", {configs = {msgpack = true}})
add_requires("openssl3")
add_requires("sqlite3")
add_requires("sqlgen-git", {configs = {mysql = false, postgres = false, sqlite = true}})
add_requires("flex", {system = false})
add_requires("sodium")
add_requires("gtl")

target("Server")
  if is_plat("windows") then
    set_runtimes("MD")
  end
  add_includedirs("include", { public = false })
  add_files("src/main.cpp", "src/**/*.cpp")
  add_packages("openssl3", "flex", "boost", "stdexec-git", "reflect-cpp", "spdlog", "sqlite3", "sqlgen-git", "sodium", "gtl")


package("stdexec-git")
  set_kind("library", { headeronly = true })
  set_homepage("https://github.com/NVIDIA/stdexec")
  set_description("`std::execution`, the proposed C++ framework for asynchronous and parallel programming. ")
  set_license("Apache-2.0")

  add_urls("https://github.com/Perdixky/stdexec.git")

  add_versions("latest", "main")

  set_policy("package.cmake_generator.ninja", false)

  add_deps("cmake", "boost")

  if on_check then
    on_check("windows", function(package)
      import("core.base.semver")

      local vs_toolset = package:toolchain("msvc"):config("vs_toolset")
      assert(vs_toolset and semver.new(vs_toolset):minor() >= 30, "package(stdexec): need vs_toolset >= v143")
    end)
  end

  on_install("windows", "linux", "macosx", "mingw", "msys", function(package)
    if package:has_tool("cxx", "cl") then
      package:add("cxxflags", "/Zc:__cplusplus", "/Zc:preprocessor")
    end

    local configs = { "-DSTDEXEC_BUILD_EXAMPLES=OFF", "-DSTDEXEC_BUILD_TESTS=OFF", "-DSTDEXEC_ENABLE_ASIO=ON" }
    table.insert(configs, "-DCMAKE_BUILD_TYPE=" .. (package:debug() and "Debug" or "Release"))
    table.insert(configs, "-DBUILD_SHARED_LIBS=" .. (package:config("shared") and "ON" or "OFF"))
    import("package.tools.cmake").install(package, configs)
  end)

  on_test(function(package)
    assert(package:has_cxxincludes("stdexec/execution.hpp", { configs = { languages = "c++23" } }))
    -- assert(package:has_cxxincludes("asioexec/use_sender.hpp", { configs = { languages = "c++23" } }))
    -- assert(package:has_cxxincludes("execpools/asio/asio_thread_pool.hpp", { configs = { languages = "c++23" } }))
  end)

package("sqlgen-git")
    set_homepage("https://github.com/getml/sqlgen")
    set_description("sqlgen is an ORM and SQL query generator for C++-20, similar to Python's SQLAlchemy/SQLModel or Rust's Diesel.")
    set_license("MIT")

    add_urls("https://github.com/Perdixky/sqlgen.git")
    add_versions("latest", "main")

    add_deps("cmake", "reflect-cpp")

    add_configs("mysql", {description = "Enable MySQL Support", default = false, type = "boolean", readonly = true})
    add_configs("postgres", {description = "Enable PostgreSQL Support", default = true})
    add_configs("sqlite", {description = "Enable SQLite Support", default = true})

    if is_plat("windows") then
        add_configs("shared", {description = "Build shared library.", default = false, type = "boolean", readonly = true})
    end

    on_load(function (package)
        if package:config("mysql") then
            package:add("deps", "mariadb-connector-c")
        end
        if package:config("postgres") then
            package:add("deps", "libpq")
        end
        if package:config("sqlite") then
            package:add("deps", "sqlite3")
        end
    end)

    on_check(function (package)
        if package:config("postgres") then
            assert(not package:is_arch("arm64"), "package(%s) does not support arm64", package:name())
        end
    end)

    on_install("windows", "macosx", "linux", "bsd", function (package)
        local configs = {
            "-DSQLGEN_USE_VCPKG=OFF",
        }
        table.insert(configs, "-DSQLGEN_MYSQL=" .. (package:config("mysql") and "ON" or "OFF"))
        table.insert(configs, "-DSQLGEN_POSTGRES=" .. (package:config("postgres") and "ON" or "OFF"))
        table.insert(configs, "-DSQLGEN_SQLITE3=" .. (package:config("sqlite") and "ON" or "OFF"))
        table.insert(configs, "-DCMAKE_BUILD_TYPE=" .. (package:is_debug() and "Debug" or "Release"))
        table.insert(configs, "-DBUILD_SHARED_LIBS=" .. (package:config("shared") and "ON" or "OFF"))
        import("package.tools.cmake").install(package, configs)
    end)

    on_test(function (package)
        if package:config("postgres") then
            assert(package:check_cxxsnippets({test = [[
                #include <sqlgen/postgres.hpp>

                const auto credentials = sqlgen::postgres::Credentials{
                    .user = "username",
                    .password = "password",
                    .host = "localhost",
                    .dbname = "mydb",
                    .port = 5432
                };

                const auto conn = sqlgen::postgres::connect(credentials);
            ]]}, {configs = {languages = "c++20"}}))
        end
        if package:config("sqlite") then
            assert(package:check_cxxsnippets({test = [[
                #include <sqlgen/sqlite.hpp>

                struct User {
                    std::string name;
                    int age;
                };

                void test() {
                    const auto conn = sqlgen::sqlite::connect("test.db");
                    const auto user = User{.name = "John", .age = 30};
                    sqlgen::write(conn, user);
                }
            ]]}, {configs = {languages = "c++20"}}))
        end
        if package:config("mysql") then
            assert(package:check_cxxsnippets({test = [[
                #include <sqlgen/mysql.hpp>

                const auto creds = sqlgen::mysql::Credentials{
                                        .host = "localhost",
                                        .user = "myuser",
                                        .password = "mypassword",
                                        .dbname = "mydatabase"
                                    };

                const auto conn = sqlgen::mysql::connect(creds);
            ]]}, {configs = {languages = "c++20"}}))
        end
    end)

package ("gtl")
  set_kind("library", {headeronly = true})
  set_homepage("https://github.com/greg7mdp/gtl")
  set_description("Greg's Template Library of useful classes.")
  set_license("Apache-2.0")
  set_urls("https://github.com/greg7mdp/gtl.git")

  add_versions("latest", "main")
  add_deps("cmake")
  on_install("windows", "linux", "macosx", "mingw", "msys", function (package)
    local configs = {
    "-DGTL_BUILD_TESTS=OFF",
    "-DGTL_BUILD_EXAMPLES=OFF",
    "-DGTL_BUILD_BENCHMARKS=OFF",
  }
    import("package.tools.cmake").install(package, configs)
  end)

  on_test(function (package)
    assert(package:has_cxxincludes("gtl/phmap.hpp"))
  end)
