cmake_minimum_required(VERSION 3.21)
project(Zabot VERSION 0.6.4 LANGUAGES CXX)

# Installed programs look for the libraries that come with them (packaging/user/install.sh).
if(NOT DEFINED CMAKE_INSTALL_RPATH)
    set(CMAKE_INSTALL_RPATH "$ORIGIN/../lib")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_OPTIMIZE_DEPENDENCIES ON)

option(ZABOT_BUILD_APP "Build the QML app (needs WebEngine, PDF, WebChannel and Positioning)" ON)
option(ZABOT_BUILD_TESTS "Build the tests and register them with CTest" ON)
option(ZABOT_WARNINGS_AS_ERRORS "Compile src/core/goals and src/tools with -Wall -Wextra -Wpedantic -Werror (used by CI)" OFF)

if(ZABOT_BUILD_APP)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Svg Sql Network WebEngineQuick PdfQuick)
    find_package(OpenSSL REQUIRED)
else()
    find_package(Qt6 6.5 REQUIRED COMPONENTS Core)
endif()
find_package(PkgConfig REQUIRED)
pkg_check_modules(SQLITE3 REQUIRED IMPORTED_TARGET sqlite3)
pkg_check_modules(SYSTEMD IMPORTED_TARGET libsystemd)
pkg_check_modules(LIBCRYPTO IMPORTED_TARGET libcrypto)
qt_standard_project_setup(REQUIRES 6.5)

