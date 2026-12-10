// main.cpp — GUI 入口：Win32 + OpenGL3 + Dear ImGui。
// 只负责窗口/渲染/字体/登录页与按角色分发；业务全部走 sm::App。
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <GL/gl.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_win32.h"

#include "../core/app.hpp"
#include "../core/agent/http_llm_client.hpp"
#include "ui_common.hpp"
#include "ui_student.hpp"
#include "ui_teacher.hpp"
#include "ui_admin.hpp"
#include "ui_assistant.hpp"

// ---------------- 平台层 ----------------
static HGLRC g_hRC = nullptr;
static HDC g_hDC = nullptr;
static int g_width = 1280, g_height = 800;
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) return true;
    switch (msg) {
        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) { g_width = LOWORD(lParam); g_height = HIWORD(lParam); }
            return 0;
        case WM_SYSCOMMAND:
            if ((wParam & 0xfff0) == SC_KEYMENU) return 0;
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

static bool createWGL(HWND hWnd) {
    HDC hDc = GetDC(hWnd);
    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    int pf = ChoosePixelFormat(hDc, &pfd);
    if (pf == 0 || !SetPixelFormat(hDc, pf, &pfd)) return false;
    ReleaseDC(hWnd, hDc);
    g_hDC = GetDC(hWnd);
    HGLRC temp = wglCreateContext(g_hDC);
    if (!temp) return false;
    wglMakeCurrent(g_hDC, temp);
    g_hRC = temp;
    return true;
}

// 取可执行文件绝对路径（Win32）
static std::filesystem::path executablePath() {
    wchar_t buf[4096];
    DWORD n = GetModuleFileNameW(nullptr, buf, 4096);
    if (n > 0 && n < 4096) return std::filesystem::path(std::wstring(buf, n));
    return {};
}

// 读取 data/agent.ini（endpoint= / key= / model=），不存在的项保持空。
static void loadAgentConfig(std::string& endpoint, std::string& key, std::string& model) {
    std::FILE* f = std::fopen("data/agent.ini", "rb");
    if (!f) return;
    char line[1024];
    while (std::fgets(line, sizeof(line), f)) {
        std::string s(line);
        auto eq = s.find('=');
        if (eq == std::string::npos) continue;
        std::string k = s.substr(0, eq);
        std::string v = s.substr(eq + 1);
        while (!v.empty() && (v.back() == '\n' || v.back() == '\r' || v.back() == ' ')) v.pop_back();
        if (k == "endpoint") endpoint = v;
        else if (k == "key") key = v;
        else if (k == "model") model = v;
    }
    std::fclose(f);
}

// 无头截图：把当前帧写成 24 位 BMP（自写，无第三方依赖）。由环境变量 SM_SNAP_FRAME 触发。
static void writeBmp(const char* path, int w, int h, const std::vector<unsigned char>& rgb) {
    int rowSize = ((w * 3 + 3) / 4) * 4;
    unsigned char zero[3] = {0, 0, 0};
    std::FILE* f = std::fopen(path, "wb");
    if (!f) return;
    unsigned char header[54] = {0};
    unsigned int fileSize = 54u + (unsigned int)(rowSize * h);
    header[0] = 'B'; header[1] = 'M';
    std::memcpy(&header[2], &fileSize, 4);
    unsigned int off = 54;
    std::memcpy(&header[10], &off, 4);
    unsigned int infoSize = 40;
    std::memcpy(&header[14], &infoSize, 4);
    int ww = w, hh = h;
    std::memcpy(&header[18], &ww, 4);
    std::memcpy(&header[22], &hh, 4);
    unsigned short planes = 1, bpp = 24;
    std::memcpy(&header[26], &planes, 2);
    std::memcpy(&header[28], &bpp, 2);
    std::fwrite(header, 1, 54, f);
    for (int y = h - 1; y >= 0; --y) {
        for (int x = 0; x < w; ++x) {
            const unsigned char* p = &rgb[((size_t)y * w + x) * 3];
            unsigned char bgr[3] = {p[2], p[1], p[0]};
            std::fwrite(bgr, 1, 3, f);
        }
        std::fwrite(zero, 1, (size_t)(rowSize - w * 3), f);
    }
    std::fclose(f);
}

