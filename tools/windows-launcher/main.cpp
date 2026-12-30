#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <commdlg.h>
#include <shlobj.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr wchar_t kWindowClass[] = L"SplashCompLauncherWindow";
constexpr wchar_t kWindowTitle[] = L"SplashComp - Lanzador de Windows";
constexpr UINT kAppendLogMessage = WM_APP + 1;
constexpr UINT kProcessFinishedMessage = WM_APP + 2;
constexpr UINT kRunnerLocatedMessage = WM_APP + 3;
constexpr int kInputEdit = 101;
constexpr int kOutputEdit = 102;
constexpr int kRunnerEdit = 103;
constexpr int kLogEdit = 104;
constexpr int kChooseInput = 201;
constexpr int kChooseTitleFolder = 202;
constexpr int kChooseOutput = 203;
constexpr int kChooseRunner = 204;
constexpr int kRunNative = 206;
constexpr int kClearLog = 207;
constexpr int kBuildNative = 208;
constexpr int kVerifyLauncher = 209;
constexpr size_t kMaxPath = 32768;

enum class ProcessKind {
    prepare_runner,
    launch_game,
};

struct App {
    HWND window{};
    HWND input{};
    HWND output{};
    HWND runner{};
    HWND log{};
    HWND status{};
    HWND verify_button{};
    HWND build_button{};
    HWND run_button{};
    HWND choose_runner_button{};
    bool running{};
    std::thread worker;
};

App g_app;
constexpr wchar_t kRepoRoot[] = NWIIU_REPO_ROOT;

std::wstring read_control(HWND control) {
    const int length = GetWindowTextLengthW(control);
    std::wstring value(static_cast<size_t>(length) + 1, L'\0');
    const int copied = GetWindowTextW(control, value.data(), length + 1);
    value.resize(static_cast<size_t>(std::max(copied, 0)));
    return value;
}

std::wstring quote_argument(std::wstring_view argument) {
    std::wstring result{L"\""};
    size_t backslashes = 0;
    for (const wchar_t ch : argument) {
        if (ch == L'\\') {
            ++backslashes;
        } else if (ch == L'"') {
            result.append(backslashes * 2 + 1, L'\\');
            result.push_back(L'"');
            backslashes = 0;
        } else {
            result.append(backslashes, L'\\');
            backslashes = 0;
            result.push_back(ch);
        }
    }
    result.append(backslashes * 2, L'\\');
    result.push_back(L'"');
    return result;
}

std::wstring command_line(const fs::path& executable,
                          const std::vector<std::wstring>& arguments) {
    std::wstring result = quote_argument(executable.native());
    for (const auto& argument : arguments) {
        result.push_back(L' ');
        result += quote_argument(argument);
    }
    return result;
}

std::wstring lower_extension(const fs::path& path) {
    std::wstring extension = path.extension().native();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](wchar_t ch) { return static_cast<wchar_t>(towlower(ch)); });
    return extension;
}

fs::path absolute_normalized(const std::wstring& value) {
    if (value.empty()) {
        throw std::runtime_error("Selecciona una carpeta de output.");
    }
    return fs::absolute(fs::path(value)).lexically_normal();
}

void append_log(std::wstring text);

bool is_same_or_child_path(const fs::path& parent, const fs::path& child) {
    std::wstring parent_text = fs::absolute(parent).lexically_normal().native();
    std::wstring child_text = fs::absolute(child).lexically_normal().native();
    if (parent_text.empty() || child_text.empty()) {
        return false;
    }
    if (parent_text.back() != L'\\' && parent_text.back() != L'/') {
        parent_text.push_back(L'\\');
    }
    if (child_text.size() + 1 == parent_text.size()) {
        parent_text.pop_back();
    }
    if (CompareStringOrdinal(child_text.data(),
                             static_cast<int>(child_text.size()),
                             parent_text.data(),
                             static_cast<int>(parent_text.size()), TRUE) ==
        CSTR_EQUAL) {
        return true;
    }
    return child_text.size() >= parent_text.size() &&
           CompareStringOrdinal(child_text.data(),
                                static_cast<int>(parent_text.size()),
                                parent_text.data(),
                                static_cast<int>(parent_text.size()), TRUE) ==
               CSTR_EQUAL;
}

bool is_same_path(const fs::path& left, const fs::path& right) {
    const std::wstring left_text =
        fs::absolute(left).lexically_normal().native();
    const std::wstring right_text =
        fs::absolute(right).lexically_normal().native();
    return CompareStringOrdinal(
               left_text.data(), static_cast<int>(left_text.size()),
               right_text.data(), static_cast<int>(right_text.size()), TRUE) ==
           CSTR_EQUAL;
}

fs::path resolve_title_input(const fs::path& selected) {
    std::error_code error;
    if (!fs::is_directory(selected, error)) {
        return selected;
    }

    for (const auto& candidate : {
             selected / L"code" / L"main.rpx",
             selected / L"code" / L"cking.rpx",
             selected / L"main.rpx"}) {
        error.clear();
        if (fs::is_regular_file(candidate, error)) {
            return candidate;
        }
    }
    throw std::runtime_error(
        "No se encontró code\\main.rpx, code\\cking.rpx ni main.rpx en la carpeta.");
}

bool directory_has_entries(const fs::path& directory) {
    std::error_code error;
    fs::directory_iterator it(directory, error);
    if (error) {
        throw std::runtime_error("No se puede inspeccionar la carpeta de salida.");
    }
    return it != fs::directory_iterator{};
}

std::string cmake_cache_value(const fs::path& cache, std::string_view key) {
    std::ifstream input(cache);
    if (!input) {
        throw std::runtime_error(
            "No se encontró la configuración build\\windows-msvc. Compila primero el core de Windows.");
    }
    const std::string prefix = std::string(key) + ':';
    std::string line;
    while (std::getline(input, line)) {
        if (line.starts_with(prefix)) {
            const size_t equals = line.find('=');
            if (equals != std::string::npos && equals + 1 < line.size()) {
                return line.substr(equals + 1);
            }
        }
    }
    throw std::runtime_error(
        "Falta " + std::string(key) +
        " en build\\windows-msvc\\CMakeCache.txt. Reconfigura el core con el preset de Windows.");
}

fs::path path_from_utf8(std::string_view value) {
    std::u8string utf8;
    utf8.reserve(value.size());
    for (const unsigned char byte : value) {
        utf8.push_back(static_cast<char8_t>(byte));
    }
    fs::path result(utf8);
    result.make_preferred();
    return result;
}

