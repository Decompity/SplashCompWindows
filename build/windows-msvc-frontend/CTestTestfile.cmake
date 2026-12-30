# CMake generated Testfile for 
# Source directory: D:/SplashComp
# Build directory: D:/SplashComp/build/windows-msvc-frontend
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test([=[nwiiu_pgo_flags_test]=] "C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" "-P" "D:/SplashComp/cmake/nwiiu_pgo_test.cmake")
set_tests_properties([=[nwiiu_pgo_flags_test]=] PROPERTIES  _BACKTRACE_TRIPLES "D:/SplashComp/CMakeLists.txt;16;add_test;D:/SplashComp/CMakeLists.txt;0;")
add_test([=[run_log_tools_test]=] "C:/Users/ruben/AppData/Local/Microsoft/WindowsApps/python3.exe" "-I" "D:/SplashComp/tools/tests/run_log_tools_test.py")
set_tests_properties([=[run_log_tools_test]=] PROPERTIES  _BACKTRACE_TRIPLES "D:/SplashComp/CMakeLists.txt;25;add_test;D:/SplashComp/CMakeLists.txt;0;")
add_test([=[launcher_env_test]=] "C:/Users/ruben/AppData/Local/Microsoft/WindowsApps/python3.exe" "-I" "D:/SplashComp/tools/tests/launcher_env_test.py")
set_tests_properties([=[launcher_env_test]=] PROPERTIES  _BACKTRACE_TRIPLES "D:/SplashComp/CMakeLists.txt;27;add_test;D:/SplashComp/CMakeLists.txt;0;")
add_test([=[pm_shadergate_test]=] "C:/Users/ruben/AppData/Local/Microsoft/WindowsApps/python3.exe" "-I" "D:/SplashComp/tools/tests/pm_shadergate_test.py")
set_tests_properties([=[pm_shadergate_test]=] PROPERTIES  _BACKTRACE_TRIPLES "D:/SplashComp/CMakeLists.txt;29;add_test;D:/SplashComp/CMakeLists.txt;0;")
add_test([=[pm_save_warp_test]=] "C:/Users/ruben/AppData/Local/Microsoft/WindowsApps/python3.exe" "-I" "D:/SplashComp/tools/tests/pm_save_warp_test.py")
set_tests_properties([=[pm_save_warp_test]=] PROPERTIES  _BACKTRACE_TRIPLES "D:/SplashComp/CMakeLists.txt;31;add_test;D:/SplashComp/CMakeLists.txt;0;")
add_test([=[pm_harvest_pipelines_test]=] "C:/Users/ruben/AppData/Local/Microsoft/WindowsApps/python3.exe" "-I" "D:/SplashComp/tools/tests/pm_harvest_pipelines_test.py")
set_tests_properties([=[pm_harvest_pipelines_test]=] PROPERTIES  _BACKTRACE_TRIPLES "D:/SplashComp/CMakeLists.txt;33;add_test;D:/SplashComp/CMakeLists.txt;0;")
add_test([=[pgo_regen_test]=] "C:/Users/ruben/AppData/Local/Microsoft/WindowsApps/python3.exe" "-I" "D:/SplashComp/tools/tests/pgo_regen_test.py")
set_tests_properties([=[pgo_regen_test]=] PROPERTIES  _BACKTRACE_TRIPLES "D:/SplashComp/CMakeLists.txt;35;add_test;D:/SplashComp/CMakeLists.txt;0;")
add_test([=[smoke_all_test]=] "C:/Users/ruben/AppData/Local/Microsoft/WindowsApps/python3.exe" "-I" "D:/SplashComp/tools/tests/smoke_all_test.py")
set_tests_properties([=[smoke_all_test]=] PROPERTIES  _BACKTRACE_TRIPLES "D:/SplashComp/CMakeLists.txt;38;add_test;D:/SplashComp/CMakeLists.txt;0;")
add_test([=[shader_template_convert_test]=] "C:/Users/ruben/AppData/Local/Microsoft/WindowsApps/python3.exe" "-I" "D:/SplashComp/tools/tests/shader_template_convert_test.py")
set_tests_properties([=[shader_template_convert_test]=] PROPERTIES  _BACKTRACE_TRIPLES "D:/SplashComp/CMakeLists.txt;40;add_test;D:/SplashComp/CMakeLists.txt;0;")
subdirs("nWiiUAnalyzer")
subdirs("nWiiURuntime")
subdirs("nWiiURecomp")