static void snapshotIfRequested() {
    static int frame = 0;
    static int target = -1;
    static std::string outPath;
    if (target < 0) {
        const char* env = std::getenv("SM_SNAP_FRAME");
        const char* path = std::getenv("SM_SNAP_PATH");
        target = env ? std::atoi(env) : 0;
        if (target <= 0) target = 1000000;
        outPath = path ? path : "snapshot.bmp";
    }
    ++frame;
    if (frame != target) return;
    ImDrawData* dd = ImGui::GetDrawData();
    if (!dd || dd->DisplaySize.x <= 0) return;
    int w = (int)dd->DisplaySize.x, h = (int)dd->DisplaySize.y;
    std::vector<unsigned char> px((size_t)w * h * 3);
    for (int y = 0; y < h; ++y)
        glReadPixels(0, y, w, 1, GL_RGB, GL_UNSIGNED_BYTE, &px[(size_t)(h - 1 - y) * w * 3]);
    writeBmp(outPath.c_str(), w, h, px);
}

// ---------------- 应用状态 ----------------
struct UiState {
    sm::App app;
    std::string token;
    sm::Level who = sm::Level::Student;
    std::string displayName;   // 顶部显示：张三 · S001 · 学生
    bool loggedIn = false;
    ui::Toast toast;
    std::unique_ptr<ui::StudentPage> student;
    std::unique_ptr<ui::TeacherPage> teacher;
    std::unique_ptr<ui::AdminPage> admin;
    std::unique_ptr<ui::AssistantPanel> assistant;
    bool showAssistant = false;
    bool wantLogoutBanner = false;
    std::string logoutBanner;
    bool showPwdModal = false;

    // 从 token 解析身份展示串
    void refreshIdentity() {
        sm::Request r; r.action = "person.info";
        sm::Result res = app.dispatch(token, r, /*recordLog=*/false);
        std::string name = "?", id = "?";
        for (size_t i = 1; i < res.data.size(); ++i) {
            if (res.data[i][0] == "id") id = res.data[i][1];
            if (res.data[i][0] == "name") name = res.data[i][1];
        }
        if (name == "?") {  // 管理员无 Person
            sm::AuthCtx c; if (app.peek(token, c)) id = c.id;
            name = id;
        }
        displayName = (name == id) ? (id + " · " + sm::levelName(who))
                                    : (name + " · " + id + " · " + sm::levelName(who));
    }

    void enterAs(const std::string& tok, sm::Level level) {
        token = tok;
        who = level;
        loggedIn = true;
        refreshIdentity();
        std::string ep, key, model;
        loadAgentConfig(ep, key, model);
        std::unique_ptr<sm::agent::LlmClient> cli;
        if (!ep.empty()) cli = std::make_unique<sm::agent::HttpLlmClient>(ep, key, model);
        assistant = std::make_unique<ui::AssistantPanel>(app, token, std::move(cli), who);
        if (who == sm::Level::Student) student = std::make_unique<ui::StudentPage>(app, token, toast);
        else if (who == sm::Level::Teacher) teacher = std::make_unique<ui::TeacherPage>(app, token, toast);
        else admin = std::make_unique<ui::AdminPage>(app, token, toast);
    }

    void logout() {
        loggedIn = false;
        token.clear();
        displayName.clear();
        student.reset();
        teacher.reset();
        admin.reset();
        assistant.reset();
        showAssistant = false;
    }
};