struct WindowsBuildTools {
    fs::path cmake;
    fs::path ninja;
    fs::path c_compiler;
    fs::path cxx_compiler;
    fs::path vcvars;
    fs::path toolchain;
    fs::path installed_packages;
    fs::path vcpkg;
};

WindowsBuildTools load_windows_build_tools(const fs::path& repo_root) {
    const fs::path cache =
        repo_root / L"build" / L"windows-msvc" / L"CMakeCache.txt";
    WindowsBuildTools tools{
        path_from_utf8(cmake_cache_value(cache, "CMAKE_COMMAND")),
        path_from_utf8(cmake_cache_value(cache, "CMAKE_MAKE_PROGRAM")),
        path_from_utf8(cmake_cache_value(cache, "CMAKE_C_COMPILER")),
        path_from_utf8(cmake_cache_value(cache, "CMAKE_CXX_COMPILER")),
        {},
        path_from_utf8(cmake_cache_value(cache, "CMAKE_TOOLCHAIN_FILE")),
        path_from_utf8(cmake_cache_value(cache, "VCPKG_INSTALLED_DIR")),
        {}};
    if (cmake_cache_value(cache, "CMAKE_GENERATOR") != "Ninja") {
        throw std::runtime_error(
            "El core de Windows debe estar configurado con el generador Ninja.");
    }
    if (cmake_cache_value(cache, "VCPKG_TARGET_TRIPLET") != "x64-windows") {
        throw std::runtime_error(
            "El runner Windows requiere el triplet vcpkg x64-windows.");
    }
    if (!fs::is_regular_file(tools.cmake)) {
        throw std::runtime_error(
            "No se encontró CMake en la ruta guardada por el core.");
    }
    if (!fs::is_regular_file(tools.ninja)) {
        throw std::runtime_error(
            "No se encontró Ninja en la ruta guardada por el core.");
    }
    if (!fs::is_regular_file(tools.c_compiler) ||
        !fs::is_regular_file(tools.cxx_compiler)) {
        throw std::runtime_error(
            "No se encontró el compilador MSVC guardado por el core.");
    }
    if (!fs::is_directory(tools.installed_packages)) {
        throw std::runtime_error(
            "No se encontró el directorio de paquetes vcpkg del core.");
    }
    if (!fs::is_regular_file(tools.toolchain)) {
        throw std::runtime_error(
            "No se encontró vcpkg.cmake. Revisa la instalación de vcpkg.");
    }

    const fs::path compiler = tools.cxx_compiler;
    std::wstring compiler_text = compiler.native();
    const std::wstring marker = L"\\VC\\Tools\\MSVC\\";
    const size_t marker_position = compiler_text.find(marker);
    if (marker_position == std::wstring::npos) {
        throw std::runtime_error(
            "No se pudo localizar vcvars64.bat desde la ruta de cl.exe.");
    }
    const fs::path visual_studio =
        compiler_text.substr(0, marker_position);
    tools.vcvars = visual_studio / L"VC" / L"Auxiliary" / L"Build" /
                   L"vcvars64.bat";
    if (!fs::is_regular_file(tools.vcvars)) {
        throw std::runtime_error(
            "No se encontró vcvars64.bat de Visual Studio 2022.");
    }

    tools.vcpkg = tools.toolchain.parent_path().parent_path().parent_path() /
                  L"vcpkg.exe";
    if (!fs::is_regular_file(tools.vcpkg)) {
        throw std::runtime_error(
            "No se encontró vcpkg.exe junto al toolchain instalado.");
    }
    return tools;
}

fs::path generated_native_path(const fs::path& build_directory) {
    const fs::path expected =
        build_directory / L"paper-mario-color-splash-native.exe";
    if (fs::is_regular_file(expected)) {
        return expected;
    }
    const fs::path release =
        build_directory / L"Release" / L"paper-mario-color-splash-native.exe";
    if (fs::is_regular_file(release)) {
        return release;
    }
    return {};
}

fs::path wua_tool_path(const fs::path& core_build_directory) {
    const fs::path runtime_tool =
        core_build_directory / L"nWiiURuntime" / L"nwiiu_wua.exe";
    if (fs::is_regular_file(runtime_tool)) {
        return runtime_tool;
    }
    const fs::path root_tool = core_build_directory / L"nwiiu_wua.exe";
    return fs::is_regular_file(root_tool) ? root_tool : fs::path{};
}

fs::path extracted_rpx_path(const std::wstring& output,
                            const fs::path& working_directory,
                            const fs::path& wua_cache) {
    const size_t first = output.find_first_not_of(L"\r\n\t ");
    if (first == std::wstring::npos) {
        throw std::runtime_error(
            "nwiiu_wua no devolvió la ruta del RPX extraído.");
    }
    const size_t last = output.find_last_not_of(L"\r\n\t ");
    fs::path rpx(output.substr(first, last - first + 1));
    if (rpx.is_relative()) {
        rpx = working_directory / rpx;
    }
    rpx = fs::absolute(rpx).lexically_normal();
    if (lower_extension(rpx) != L".rpx" ||
        !is_same_or_child_path(wua_cache, rpx) ||
        !fs::is_regular_file(rpx)) {
        throw std::runtime_error(
            "nwiiu_wua no generó un RPX válido dentro de la carpeta de trabajo seleccionada.");
    }
    return rpx;
}

void append_log(std::wstring text) {
    if (text.empty()) {
        return;
    }
    const size_t limit = 4000;
    if (text.size() > limit) {
        text.erase(0, text.size() - limit);
    }
    auto* message = new std::wstring(std::move(text));
    if (!PostMessageW(g_app.window, kAppendLogMessage, 0,
                      reinterpret_cast<LPARAM>(message))) {
        delete message;
    }
}

std::wstring decode_output(const char* bytes, size_t length) {
    if (length == 0) {
        return {};
    }
    const int required = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, bytes, static_cast<int>(length), nullptr, 0);
    const UINT code_page = required > 0 ? CP_UTF8 : CP_ACP;
    const DWORD flags = required > 0 ? MB_ERR_INVALID_CHARS : 0;
    const int count = required > 0
                          ? required
                          : MultiByteToWideChar(code_page, flags, bytes,
                                                static_cast<int>(length), nullptr, 0);
    if (count <= 0) {
        return L"\r\n[No se pudo decodificar parte de la salida del proceso.]\r\n";
    }
    std::wstring result(static_cast<size_t>(count), L'\0');
    if (MultiByteToWideChar(code_page, flags, bytes, static_cast<int>(length),
                            result.data(), count) == 0) {
        return L"\r\n[Error al decodificar la salida del proceso.]\r\n";
    }
    return result;
}

