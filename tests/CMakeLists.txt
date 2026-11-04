find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Test)

foreach(test RuleEngineTest RuleStoreTest BrowserProfilesTest LauncherTest TargetRegistryTest DefaultBrowserManagerTest
             RedirectUnwrapperTest)
    add_executable(${test} ${test}.cpp)
    target_link_libraries(${test} PRIVATE lobcore Qt6::Test)
    add_test(NAME ${test} COMMAND ${test})
    ecm_mark_as_test(${test})
endforeach()

add_executable(ShortenerResolverTest ShortenerResolverTest.cpp)
target_link_libraries(ShortenerResolverTest PRIVATE lobcore Qt6::Test Qt6::Network)
add_test(NAME ShortenerResolverTest COMMAND ShortenerResolverTest)
set_tests_properties(ShortenerResolverTest PROPERTIES TIMEOUT 60)
ecm_mark_as_test(ShortenerResolverTest)

add_executable(RuleModelTest RuleModelTest.cpp)
target_link_libraries(RuleModelTest PRIVATE lobui Qt6::Test)
add_test(NAME RuleModelTest COMMAND RuleModelTest)
ecm_mark_as_test(RuleModelTest)

add_executable(PickerControllerTest PickerControllerTest.cpp)
target_link_libraries(PickerControllerTest PRIVATE lobui Qt6::Test)
add_test(NAME PickerControllerTest COMMAND PickerControllerTest)
ecm_mark_as_test(PickerControllerTest)

add_executable(LaunchRecorder LaunchRecorder.cpp)
target_link_libraries(LaunchRecorder PRIVATE Qt6::Core)
add_executable(LauncherIntegrationTest LauncherIntegrationTest.cpp)
target_link_libraries(LauncherIntegrationTest PRIVATE lobcore Qt6::Test)
add_dependencies(LauncherIntegrationTest LaunchRecorder)
find_program(DBUS_RUN_SESSION dbus-run-session REQUIRED)
add_test(NAME LauncherIntegrationTest COMMAND ${DBUS_RUN_SESSION} --config-file=${CMAKE_CURRENT_SOURCE_DIR}/dbus-session.conf -- $<TARGET_FILE:LauncherIntegrationTest>)
ecm_mark_as_test(LauncherIntegrationTest)

add_executable(AppSmokeTest AppSmokeTest.cpp)
target_link_libraries(AppSmokeTest PRIVATE Qt6::Test Qt6::DBus)
target_compile_definitions(AppSmokeTest PRIVATE LOB_TEST_BINARY="$<TARGET_FILE:lob>" LOB_VERSION="${PROJECT_VERSION}")
add_dependencies(AppSmokeTest lob LaunchRecorder)
add_test(NAME AppSmokeTest COMMAND ${DBUS_RUN_SESSION} --config-file=${CMAKE_CURRENT_SOURCE_DIR}/dbus-session.conf -- $<TARGET_FILE:AppSmokeTest>)
# The layer-shell case gets its own ctest entry so the run says out loud
# whether it happened. Folded into AppSmokeTest it reports "Passed" either way,
# and a compositor test that silently skipped in CI is worth less than no test:
# it would read as coverage that is not there. SKIP_REGULAR_EXPRESSION makes
# ctest print "Skipped" rather than "Passed" when it did not run.
add_test(NAME LayerShellSmokeTest
         COMMAND ${DBUS_RUN_SESSION} --config-file=${CMAKE_CURRENT_SOURCE_DIR}/dbus-session.conf
                 -- $<TARGET_FILE:AppSmokeTest> paintsThroughLayerShellOnACompositor)
set_tests_properties(LayerShellSmokeTest PROPERTIES
                     SKIP_REGULAR_EXPRESSION "SKIP.*paintsThroughLayerShell"
                     TIMEOUT 60)

set_tests_properties(LauncherIntegrationTest AppSmokeTest PROPERTIES TIMEOUT 30)
ecm_mark_as_test(AppSmokeTest)