static void loginScreen(UiState& st) {
    static char id[64] = {0};
    static char pwd[64] = {0};
    static std::string err;

    ImGui::SetNextWindowPos(ImVec2(g_width * 0.5f, g_height * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(420, 0), ImGuiCond_Always);
    ImGui::Begin("学生成绩管理系统", nullptr,
                 ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);
    ImGui::TextDisabled("使用学号/工号登录 · 账号由管理员统一创建");
    ImGui::Spacing();
    ImGui::TextUnformatted("账号");
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##id", "学号或工号", id, sizeof(id));
    ImGui::TextUnformatted("密码");
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##pwd", "登录密码", pwd, sizeof(pwd), ImGuiInputTextFlags_Password);
    ImGui::Spacing();
    if (st.wantLogoutBanner) {
        ImGui::TextColored(ImVec4(0.4f, 0.85f, 0.5f, 1), "%s", st.logoutBanner.c_str());
        st.wantLogoutBanner = false;
    }
    bool submit = ImGui::Button("登录", ImVec2(-1, 0)) || ImGui::IsKeyPressed(ImGuiKey_Enter);
    if (submit) {
        if (id[0] == 0 || pwd[0] == 0) {
            err = "请输入账号和密码";
        } else {
            sm::AuthResult r = st.app.login(id, pwd);
            if (r.ok) {
                sm::AuthCtx ctx;
                sm::Level lv = sm::Level::Student;
                if (st.app.peek(r.token, ctx)) lv = ctx.level;
                st.enterAs(r.token, lv);
                err.clear();
            } else {
                err = r.msg;
            }
        }
    }
    if (!err.empty()) ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "⚠ %s", err.c_str());
    ImGui::End();
}