void set_status(std::wstring text) {
    SetWindowTextW(g_app.status, text.c_str());
}

void append_to_log_control(const std::wstring& text) {
    const int length = GetWindowTextLengthW(g_app.log);
    SendMessageW(g_app.log, EM_SETSEL, static_cast<WPARAM>(length),
                 static_cast<LPARAM>(length));
    SendMessageW(g_app.log, EM_REPLACESEL, FALSE,
                 reinterpret_cast<LPARAM>(text.c_str()));
}

void set_running(bool running) {
    g_app.running = running;
    EnableWindow(g_app.verify_button, !running);
    EnableWindow(g_app.build_button, !running);
    EnableWindow(g_app.run_button, !running);
    EnableWindow(g_app.choose_runner_button, !running);
    EnableWindow(GetDlgItem(g_app.window, kChooseInput), !running);
    EnableWindow(GetDlgItem(g_app.window, kChooseTitleFolder), !running);
    EnableWindow(GetDlgItem(g_app.window, kChooseOutput), !running);
    set_status(running ? L"Proceso en curso..." : L"Listo.");
}

bool choose_file(HWND owner, const wchar_t* filter, std::wstring& path,
                 const wchar_t* title, DWORD* dialog_error = nullptr) {
    if (dialog_error != nullptr) {
        *dialog_error = 0;
    }
    std::vector<wchar_t> filename(kMaxPath, L'\0');
    std::wstring initial_directory;
    std::error_code path_error;
    const fs::path initial_path(path);
    if (fs::is_regular_file(initial_path, path_error)) {
        const size_t count = std::min(path.size(), filename.size() - 1);
        std::copy_n(path.data(), count, filename.data());
    } else {
        path_error.clear();
        const fs::path directory = fs::is_directory(initial_path, path_error)
                                       ? initial_path
                                       : initial_path.parent_path();
        path_error.clear();
        if (!directory.empty() && fs::is_directory(directory, path_error)) {
            initial_directory = directory.native();
        }
    }
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrFilter = filter;
    dialog.lpstrFile = filename.data();
    dialog.nMaxFile = static_cast<DWORD>(filename.size());
    dialog.lpstrInitialDir =
        initial_directory.empty() ? nullptr : initial_directory.c_str();
    dialog.lpstrTitle = title;
    dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST |
                   OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog)) {
        const DWORD error = CommDlgExtendedError();
        if (dialog_error != nullptr) {
            *dialog_error = error;
        }
        if (error != 0) {
            append_log(L"Error al abrir el selector de archivos (código " +
                       std::to_wstring(error) + L").\r\n");
        }
        return false;
    }
    path = filename.data();
    return true;
}

struct FolderDialogContext {
    const wchar_t* initial_path{};
    bool initialized{};
};

int CALLBACK folder_callback(HWND dialog, UINT message, LPARAM,
                             LPARAM data) {
    if (message == BFFM_INITIALIZED && data != 0) {
        auto* context = reinterpret_cast<FolderDialogContext*>(data);
        context->initialized = true;
        if (context->initial_path != nullptr) {
            SendMessageW(dialog, BFFM_SETSELECTIONW, TRUE,
                         reinterpret_cast<LPARAM>(context->initial_path));
        }
    }
    return 0;
}

bool choose_folder(HWND owner, const wchar_t* title, std::wstring& path,
                   bool* dialog_opened = nullptr) {
    const std::wstring initial = path;
    std::error_code error;
    const bool initial_is_directory =
        !initial.empty() && fs::is_directory(fs::path(initial), error);
    FolderDialogContext context{
        initial_is_directory ? initial.c_str() : nullptr, false};
    BROWSEINFOW dialog{};
    dialog.hwndOwner = owner;
    dialog.lpszTitle = title;
    dialog.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE |
                     BIF_EDITBOX | BIF_VALIDATE;
    dialog.lpfn = folder_callback;
    dialog.lParam = reinterpret_cast<LPARAM>(&context);
    PIDLIST_ABSOLUTE selected = SHBrowseForFolderW(&dialog);
    if (dialog_opened != nullptr) {
        *dialog_opened = context.initialized;
    }
    if (selected == nullptr) {
        return false;
    }
    std::array<wchar_t, kMaxPath> buffer{};
    const bool success = SHGetPathFromIDListW(selected, buffer.data()) != FALSE;
    CoTaskMemFree(selected);
    if (!success) {
        append_log(L"No se pudo obtener la ruta de la carpeta seleccionada.\r\n");
        return false;
    }
    path = buffer.data();
    return true;
}

std::vector<wchar_t> child_environment(
    const std::vector<std::wstring>& overrides = {}) {
    std::vector<std::wstring> entries;
    LPWCH environment = GetEnvironmentStringsW();
    if (environment == nullptr) {
        throw std::runtime_error("No se pudo leer el entorno de Windows.");
    }
    for (const wchar_t* entry = environment; *entry != L'\0';
         entry += std::wcslen(entry) + 1) {
        entries.emplace_back(entry);
    }
    FreeEnvironmentStringsW(environment);

    constexpr std::wstring_view key = L"NWIIU_PROFILE=";
    std::erase_if(entries, [](const std::wstring& entry) {
        return entry.size() >= key.size() &&
               _wcsnicmp(entry.data(), key.data(), key.size()) == 0;
    });
    entries.emplace_back(L"NWIIU_PROFILE=color-splash");
    for (const auto& override_value : overrides) {
        const size_t equals = override_value.find(L'=');
        if (equals == std::wstring::npos || equals == 0) {
            throw std::runtime_error("Variable de entorno inválida.");
        }
        const std::wstring prefix = override_value.substr(0, equals + 1);
        std::erase_if(entries, [&prefix](const std::wstring& entry) {
            return entry.size() >= prefix.size() &&
                   _wcsnicmp(entry.data(), prefix.data(), prefix.size()) == 0;
        });
        entries.emplace_back(override_value);
    }
    std::sort(entries.begin(), entries.end(), [](const auto& left, const auto& right) {
        return _wcsicmp(left.c_str(), right.c_str()) < 0;
    });

    size_t size = 1;
    for (const auto& entry : entries) {
        size += entry.size() + 1;
    }
    std::vector<wchar_t> block;
    block.reserve(size);
    for (const auto& entry : entries) {
        block.insert(block.end(), entry.begin(), entry.end());
        block.push_back(L'\0');
    }
    block.push_back(L'\0');
    return block;
}