# Continuous-goal engine (ADR-0010): QtCore only, no UI.
qt_add_library(zabotgoals STATIC
    src/core/AcpClient.h
    src/core/AcpClient.cpp
    src/core/accounts/AccountEnv.h
    src/core/accounts/AccountEnv.cpp
    src/core/accounts/AgentLaunch.h
    src/core/accounts/AgentLaunch.cpp
    src/core/util/Async.h
    src/core/util/Command.h
    src/core/util/Command.cpp
    src/core/goals/AgentSlot.h
    src/core/goals/AgentSlot.cpp
    src/core/goals/Git.h
    src/core/goals/Git.cpp
    src/core/goals/GoalControl.h
    src/core/goals/GoalControl.cpp
    src/core/goals/GoalEngine.h
    src/core/goals/GoalEngine.cpp
    src/core/goals/AdaptiveSwarm.cpp
    src/core/goals/GoalCooperation.cpp
    src/core/goals/AdaptiveSwarm.h
    src/core/goals/GoalSpec.h
    src/core/goals/GoalSpec.cpp
    src/core/goals/ProcessTask.h
    src/core/goals/ProcessTask.cpp
    src/core/router/ModelCatalog.h
    src/core/router/ModelCatalog.cpp
    src/core/goals/RunSupport.h
    src/core/goals/RunSupport.cpp
    src/core/goals/RunStore.h
    src/core/goals/RunStore.cpp
    src/core/goals/Sandbox.h
    src/core/goals/Sandbox.cpp
    src/core/i18n/Translator.h
    src/core/i18n/Translator.cpp
)
target_include_directories(zabotgoals PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(zabotgoals PUBLIC Qt6::Core)

# Dynamic multi-agent graph orchestrator (ADR-0015): QtCore only, no UI.
qt_add_library(zabotorch STATIC
    src/core/bus/AgentBus.h
    src/core/bus/AgentBus.cpp
    src/core/hub/HubServer.h
    src/core/hub/HubServer.cpp
    src/core/orchestrator/OrchestratorConfig.h
    src/core/orchestrator/OrchestratorConfig.cpp
    src/core/orchestrator/OrchestratorEngine.h
    src/core/orchestrator/OrchestratorEngine.cpp
    src/core/orchestrator/OrchestratorStore.h
    src/core/orchestrator/OrchestratorStore.cpp
    src/core/orchestrator/TaskGraph.h
    src/core/orchestrator/TaskGraph.cpp
    src/core/pool/AgentPool.h
    src/core/pool/AgentPool.cpp
    src/core/router/AgentRouter.h
    src/core/router/AgentRouter.cpp
    src/core/router/CatalogSync.h
    src/core/router/CatalogSync.cpp
    src/core/router/ModelScoringEngine.h
    src/core/router/ModelScoringEngine.cpp
    src/core/router/QuotaFeed.h
    src/core/router/QuotaFeed.cpp
    src/core/workspace/WorkspaceManager.h
    src/core/workspace/WorkspaceManager.cpp
    src/core/workspace/FolderSync.h
    src/core/workspace/FolderSync.cpp
    src/core/workspace/Slots.h
    src/core/workspace/Slots.cpp
    src/core/workspace/Cleanup.h
    src/core/workspace/Cleanup.cpp
    src/core/research/PaperCatalog.h
    src/core/research/PaperCatalog.cpp
    src/core/research/ProgramArchive.h
    src/core/research/ProgramArchive.cpp
    src/core/research/ProofEngine.h
    src/core/research/ProofEngine.cpp
    src/core/research/ResearchLoop.h
    src/core/research/ResearchLoop.cpp
)
target_include_directories(zabotorch PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(zabotorch PUBLIC zabotgoals Qt6::Core)

# Enterprise foundation library (ADR-0016): i18n, secrets, SQLite store, audit, policy, sandbox helpers,
# ACP mediation, CoreApi, lightweight client, and daemon RPC server. QtCore + sqlite3 (+ optional libsystemd).
qt_add_library(zabotcore STATIC
    src/core/CoreApi.h
    src/core/InProcessCore.h
    src/core/InProcessCore.cpp
    src/core/secrets/SecretVault.h
    src/core/secrets/SecretVault.cpp
    src/core/store/Database.h
    src/core/store/Database.cpp
    src/core/store/Migrator.h
    src/core/store/Migrator.cpp
    src/core/store/BlobStore.h
    src/core/store/BlobStore.cpp
    src/core/store/StoreWriter.h
    src/core/store/StoreWriter.cpp
    src/core/store/LegacyImporter.h
    src/core/store/LegacyImporter.cpp
    src/core/store/ModelTelemetryStore.h
    src/core/store/ModelTelemetryStore.cpp
    src/core/audit/AuditLog.h
    src/core/audit/AuditLog.cpp
    src/core/policy/ConnectorGate.h
    src/core/policy/ConnectorGate.cpp
    src/core/policy/PolicyEngine.h
    src/core/policy/PolicyEngine.cpp
    src/core/sandbox/NetProxy.h
    src/core/sandbox/NetProxy.cpp
    src/core/sandbox/SystemdScope.h
    src/core/sandbox/SystemdScope.cpp
    src/core/acp/AcpTerminalHost.h
    src/core/acp/AcpTerminalHost.cpp
    src/core/router/CatalogSignature.h
    src/core/router/CatalogSignature.cpp
    src/core/scm/ScmProvider.h
    src/core/scm/ScmProvider.cpp
    src/core/dev/DevStore.h
    src/core/dev/DevStore.cpp
    src/core/dev/Delivery.h
    src/core/dev/Delivery.cpp
    src/core/dev/DevService.h
    src/core/dev/DevService.cpp
    src/core/dev/DevSession.h
    src/core/dev/DevSession.cpp
    src/core/dev/Github.h
    src/core/dev/Github.cpp
    src/core/dev/MemoryClient.h
    src/core/dev/MemoryClient.cpp
    src/core/dev/Offer.h
    src/core/dev/Offer.cpp
    src/client/ClientStore.h
    src/client/ClientStore.cpp
    src/client/LocalCore.h
    src/client/LocalCore.cpp
    src/client/RemoteCore.h
    src/client/RemoteCore.cpp
    src/client/SshTunnel.h
    src/client/SshTunnel.cpp
    src/daemon/RpcServer.h
    src/daemon/RpcServer.cpp
    src/ui/viewmodels/EnterpriseProxies.h
    src/ui/viewmodels/EnterpriseProxies.cpp
)
target_include_directories(zabotcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(zabotcore PUBLIC zabotgoals zabotorch Qt6::Core PkgConfig::SQLITE3)
if(SYSTEMD_FOUND)
    target_compile_definitions(zabotcore PUBLIC ZABOT_HAVE_SYSTEMD=1)
    target_link_libraries(zabotcore PUBLIC PkgConfig::SYSTEMD)
endif()
if(LIBCRYPTO_FOUND)
    target_compile_definitions(zabotcore PUBLIC ZABOT_HAVE_LIBCRYPTO=1)
    target_link_libraries(zabotcore PUBLIC PkgConfig::LIBCRYPTO)
endif()

add_executable(zabot-sandbox src/tools/zabot-sandbox/main.cpp)
install(TARGETS zabot-sandbox RUNTIME DESTINATION bin)

qt_add_executable(zabotd src/daemon/main.cpp)
target_link_libraries(zabotd PRIVATE zabotcore zabotorch zabotgoals Qt6::Core)
install(TARGETS zabotd RUNTIME DESTINATION bin)

qt_add_executable(zabotctl
    src/tools/zabotctl/main.cpp
    src/tools/zabotctl/AcpServer.h
    src/tools/zabotctl/AcpServer.cpp
    src/tools/zabotctl/CatalogCommands.h
    src/tools/zabotctl/CatalogCommands.cpp
    src/tools/zabotctl/DevCommands.h
    src/tools/zabotctl/DevCommands.cpp
    src/tools/zabotctl/EnterpriseCommands.h
    src/tools/zabotctl/EnterpriseCommands.cpp
    src/tools/zabotctl/HubBridge.h
    src/tools/zabotctl/HubBridge.cpp
    src/tools/zabotctl/ResearchCommands.h
    src/tools/zabotctl/ResearchCommands.cpp
)
target_link_libraries(zabotctl PRIVATE zabotcore zabotorch zabotgoals)
install(TARGETS zabotctl RUNTIME DESTINATION bin)

# Strict warnings only for the code that is clean today (goal engine, orchestrator, enterprise core, daemon, client and tools);
# the monolith and AcpClient.cpp are not covered. Set per source file so moc output and other sources keep the defaults.
if(ZABOT_WARNINGS_AS_ERRORS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    file(GLOB ZABOT_STRICT_SOURCES CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/accounts/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/dev/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/util/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/goals/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/bus/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/hub/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/orchestrator/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/pool/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/router/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/workspace/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/research/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/i18n/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/secrets/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/store/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/audit/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/policy/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/sandbox/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/acp/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/scm/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/InProcessCore.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/client/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/daemon/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/viewmodels/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/dev/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/tools/*/*.cpp)
    set_source_files_properties(${ZABOT_STRICT_SOURCES} PROPERTIES
        COMPILE_OPTIONS "-Wall;-Wextra;-Wpedantic;-Werror")
endif()

# The programs look for the model catalog in share/zabot-orq, next to bin/ when installed and in the build folder here.
configure_file(docs/benchmarks/model-catalog.json ${CMAKE_CURRENT_BINARY_DIR}/share/zabot-orq/model-catalog.json COPYONLY)
install(FILES docs/benchmarks/model-catalog.json DESTINATION share/zabot-orq)

if(ZABOT_BUILD_APP)

set(ZABOT_SOURCES
    src/main.cpp
    src/core/AppItems.h
    src/core/AppItems.cpp
    src/core/Bots.h
    src/core/Bots.cpp
    src/core/Chat.h
    src/core/Chat.cpp
    src/core/Features.h
    src/core/Features.cpp
    src/core/ImageProviders.h
    src/core/ImageProviders.cpp
    src/core/MarkdownSupport.h
    src/core/MarkdownSupport.cpp
    src/core/Util.h
    src/ui/dev/DevViewModel.h
    src/ui/dev/DevViewModel.cpp
    src/ui/dev/DevSessionModel.h
    src/ui/dev/DevSessionModel.cpp
)

qt_add_executable(zabot ${ZABOT_SOURCES})

file(GLOB_RECURSE ZABOT_QML_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/qml/*.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/qml/*.js)
set_source_files_properties(ui/qml/theme/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set_source_files_properties(${ZABOT_QML_FILES} PROPERTIES QT_QML_SKIP_CACHEGEN TRUE)

qt_add_qml_module(zabot
    URI Zabot
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    QML_FILES ${ZABOT_QML_FILES}
)

file(GLOB_RECURSE ZABOT_ASSETS
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/*.svg
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/*.json
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/*.html)
qt_add_resources(zabot "zabot_assets"
    PREFIX "/assets"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets"
    FILES ${ZABOT_ASSETS}
)

target_link_libraries(zabot PRIVATE
    zabotcore
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Svg
    Qt6::Sql
    Qt6::Network
    Qt6::WebEngineQuick
    Qt6::PdfQuick
    OpenSSL::Crypto
    util
)

install(TARGETS zabot BUNDLE DESTINATION . RUNTIME DESTINATION bin)
endif()

if(ZABOT_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    qt_add_executable(tst_goalspec tests/goals/tst_goalspec.cpp)
    target_link_libraries(tst_goalspec PRIVATE zabotgoals Qt6::Test)
    add_test(NAME goals_unit COMMAND tst_goalspec)
    set_tests_properties(goals_unit PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(tst_orchestrator tests/orchestrator/tst_orchestrator.cpp)
    target_link_libraries(tst_orchestrator PRIVATE zabotcore zabotorch zabotgoals Qt6::Test)
    add_test(NAME orchestrator_unit COMMAND tst_orchestrator)
    set_tests_properties(orchestrator_unit PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(tst_research tests/research/tst_research.cpp)
    target_link_libraries(tst_research PRIVATE zabotcore zabotorch zabotgoals Qt6::Test)
    add_test(NAME research_unit COMMAND tst_research)
    set_tests_properties(research_unit PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(tst_enterprise tests/enterprise/tst_enterprise.cpp)
    target_link_libraries(tst_enterprise PRIVATE zabotcore zabotorch zabotgoals Qt6::Test)
    add_test(NAME enterprise_unit COMMAND tst_enterprise)
    set_tests_properties(enterprise_unit PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(tst_autorouter tests/router/tst_autorouter.cpp)
    target_link_libraries(tst_autorouter PRIVATE zabotcore zabotorch zabotgoals Qt6::Test)
    add_test(NAME autorouter_unit COMMAND tst_autorouter)
    set_tests_properties(autorouter_unit PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(tst_connector_gate tests/connectors/tst_connector_gate.cpp)
    target_link_libraries(tst_connector_gate PRIVATE zabotcore zabotorch zabotgoals Qt6::Test)
    target_compile_definitions(tst_connector_gate PRIVATE ZABOT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME connector_gate_unit COMMAND tst_connector_gate)
    set_tests_properties(connector_gate_unit PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(tst_dev tests/dev/tst_dev.cpp)
    target_link_libraries(tst_dev PRIVATE zabotcore zabotorch zabotgoals Qt6::Test)
    add_test(NAME dev_unit COMMAND tst_dev)
    set_tests_properties(dev_unit PROPERTIES TIMEOUT 120 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(tst_workspace tests/dev/tst_workspace.cpp tests/dev/TestRepo.h)
    target_link_libraries(tst_workspace PRIVATE zabotcore zabotorch zabotgoals Qt6::Test)
    add_test(NAME workspace_unit COMMAND tst_workspace)
    set_tests_properties(workspace_unit PROPERTIES TIMEOUT 120 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(tst_session tests/dev/tst_session.cpp tests/dev/TestRepo.h)
    target_link_libraries(tst_session PRIVATE zabotcore zabotorch zabotgoals Qt6::Test)
    target_compile_definitions(tst_session PRIVATE ZABOT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_dependencies(tst_session zabotctl)
    foreach(part RANGE 1 3)
        add_test(NAME dev_sessions_${part} COMMAND tst_session --part ${part}/3)
        set(dev_sessions_cost 25)
        if(part EQUAL 3)
            set(dev_sessions_cost 10)
        endif()
        set_tests_properties(dev_sessions_${part} PROPERTIES TIMEOUT 400 COST ${dev_sessions_cost} ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()

    find_package(Python3 COMPONENTS Interpreter)

    # The chat view model with a fake agent and a fake app. Needs the Qt modules of the UI, but not WebEngine.
    find_package(Qt6 6.5 QUIET OPTIONAL_COMPONENTS Gui Qml Quick QuickControls2 Svg Sql Network)
    if(Python3_FOUND AND TARGET Qt6::Quick AND TARGET Qt6::QuickControls2 AND TARGET Qt6::Svg AND TARGET Qt6::Sql)
        find_package(OpenSSL REQUIRED)
        # Compile the monolith compatibility sources in parallel with zabotctl (no dependency on zabotctl).
        qt_add_library(zabot_chat_compat STATIC
            src/core/AppItems.h
            src/core/AppItems.cpp
            src/core/Bots.h
            src/core/Bots.cpp
            src/core/Chat.h
            src/core/Chat.cpp
            src/core/Features.h
            src/core/Features.cpp
            src/core/ImageProviders.h
            src/core/ImageProviders.cpp
            src/core/MarkdownSupport.h
            src/core/MarkdownSupport.cpp
        )
        target_link_libraries(zabot_chat_compat PUBLIC zabotcore zabotorch zabotgoals Qt6::Gui Qt6::Qml Qt6::Quick
                              Qt6::QuickControls2 Qt6::Svg Qt6::Sql Qt6::Network OpenSSL::Crypto util)
        qt_add_executable(tst_connector_chat tests/connectors/tst_connector_chat.cpp)
        target_link_libraries(tst_connector_chat PRIVATE zabot_chat_compat Qt6::Test)
        target_compile_definitions(tst_connector_chat PRIVATE ZABOT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
                                   ZABOT_PYTHON="${Python3_EXECUTABLE}")
        add_dependencies(tst_connector_chat zabotctl)
        add_test(NAME connector_chat COMMAND tst_connector_chat)
        set_tests_properties(connector_chat PROPERTIES TIMEOUT 180 COST 40 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

        # Dev screen (ADR-0022): its view models on a real core with fake agents.
        qt_add_executable(tst_dev_view
            tests/dev/tst_dev_view.cpp
            src/ui/dev/DevViewModel.h
            src/ui/dev/DevViewModel.cpp
            src/ui/dev/DevSessionModel.h
            src/ui/dev/DevSessionModel.cpp
        )
        target_link_libraries(tst_dev_view PRIVATE zabotcore zabotorch zabotgoals Qt6::Gui Qt6::Qml Qt6::Test)
        target_compile_definitions(tst_dev_view PRIVATE ZABOT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_dependencies(tst_dev_view zabotctl zabot-sandbox)
        add_test(NAME dev_view COMMAND tst_dev_view)
        set_tests_properties(dev_view PROPERTIES TIMEOUT 180 COST 8 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

        # The planets and logos as Qt draws them.
        qt_add_executable(tst_icons tests/ui/tst_icons.cpp src/core/ImageProviders.h src/core/ImageProviders.cpp src/core/Util.h)
        file(GLOB ICON_FILES "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/icons/*.svg" "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/logos/*.svg")
        qt_add_resources(tst_icons "icons" PREFIX "/assets" BASE "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets" FILES ${ICON_FILES})
        target_link_libraries(tst_icons PRIVATE Qt6::Quick Qt6::Svg Qt6::Test)
        add_test(NAME icons_unit COMMAND tst_icons)
        set_tests_properties(icons_unit PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    else()
        message(STATUS "connector_chat not built: it needs Python 3 and Qt Quick, QuickControls2, Svg and Sql")
    endif()

    if(Python3_FOUND)
        add_test(NAME dev_kill
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/dev/test_dev_kill.py
                         --zabotctl $<TARGET_FILE:zabotctl> --zabotd $<TARGET_FILE:zabotd>)
        set_tests_properties(dev_kill PROPERTIES TIMEOUT 300 COST 8)
        # The cases do not depend on each other: `ctest -j` runs the parts side by side.
        foreach(part RANGE 1 4)
            add_test(NAME goals_e2e_${part}
                     COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/goals/test_goal_loop.py
                             --zabotctl $<TARGET_FILE:zabotctl> --part ${part}/4)
            set_tests_properties(goals_e2e_${part} PROPERTIES TIMEOUT 600 COST 20)
        endforeach()
        add_test(NAME orchestrator_e2e
                 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/orchestrator/test_orchestrator_e2e.py
                         --zabotctl $<TARGET_FILE:zabotctl>)
        set_tests_properties(orchestrator_e2e PROPERTIES TIMEOUT 300 COST 8)
        add_test(NAME rsi_e2e
                 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/orchestrator/test_rsi_e2e.py
                         --zabotctl $<TARGET_FILE:zabotctl>)
        set_tests_properties(rsi_e2e PROPERTIES TIMEOUT 300 COST 8)
        add_test(NAME research_e2e
                 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/research/test_research_e2e.py
                         --zabotctl $<TARGET_FILE:zabotctl>)
        set_tests_properties(research_e2e PROPERTIES TIMEOUT 180 COST 8)
        add_test(NAME enterprise_e2e
                 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/enterprise/test_sandbox_and_daemon_e2e.py
                         --zabotctl $<TARGET_FILE:zabotctl>
                         --zabotd $<TARGET_FILE:zabotd>
                         --zabot-sandbox $<TARGET_FILE:zabot-sandbox>)
        set_tests_properties(enterprise_e2e PROPERTIES TIMEOUT 180)
        add_test(NAME autorouter_e2e
                 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/router/test_auto_router_e2e.py
                         --zabotctl $<TARGET_FILE:zabotctl>)
        set_tests_properties(autorouter_e2e PROPERTIES TIMEOUT 180)
        add_test(NAME harness_contracts
                 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/goals/test_harness_contracts.py)
        add_test(NAME adaptive_compare
                 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/goals/test_compare_adaptive.py)
        add_test(NAME bench_probe
                 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/goals/test_bench_probe.py)
        set_tests_properties(bench_probe PROPERTIES TIMEOUT 120 COST 8)
        add_test(NAME self_evolve_unit
                 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/self_evolve.py self-test)
        set_tests_properties(self_evolve_unit PROPERTIES TIMEOUT 30)
        add_test(NAME research_evolve_unit
                 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/research_evolve.py self-test)
        set_tests_properties(research_evolve_unit PROPERTIES TIMEOUT 30)
    endif()
endif()