static void mainScreen(UiState& st) {
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2((float)g_width, (float)g_height));
    ImGui::Begin("##root", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar);

    // 顶栏：左=身份，右=助手开关 + 用户菜单
    ImGui::Text("当前：%s", st.displayName.c_str());
    float rightW = ImGui::CalcTextSize("自然语言助手").x + ImGui::GetFrameHeight() +
                   ImGui::CalcTextSize("用户菜单").x + 60.0f;
    ImGui::SameLine(ImGui::GetWindowWidth() - rightW);
    ImGui::Checkbox("自然语言助手", &st.showAssistant);
    ImGui::SameLine();
    if (ImGui::Button("用户菜单")) ImGui::OpenPopup("usermenu");
    if (ImGui::BeginPopup("usermenu")) {
        ImGui::TextDisabled("%s", st.displayName.c_str());
        ImGui::Separator();
        if (ImGui::MenuItem("修改密码")) st.showPwdModal = true;
        if (ImGui::MenuItem("退出登录")) st.logout();
        ImGui::EndPopup();
    }
    ImGui::Separator();

    // 助手 dock（右侧，可收起）
    if (st.showAssistant && st.assistant) {
        float w = 380.0f;
        ImGui::BeginChild("##assist", ImVec2(w, 0), true);
        st.assistant->render();
        ImGui::EndChild();
        ImGui::SameLine();
    }
    ImGui::BeginChild("##role", ImVec2(0, 0), false);
    if (st.student) st.student->render();
    if (st.teacher) st.teacher->render();
    if (st.admin) st.admin->render();
    ImGui::EndChild();

    ImGui::End();

    // 修改密码弹窗（三端共用）
    if (st.showPwdModal) { ImGui::OpenPopup("修改密码"); st.showPwdModal = false; }
    if (ImGui::BeginPopupModal("修改密码", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        static ui::Buf oldP, newP, newP2;
        static std::string perr;
        ImGui::TextUnformatted("旧密码"); ImGui::SameLine(120); ImGui::SetNextItemWidth(220);
        ImGui::InputText("##o", oldP.data, sizeof(oldP.data), ImGuiInputTextFlags_Password);
        ImGui::TextUnformatted("新密码"); ImGui::SameLine(120); ImGui::SetNextItemWidth(220);
        ImGui::InputText("##n", newP.data, sizeof(newP.data), ImGuiInputTextFlags_Password);
        ImGui::TextUnformatted("确认新密码"); ImGui::SameLine(120); ImGui::SetNextItemWidth(220);
        ImGui::InputText("##n2", newP2.data, sizeof(newP2.data), ImGuiInputTextFlags_Password);
        if (!perr.empty()) ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", perr.c_str());
        if (ImGui::Button("保存", ImVec2(100, 0))) {
            if (newP.str() != newP2.str()) {
                perr = "两次输入的新密码不一致";
            } else {
                sm::Request r = ui::req("session.changePassword");
                r.params["oldPassword"] = oldP.str();
                r.params["newPassword"] = newP.str();
                sm::Result res = st.app.dispatch(st.token, r);
                if (res.ok) {
                    st.toast.push("密码已修改，下次请使用新密码登录", false);
                    oldP.set(""); newP.set(""); newP2.set(""); perr.clear();
                    ImGui::CloseCurrentPopup();
                } else perr = res.msg;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("取消", ImVec2(100, 0))) { perr.clear(); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}

// 自测用：环境变量 SM_AUTOLOGIN=id:password 自动登录
static void tryAutoLogin(UiState& st) {
    const char* env = std::getenv("SM_AUTOLOGIN");
    if (!env) return;
    std::string s(env);
    auto colon = s.find(':');
    if (colon == std::string::npos) return;
    sm::AuthResult r = st.app.login(s.substr(0, colon), s.substr(colon + 1));
    if (r.ok) {
        sm::AuthCtx ctx;
        sm::Level lv = sm::Level::Student;
        if (st.app.peek(r.token, ctx)) lv = ctx.level;
        st.enterAs(r.token, lv);
    }
}

// 定位程序根目录并切换工作目录：双击 exe 时工作目录是 bin/，但数据在根目录 data/。
// 规则：若 exe 所在目录下没有 data/ 且其父目录有 data/，则切到父目录。
static void anchorWorkingDir() {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path exe = fs::path(executablePath());
    if (exe.empty()) return;
    fs::path dir = exe.parent_path();
    if (!fs::exists(dir / "data", ec) && fs::exists(dir.parent_path() / "data", ec)) {
        fs::current_path(dir.parent_path(), ec);
    } else {
        fs::current_path(dir, ec);
    }
}

int main(int, char**) {
    anchorWorkingDir();
    UiState st;
    if (!st.app.loadAll()) {
        MessageBoxW(nullptr, L"数据装载失败：管理员账号数量不为 1。请检查 data/user.txt。",
                    L"启动错误", MB_OK | MB_ICONERROR);
        return 1;
    }

    ImGui_ImplWin32_EnableDpiAwareness();
    float scale = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandle(nullptr);
    wc.lpszClassName = L"ScoreManagerWindow";
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"学生成绩管理系统", WS_OVERLAPPEDWINDOW,
                              80, 80, (int)(1280 * scale), (int)(820 * scale), nullptr, nullptr,
                              wc.hInstance, nullptr);
    if (!createWGL(hwnd)) {
        DestroyWindow(hwnd);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return 1;
    }
    ShowWindow(hwnd, SW_SHOWDEFAULT);
    UpdateWindow(hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.FrameRounding = 4.0f;
    style.WindowRounding = 4.0f;
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;

    ImGui_ImplWin32_InitForOpenGL(hwnd);
    ImGui_ImplOpenGL3_Init();

    {
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 2;
        static const ImWchar ranges[] = {
            0x0020, 0x00FF, 0x2000, 0x206F, 0x3000, 0x30FF, 0x31F0, 0x31FF,
            0xFF00, 0xFFEF, 0x4E00, 0x9FAF, 0
        };
        ImFont* f = io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/msyh.ttc", 18.0f * scale, &cfg, ranges);
        if (!f) f = io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/simhei.ttf", 18.0f * scale, &cfg, ranges);
        if (!f) io.Fonts->AddFontDefault();
    }

    tryAutoLogin(st);

    bool done = false;
    while (!done) {
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;
        if (IsIconic(hwnd)) { Sleep(10); continue; }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        if (!st.loggedIn) loginScreen(st);
        else mainScreen(st);
        st.toast.draw();

        ImGui::Render();
        glViewport(0, 0, g_width, g_height);
        glClearColor(0.10f, 0.11f, 0.13f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        snapshotIfRequested();
        SwapBuffers(g_hDC);
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(g_hRC);
    ReleaseDC(hwnd, g_hDC);
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return 0;
}