class ScopedHandle {
public:
    explicit ScopedHandle(HANDLE handle = nullptr) : handle_(handle) {}
    ~ScopedHandle() {
        if (handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
        }
    }
    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;

    HANDLE get() const { return handle_; }
    void reset() {
        if (handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
        }
        handle_ = nullptr;
    }

private:
    HANDLE handle_{};
};

DWORD execute_process(const fs::path& executable,
                      const std::vector<std::wstring>& arguments,
                      const fs::path& working_directory,
                      const std::vector<std::wstring>& environment_overrides = {},
                      std::wstring* captured_output = nullptr,
                      const fs::path& vcvars_batch = {}) {
    if (captured_output != nullptr) {
        captured_output->clear();
    }
    SECURITY_ATTRIBUTES security{};
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;
    HANDLE raw_read_pipe = nullptr;
    HANDLE raw_write_pipe = nullptr;
    if (!CreatePipe(&raw_read_pipe, &raw_write_pipe, &security, 0)) {
        throw std::runtime_error("No se pudo crear el canal de salida del proceso.");
    }
    ScopedHandle read_pipe(raw_read_pipe);
    ScopedHandle write_pipe(raw_write_pipe);
    if (!SetHandleInformation(read_pipe.get(), HANDLE_FLAG_INHERIT, 0)) {
        throw std::runtime_error("No se pudo configurar el canal de salida.");
    }
    ScopedHandle input_handle(CreateFileW(
        L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (input_handle.get() == INVALID_HANDLE_VALUE) {
        throw std::runtime_error("No se pudo abrir la entrada nula del proceso.");
    }

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = write_pipe.get();
    startup.hStdError = write_pipe.get();
    startup.hStdInput = input_handle.get();

    PROCESS_INFORMATION process{};
    fs::path process_executable = executable;
    std::wstring command;
    std::wstring logged_command = command_line(executable, arguments);
    if (vcvars_batch.empty()) {
        command = logged_command;
    } else {
        std::array<wchar_t, MAX_PATH + 1> system_directory{};
        const UINT length = GetSystemDirectoryW(
            system_directory.data(),
            static_cast<UINT>(system_directory.size()));
        if (length == 0 || length >= system_directory.size()) {
            throw std::runtime_error(
                "No se pudo localizar cmd.exe para inicializar MSVC.");
        }
        process_executable =
            fs::path(std::wstring(system_directory.data(), length)) / L"cmd.exe";
        logged_command = L"call " + quote_argument(vcvars_batch.native()) +
                         L" && " + logged_command;
        command = quote_argument(process_executable.native()) +
                  L" /d /c call " + quote_argument(vcvars_batch.native()) +
                  L" >nul && " + command_line(executable, arguments);
    }
    std::vector<wchar_t> mutable_command(command.begin(), command.end());
    mutable_command.push_back(L'\0');
    auto environment = child_environment(environment_overrides);

    const BOOL created = CreateProcessW(
        process_executable.c_str(), mutable_command.data(), nullptr, nullptr, TRUE,
        CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW, environment.data(),
        working_directory.c_str(), &startup, &process);
    write_pipe.reset();
    input_handle.reset();
    if (!created) {
        const DWORD error = GetLastError();
        throw std::runtime_error(
            "No se pudo iniciar " + executable.filename().string() +
            " (error de Windows " + std::to_string(error) + ").");
    }
    ScopedHandle process_handle(process.hProcess);
    ScopedHandle thread_handle(process.hThread);

    append_log(L"> " + logged_command + L"\r\n\r\n");
    std::array<char, 4096> buffer{};
    DWORD read = 0;
    for (;;) {
        if (ReadFile(read_pipe.get(), buffer.data(),
                     static_cast<DWORD>(buffer.size()), &read, nullptr)) {
            if (read == 0) {
                break;
            }
            std::wstring decoded = decode_output(buffer.data(), read);
            append_log(decoded);
            if (captured_output != nullptr) {
                captured_output->append(decoded);
            }
            continue;
        }
        const DWORD error = GetLastError();
        if (error == ERROR_BROKEN_PIPE) {
            break;
        }
        read_pipe.reset();
        WaitForSingleObject(process_handle.get(), INFINITE);
        throw std::runtime_error(
            "Error al leer la salida del proceso (error de Windows " +
            std::to_string(error) + ").");
    }
    read_pipe.reset();
    WaitForSingleObject(process_handle.get(), INFINITE);
    DWORD exit_code = 1;
    if (!GetExitCodeProcess(process_handle.get(), &exit_code)) {
        const DWORD error = GetLastError();
        throw std::runtime_error(
            "No se pudo leer el resultado del proceso (error de Windows " +
            std::to_string(error) + ").");
    }
    return exit_code;
}

void post_process_finished(DWORD exit_code, std::wstring error) {
    auto* result = new std::pair<DWORD, std::wstring>(
        exit_code, std::move(error));
    if (!PostMessageW(g_app.window, kProcessFinishedMessage, 0,
                      reinterpret_cast<LPARAM>(result))) {
        delete result;
    }
}

void post_runner_located(const fs::path& runner) {
    auto* path = new std::wstring(runner.native());
    if (!PostMessageW(g_app.window, kRunnerLocatedMessage, 0,
                      reinterpret_cast<LPARAM>(path))) {
        delete path;
    }
}

void start_process(ProcessKind kind) {
    if (g_app.running) {
        return;
    }
    try {
        const std::wstring selected_text = read_control(g_app.input);
        if (selected_text.empty()) {
            throw std::runtime_error(
                "Selecciona el archivo RPX o la carpeta del juego.");
        }
        const fs::path selected_input =
            fs::absolute(fs::path(selected_text)).lexically_normal();
        const fs::path input = resolve_title_input(selected_input);
        if (!fs::is_regular_file(input)) {
            throw std::runtime_error(
                "La selección no es un archivo RPX/WUA ni una carpeta de juego válida.");
        }
        const fs::path absolute_input =
            fs::absolute(input).lexically_normal();
        const fs::path output = absolute_normalized(read_control(g_app.output));
        std::error_code error;
        fs::create_directories(output, error);
        if (error || !fs::is_directory(output)) {
            throw std::runtime_error("No se pudo crear o abrir la carpeta de output.");
        }

        const fs::path repo_root(kRepoRoot);
        const fs::path core_build_directory =
            repo_root / L"build" / L"windows-msvc";
        const fs::path work_directory = output / L"work";
        const fs::path wua_cache = work_directory / L"wua-cache";
        const fs::path generated_directory = output / L"generated";
        const fs::path build_directory = output / L"build";
        const fs::path expected_runner =
            output / L"paper-mario-color-splash-native.exe";
        fs::path runner;
        bool build_runner = kind == ProcessKind::prepare_runner;
        if (kind == ProcessKind::launch_game) {
            const std::wstring runner_text = read_control(g_app.runner);
            if (!runner_text.empty()) {
                const fs::path selected_runner =
                    absolute_normalized(runner_text);
                if (fs::is_regular_file(selected_runner) &&
                    lower_extension(selected_runner) == L".exe") {
                    runner = selected_runner;
                }
                if (runner.empty()) {
                    append_to_log_control(
                        L"La ruta del runner está vacía o no existe; se usará el runner de la carpeta de output.\r\n");
                }
            }
            if (runner.empty()) {
                runner = generated_native_path(output);
                build_runner = runner.empty();
            }
        }

        fs::path recompiler;
        WindowsBuildTools tools{};
        std::vector<std::wstring> configure_arguments;
        std::vector<std::wstring> build_arguments;
        std::vector<std::wstring> run_environment;
        const std::wstring input_extension = lower_extension(absolute_input);
        const bool input_is_wua = input_extension == L".wua";
        if (build_runner) {
            if (input_extension != L".rpx" && !input_is_wua) {
                throw std::runtime_error(
                    "Elige un archivo .wua, un .rpx o una carpeta que contenga code\\main.rpx.");
            }
            if (is_same_or_child_path(output, repo_root) ||
                is_same_or_child_path(output, absolute_input) ||
                (fs::is_directory(selected_input, error) &&
                 is_same_or_child_path(selected_input, output))) {
                throw std::runtime_error(
                    "La carpeta de output no puede contener el repositorio/juego ni estar dentro de la carpeta del juego.");
            }
            recompiler = repo_root / L"build" / L"windows-msvc" /
                         L"nWiiURecomp" / L"nwiiu-recompile.exe";
            const fs::path config =
                repo_root / L"configs" / L"color-splash.toml";
            if (!fs::is_regular_file(recompiler)) {
                throw std::runtime_error(
                    "No se encontró build\\windows-msvc\\nWiiURecomp\\nwiiu-recompile.exe. Compila primero el core de Windows.");
            }
            if (!fs::is_regular_file(config)) {
                throw std::runtime_error("No se encontró configs\\color-splash.toml.");
            }
            if (fs::exists(generated_directory, error) &&
                !fs::is_directory(generated_directory)) {
                throw std::runtime_error(
                    "La ruta output\\generated existe y no es una carpeta.");
            }
            error.clear();
            if (fs::is_directory(generated_directory, error) &&
                directory_has_entries(generated_directory)) {
                const int answer = MessageBoxW(
                    g_app.window,
                    L"La carpeta generated no está vacía. El recompiler reemplazará "
                    L"su contenido, pero conservará work y build.\n\n¿Quieres continuar?",
                    kWindowTitle, MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2);
                if (answer != IDYES) {
                    return;
                }
            }
            tools = load_windows_build_tools(repo_root);
            fs::create_directories(work_directory, error);
            if (error) {
                throw std::runtime_error(
                    "No se pudo crear la carpeta de trabajo dentro de output.");
            }
            configure_arguments = {
                L"-S", repo_root.native(),
                L"-B", build_directory.native(),
                L"-G", L"Ninja",
                L"-DCMAKE_MAKE_PROGRAM=" + tools.ninja.native(),
                L"-DCMAKE_C_COMPILER=" + tools.c_compiler.native(),
                L"-DCMAKE_CXX_COMPILER=" + tools.cxx_compiler.native(),
                L"-DCMAKE_TOOLCHAIN_FILE=" + tools.toolchain.native(),
                L"-DVCPKG_INSTALLED_DIR=" + tools.installed_packages.native(),
                L"-DVCPKG_TARGET_TRIPLET=x64-windows",
                L"-DNWIIU_BUILD_STUDIO=OFF",
                L"-DCMAKE_BUILD_TYPE=Release",
                L"-DNWIIU_GENERATED_PROGRAM=" + generated_directory.native(),
                L"-DNWIIU_GENERATED_PREFIX=paper-mario-color-splash",
                L"-DCMAKE_RUNTIME_OUTPUT_DIRECTORY=" + output.native()};
            build_arguments = {
                L"--build", build_directory.native(),
                L"--target", L"paper-mario-color-splash-native",
                L"--parallel", L"4"};
            runner = expected_runner;
            SetWindowTextW(g_app.runner, L"");
        }

        std::vector<std::wstring> recompile_arguments;
        fs::path recompile_input = absolute_input;
        std::vector<std::wstring> run_arguments;
        if (kind == ProcessKind::launch_game) {
            if (input_extension != L".rpx" && !input_is_wua) {
                throw std::runtime_error("El runner admite un .rpx o un .wua.");
            }
            run_arguments = {absolute_input.native(), L"--max-instructions",
                             L"4000000000", L"--window", L"--save-root",
                             output.native()};
            if (input_is_wua) {
                run_environment.emplace_back(
                    L"NWIIU_WUA_CACHE=" + wua_cache.native());
            }
        }
        if (input_is_wua) {
            fs::create_directories(wua_cache, error);
            if (error) {
                throw std::runtime_error(
                    "No se pudo crear work\\wua-cache dentro de output.");
            }
        }

        append_to_log_control(L"\r\n");
        set_running(true);
        g_app.worker = std::thread(
            [kind, build_runner, input_is_wua, absolute_input, recompiler,
             tools, runner, repo_root, core_build_directory, output,
             work_directory, wua_cache, generated_directory,
             recompile_input, recompile_arguments = std::move(recompile_arguments),
             configure_arguments = std::move(configure_arguments),
             build_arguments = std::move(build_arguments),
             run_arguments = std::move(run_arguments),
             run_environment = std::move(run_environment),
             build_directory]() mutable {
            DWORD exit_code = 0;
            std::wstring failure;
            try {
                if (build_runner) {
                    if (input_is_wua) {
                        append_log(
                            L"Paso 1/4: comprobando/preparando el extractor WUA interno nwiiu_wua...\r\n");
                        fs::path extractor = wua_tool_path(core_build_directory);
                        if (extractor.empty()) {
                            append_log(
                                L"El extractor no existe; compilándolo con Ninja...\r\n");
                            const std::vector<std::wstring> extractor_build{
                                L"--build", core_build_directory.native(),
                                L"--target", L"nwiiu_wua",
                                L"--parallel", L"4"};
                            exit_code = execute_process(
                                tools.cmake, extractor_build, repo_root, {},
                                nullptr, tools.vcvars);
                            if (exit_code != 0) {
                                append_log(
                                    L"\r\nERROR: no se pudo compilar nwiiu_wua. Revisa si el core tiene zstd/WUA habilitado; el error de CMake/Ninja aparece arriba.\r\n");
                            } else {
                                extractor =
                                    wua_tool_path(core_build_directory);
                                if (extractor.empty()) {
                                    throw std::runtime_error(
                                        "CMake terminó, pero no apareció nwiiu_wua.exe. El core puede haberse configurado sin soporte WUA (zstd).");
                                }
                            }
                        }
                        if (exit_code == 0) {
                            append_log(
                                L"\r\nPaso 2/4: extrayendo el RPX principal del WUA a output\\work\\wua-cache...\r\n");
                            std::wstring extracted_path;
                            exit_code = execute_process(
                                extractor,
                                {L"extract-rpx", absolute_input.native()},
                                work_directory,
                                {L"NWIIU_WUA_CACHE=" + wua_cache.native()},
                                &extracted_path);
                            if (exit_code == 0) {
                                recompile_input = extracted_rpx_path(
                                    extracted_path, work_directory, wua_cache);
                            }
                        }
                    }
                    if (exit_code == 0) {
                        append_log(input_is_wua
                                       ? L"\r\nPaso 3/4: generando código C++ con nwiiu-recompile...\r\n"
                                       : L"Paso 1/3: generando código C++ con nwiiu-recompile...\r\n");
                        const fs::path config =
                            repo_root / L"configs" / L"color-splash.toml";
                        recompile_arguments = {
                            L"--config", config.native(),
                            recompile_input.native(), generated_directory.native()};
                        exit_code = execute_process(
                            recompiler, recompile_arguments, repo_root);
                    }
                    if (exit_code == 0) {
                        append_log(input_is_wua
                                       ? L"\r\nPaso 4/4: configurando CMake/Ninja...\r\n"
                                       : L"\r\nPaso 2/3: configurando CMake/Ninja...\r\n");
                        exit_code = execute_process(
                            tools.cmake, configure_arguments, repo_root, {},
                            nullptr, tools.vcvars);
                    }
                    if (exit_code == 0) {
                        append_log(input_is_wua
                                       ? L"\r\nCompilando paper-mario-color-splash-native; puede tardar bastante...\r\n"
                                       : L"\r\nPaso 3/3: compilando paper-mario-color-splash-native; puede tardar bastante...\r\n");
                        exit_code = execute_process(
                            tools.cmake, build_arguments, repo_root, {},
                            nullptr, tools.vcvars);
                    }
                    if (exit_code == 0) {
                        runner = generated_native_path(build_directory);
                        if (runner.empty()) {
                            throw std::runtime_error(
                                "La compilación terminó sin error, pero no apareció paper-mario-color-splash-native.exe en la carpeta de output.");
                        }
                        post_runner_located(runner);
                        append_log(L"\r\nRunner creado: " + runner.native() +
                                   L"\r\n");
                    }
                }
                if (exit_code == 0 && kind == ProcessKind::launch_game) {
                    append_log(L"\r\nLanzando el juego...\r\n");
                    exit_code = execute_process(
                        runner, run_arguments, runner.parent_path(),
                        run_environment);
                }
            } catch (const std::exception& exception) {
                const std::string message = exception.what();
                const int length = MultiByteToWideChar(
                    CP_UTF8, MB_ERR_INVALID_CHARS, message.c_str(), -1,
                    nullptr, 0);
                if (length > 1) {
                    failure.resize(static_cast<size_t>(length), L'\0');
                    MultiByteToWideChar(CP_UTF8, 0, message.c_str(), -1,
                                        failure.data(), length);
                    failure.resize(static_cast<size_t>(length - 1));
                } else {
                    failure = L"Error al ejecutar el proceso.";
                }
            }
            if (failure.empty()) {
                append_log(exit_code == 0
                               ? L"\r\nProceso terminado correctamente (código 0).\r\n"
                               : L"\r\nEl proceso terminó con código " +
                                     std::to_wstring(exit_code) + L".\r\n");
            }
            post_process_finished(exit_code, std::move(failure));
        });
        if (kind == ProcessKind::prepare_runner) {
            set_status(input_is_wua
                           ? L"Extrayendo WUA y creando runner..."
                           : L"Generando y compilando runner...");
        } else if (build_runner) {
            set_status(input_is_wua
                           ? L"Extrayendo WUA, creando runner y lanzando..."
                           : L"Creando runner y lanzando el juego...");
        } else {
            set_status(L"Lanzando juego...");
        }
    } catch (const std::exception& exception) {
        if (g_app.running && !g_app.worker.joinable()) {
            set_running(false);
        }
        const std::string message = exception.what();
        const int length = MultiByteToWideChar(
            CP_UTF8, MB_ERR_INVALID_CHARS, message.c_str(), -1, nullptr, 0);
        std::wstring wide = L"Error.";
        if (length > 1) {
            wide.resize(static_cast<size_t>(length), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, message.c_str(), -1,
                                wide.data(), length);
            wide.resize(static_cast<size_t>(length - 1));
        }
        append_to_log_control(L"ERROR: " + wide + L"\r\n");
        set_status(L"Revisa el error en el registro.");
    }
}

void set_font(HWND control) {
    SendMessageW(control, WM_SETFONT,
                 reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
}

HWND create_control(HWND parent, const wchar_t* class_name,
                    const wchar_t* text, DWORD style, int id) {
    HWND control = CreateWindowExW(
        0, class_name, text, WS_CHILD | WS_VISIBLE | style,
        0, 0, 0, 0, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
        GetModuleHandleW(nullptr), nullptr);
    if (control != nullptr) {
        set_font(control);
    }
    return control;
}

void move_control(HWND control, int x, int y, int width, int height) {
    MoveWindow(control, x, y, width, height, TRUE);
}

void layout_controls(HWND window) {
    RECT client{};
    GetClientRect(window, &client);
    const int width = client.right;
    const int margin = 12;
    const int input_edit_width =
        std::max(80, width - margin * 2 - 150 - 270);
    const int button_width = 180;
    const int edit_width =
        std::max(80, width - margin * 2 - 150 - button_width);
    int y = 12;
    move_control(GetDlgItem(window, 301), margin, y + 3, 142, 22);
    move_control(g_app.input, margin + 150, y, input_edit_width, 25);
    move_control(GetDlgItem(window, kChooseInput),
                 width - margin - 266, y, 130, 27);
    move_control(GetDlgItem(window, kChooseTitleFolder),
                 width - margin - 132, y, 132, 27);
    y += 35;
    move_control(GetDlgItem(window, 302), margin, y + 3, 142, 22);
    move_control(g_app.output, margin + 150, y, edit_width, 25);
    move_control(GetDlgItem(window, kChooseOutput), width - margin - button_width,
                 y, button_width, 27);
    y += 35;
    move_control(GetDlgItem(window, 303), margin, y + 3, 142, 22);
    move_control(g_app.runner, margin + 150, y, edit_width, 25);
    move_control(g_app.choose_runner_button, width - margin - button_width,
                 y, button_width, 27);
    y += 35;
    move_control(GetDlgItem(window, 304), margin, y + 4, width - margin * 2, 22);
    y += 28;
    move_control(g_app.build_button, margin, y, 230, 32);
    move_control(g_app.run_button, margin + 240, y, 170, 32);
    move_control(g_app.verify_button, margin + 420, y, 160, 32);
    move_control(GetDlgItem(window, kClearLog), width - margin - 100, y, 100, 32);
    y += 40;
    move_control(GetDlgItem(window, 305), margin, y, width - margin * 2, 20);
    y += 22;
    move_control(g_app.log, margin, y, width - margin * 2,
                 client.bottom - y - 12);
}

void choose_title_file() {
    std::wstring path = read_control(g_app.input);
    static constexpr wchar_t filter[] =
        L"Archivos RPX o WUA\0*.rpx;*.wua\0Todos los archivos\0*.*\0\0";
    if (choose_file(g_app.window, filter, path, L"Elegir RPX o archivo WUA")) {
        SetWindowTextW(g_app.input, path.c_str());
    }
}

void choose_title_folder() {
    std::wstring path = read_control(g_app.input);
    std::error_code error;
    if (fs::is_regular_file(path, error)) {
        path = fs::path(path).parent_path().native();
    }
    if (choose_folder(g_app.window, L"Elegir carpeta del juego", path)) {
        SetWindowTextW(g_app.input, path.c_str());
    }
}

void choose_output_folder() {
    std::wstring path = read_control(g_app.output);
    if (choose_folder(g_app.window, L"Elegir carpeta de output", path)) {
        SetWindowTextW(g_app.output, path.c_str());
    }
}

void choose_runner_file() {
    std::wstring path = read_control(g_app.runner);
    static constexpr wchar_t filter[] =
        L"Ejecutables nativos\0*-native.exe\0Todos los ejecutables\0*.exe\0\0";
    if (choose_file(g_app.window, filter, path, L"Elegir runner nativo")) {
        SetWindowTextW(g_app.runner, path.c_str());
    }
}

void verify_launcher() {
    if (g_app.running) {
        return;
    }
    if (g_app.input == nullptr || g_app.output == nullptr ||
        g_app.runner == nullptr || g_app.log == nullptr ||
        GetDlgItem(g_app.window, kChooseInput) == nullptr ||
        GetDlgItem(g_app.window, kChooseTitleFolder) == nullptr ||
        GetDlgItem(g_app.window, kChooseOutput) == nullptr ||
        g_app.choose_runner_button == nullptr) {
        append_to_log_control(
            L"ERROR: faltan controles de la interfaz del lanzador.\r\n");
        set_status(L"Falló la autoverificación.");
        return;
    }

    const int answer = MessageBoxW(
        g_app.window,
        L"Se abrirán los selectores de archivo y carpeta. Puedes pulsar "
        L"Cancelar en ambos. La prueba no ejecuta el juego ni cambia tus rutas.",
        kWindowTitle, MB_ICONINFORMATION | MB_OKCANCEL);
    if (answer != IDOK) {
        return;
    }

    append_to_log_control(L"\r\nAutoverificación del lanzador...\r\n");
    if (read_control(g_app.runner).empty()) {
        append_to_log_control(
            L"OK: el campo del runner puede quedar vacío.\r\n");
    }
    const fs::path missing_runner =
        fs::path(read_control(g_app.output)) /
        L"paper-mario-color-splash-native.exe";
    std::wstring file_path = missing_runner.native();
    static constexpr wchar_t filter[] =
        L"Ejecutables\0*.exe\0Todos los archivos\0*.*\0\0";
    DWORD dialog_error = 0;
    choose_file(g_app.window, filter, file_path,
                L"Prueba del selector de archivo", &dialog_error);
    if (dialog_error != 0) {
        append_to_log_control(
            L"ERROR: el selector de archivo devolvió el código " +
            std::to_wstring(dialog_error) + L".\r\n");
        set_status(L"Falló el selector de archivos.");
        return;
    }
    append_to_log_control(
        L"OK: el selector de archivo se abrió sin errores.\r\n");

    std::wstring folder_path = fs::path(kRepoRoot).native();
    bool folder_dialog_opened = false;
    choose_folder(g_app.window, L"Prueba del selector de carpeta",
                  folder_path, &folder_dialog_opened);
    if (!folder_dialog_opened) {
        append_to_log_control(
            L"ERROR: no se pudo abrir el selector de carpetas.\r\n");
        set_status(L"Falló el selector de carpetas.");
        return;
    }
    append_to_log_control(
        L"OK: el selector de carpetas se abrió.\r\n"
        L"Autoverificación terminada; no se ejecutó ningún juego.\r\n");
    set_status(L"Lanzador y selectores verificados.");
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam,
                             LPARAM lparam) {
    switch (message) {
    case WM_CREATE: {
        create_control(window, L"STATIC", L"Archivo o carpeta del juego:", 0, 301);
        g_app.input = create_control(window, L"EDIT", L"",
                                     WS_BORDER | ES_AUTOHSCROLL, kInputEdit);
        create_control(window, L"BUTTON", L"Elegir archivo", BS_PUSHBUTTON,
                       kChooseInput);
        create_control(window, L"BUTTON", L"Elegir carpeta de juego",
                       BS_PUSHBUTTON, kChooseTitleFolder);
        create_control(window, L"STATIC", L"Carpeta de output / saves:", 0, 302);
        g_app.output = create_control(window, L"EDIT", L"",
                                      WS_BORDER | ES_AUTOHSCROLL, kOutputEdit);
        create_control(window, L"BUTTON", L"Elegir carpeta de output",
                       BS_PUSHBUTTON, kChooseOutput);
        create_control(window, L"STATIC", L"Runner opcional:", 0, 303);
        g_app.runner = create_control(window, L"EDIT", L"",
                                       WS_BORDER | ES_AUTOHSCROLL, kRunnerEdit);
        g_app.choose_runner_button = create_control(
            window, L"BUTTON", L"Elegir runner .exe", BS_PUSHBUTTON,
            kChooseRunner);
        create_control(window, L"STATIC",
                       L"El WUA se extrae y se compila desde aquí; Lanzar juego también crea el runner si falta.",
                       0, 304);
        g_app.build_button = create_control(
            window, L"BUTTON", L"Convertir .wua y crear .exe", BS_PUSHBUTTON,
            kBuildNative);
        g_app.run_button = create_control(
            window, L"BUTTON", L"Lanzar juego", BS_PUSHBUTTON,
            kRunNative);
        g_app.verify_button = create_control(
            window, L"BUTTON", L"Verificar lanzador", BS_PUSHBUTTON,
            kVerifyLauncher);
        create_control(window, L"BUTTON", L"Limpiar registro", BS_PUSHBUTTON,
                       kClearLog);
        g_app.status = create_control(window, L"STATIC", L"Listo.", 0, 305);
        g_app.log = create_control(
            window, L"EDIT", L"",
            WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY |
                WS_VSCROLL | ES_NOHIDESEL,
            kLogEdit);
        SendMessageW(g_app.log, EM_SETLIMITTEXT, 4 * 1024 * 1024, 0);

        std::array<wchar_t, kMaxPath> local_app_data{};
        const DWORD local_app_data_length = GetEnvironmentVariableW(
            L"LOCALAPPDATA", local_app_data.data(),
            static_cast<DWORD>(local_app_data.size()));
        const fs::path default_output =
            local_app_data_length > 0 &&
                    local_app_data_length < local_app_data.size()
                ? fs::path(std::wstring(local_app_data.data(),
                                         local_app_data_length)) /
                      L"nWiiURecomp" / L"color-splash"
                : fs::temp_directory_path() / L"nWiiURecomp" /
                      L"color-splash";
        SetWindowTextW(g_app.output, default_output.c_str());
        layout_controls(window);
        return 0;
    }
    case WM_SIZE:
        layout_controls(window);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case kChooseInput:
            choose_title_file();
            return 0;
        case kChooseTitleFolder:
            choose_title_folder();
            return 0;
        case kChooseOutput:
            choose_output_folder();
            return 0;
        case kChooseRunner:
            choose_runner_file();
            return 0;
        case kBuildNative:
            start_process(ProcessKind::prepare_runner);
            return 0;
        case kRunNative:
            start_process(ProcessKind::launch_game);
            return 0;
        case kVerifyLauncher:
            verify_launcher();
            return 0;
        case kClearLog:
            SetWindowTextW(g_app.log, L"");
            return 0;
        default:
            break;
        }
        break;
    case kAppendLogMessage: {
        std::unique_ptr<std::wstring> text(
            reinterpret_cast<std::wstring*>(lparam));
        append_to_log_control(*text);
        return 0;
    }
    case kRunnerLocatedMessage: {
        std::unique_ptr<std::wstring> path(
            reinterpret_cast<std::wstring*>(lparam));
        SetWindowTextW(g_app.runner, path->c_str());
        return 0;
    }
    case kProcessFinishedMessage: {
        std::unique_ptr<std::pair<DWORD, std::wstring>> result(
            reinterpret_cast<std::pair<DWORD, std::wstring>*>(lparam));
        if (g_app.worker.joinable()) {
            g_app.worker.join();
        }
        set_running(false);
        if (!result->second.empty()) {
            append_to_log_control(L"ERROR: " + result->second + L"\r\n");
            set_status(L"Error al iniciar o ejecutar el proceso.");
        } else if (result->first != 0) {
            set_status(L"El proceso terminó con error; revisa el registro.");
        } else {
            set_status(L"Proceso completado.");
        }
        return 0;
    }
    case WM_CLOSE:
        if (g_app.running) {
            MessageBoxW(window,
                        L"Espera a que termine el proceso antes de cerrar el lanzador.",
                        kWindowTitle, MB_ICONINFORMATION | MB_OK);
            return 0;
        }
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        if (g_app.worker.joinable()) {
            g_app.worker.join();
        }
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_command) {
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    window_class.lpszClassName = kWindowClass;
    if (RegisterClassExW(&window_class) == 0) {
        MessageBoxW(nullptr, L"No se pudo registrar la ventana del lanzador.",
                    kWindowTitle, MB_ICONERROR | MB_OK);
        return 1;
    }

    g_app.window = CreateWindowExW(
        0, kWindowClass, kWindowTitle,
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 900, 590, nullptr, nullptr,
        instance, nullptr);
    if (g_app.window == nullptr) {
        MessageBoxW(nullptr, L"No se pudo crear la ventana del lanzador.",
                    kWindowTitle, MB_ICONERROR | MB_OK);
        return 1;
    }
    const HRESULT com_result =
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(com_result)) {
        MessageBoxW(g_app.window,
                    L"No se pudo inicializar COM para los selectores de Windows.",
                    kWindowTitle, MB_ICONERROR | MB_OK);
        DestroyWindow(g_app.window);
        return 1;
    }
    ShowWindow(g_app.window, show_command);
    UpdateWindow(g_app.window);

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    const int result = static_cast<int>(message.wParam);
    CoUninitialize();
    return result;
}
