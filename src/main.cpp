#include <Windows.h>

#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl3.h>

#include <filesystem>
#include <string>

#include "core/app.hpp"

namespace fs = std::filesystem;

namespace {

ImVec4 rgba(int r, int g, int b, int a = 255) {
    return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f);
}

fs::path executableDirectory() {
    std::wstring buffer(MAX_PATH, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    buffer.resize(length);
    return fs::path(buffer).parent_path();
}

void applySolarizedDarkTheme() {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(18.0f, 16.0f);
    style.FramePadding = ImVec2(14.0f, 10.0f);
    style.CellPadding = ImVec2(10.0f, 10.0f);
    style.ItemSpacing = ImVec2(12.0f, 12.0f);
    style.ItemInnerSpacing = ImVec2(10.0f, 8.0f);
    style.TouchExtraPadding = ImVec2(0.0f, 0.0f);
    style.IndentSpacing = 20.0f;
    style.ScrollbarSize = 14.0f;
    style.GrabMinSize = 10.0f;

    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 0.0f;
    style.PopupBorderSize = 0.0f;
    style.FrameBorderSize = 0.0f;
    style.TabBorderSize = 0.0f;

    style.WindowRounding = 14.0f;
    style.ChildRounding = 14.0f;
    style.FrameRounding = 10.0f;
    style.PopupRounding = 12.0f;
    style.ScrollbarRounding = 12.0f;
    style.GrabRounding = 10.0f;
    style.TabRounding = 10.0f;

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text] = rgba(147, 161, 161);
    colors[ImGuiCol_TextDisabled] = rgba(101, 123, 131);
    colors[ImGuiCol_WindowBg] = rgba(0, 43, 54);
    colors[ImGuiCol_ChildBg] = rgba(7, 54, 66, 140);
    colors[ImGuiCol_PopupBg] = rgba(0, 43, 54, 248);
    colors[ImGuiCol_Border] = rgba(7, 54, 66, 0);
    colors[ImGuiCol_BorderShadow] = rgba(0, 0, 0, 0);
    colors[ImGuiCol_FrameBg] = rgba(7, 54, 66, 210);
    colors[ImGuiCol_FrameBgHovered] = rgba(14, 67, 80, 220);
    colors[ImGuiCol_FrameBgActive] = rgba(18, 78, 93, 235);
    colors[ImGuiCol_TitleBg] = rgba(0, 43, 54);
    colors[ImGuiCol_TitleBgActive] = rgba(0, 43, 54);
    colors[ImGuiCol_TitleBgCollapsed] = rgba(0, 43, 54);
    colors[ImGuiCol_MenuBarBg] = rgba(0, 50, 61);
    colors[ImGuiCol_ScrollbarBg] = rgba(0, 43, 54, 110);
    colors[ImGuiCol_ScrollbarGrab] = rgba(88, 110, 117, 150);
    colors[ImGuiCol_ScrollbarGrabHovered] = rgba(101, 123, 131, 180);
    colors[ImGuiCol_ScrollbarGrabActive] = rgba(131, 148, 150, 215);
    colors[ImGuiCol_CheckMark] = rgba(42, 161, 152);
    colors[ImGuiCol_SliderGrab] = rgba(38, 139, 210);
    colors[ImGuiCol_SliderGrabActive] = rgba(108, 113, 196);
    colors[ImGuiCol_Button] = rgba(38, 139, 210, 170);
    colors[ImGuiCol_ButtonHovered] = rgba(42, 161, 152, 210);
    colors[ImGuiCol_ButtonActive] = rgba(133, 153, 0, 210);
    colors[ImGuiCol_Header] = rgba(7, 54, 66, 190);
    colors[ImGuiCol_HeaderHovered] = rgba(14, 67, 80, 220);
    colors[ImGuiCol_HeaderActive] = rgba(18, 78, 93, 235);
    colors[ImGuiCol_Separator] = rgba(7, 54, 66, 120);
    colors[ImGuiCol_SeparatorHovered] = rgba(42, 161, 152, 180);
    colors[ImGuiCol_SeparatorActive] = rgba(38, 139, 210, 200);
    colors[ImGuiCol_ResizeGrip] = rgba(38, 139, 210, 65);
    colors[ImGuiCol_ResizeGripHovered] = rgba(42, 161, 152, 160);
    colors[ImGuiCol_ResizeGripActive] = rgba(133, 153, 0, 190);
    colors[ImGuiCol_Tab] = rgba(7, 54, 66, 180);
    colors[ImGuiCol_TabHovered] = rgba(42, 161, 152, 160);
    colors[ImGuiCol_TabActive] = rgba(38, 139, 210, 190);
    colors[ImGuiCol_TabSelected] = rgba(38, 139, 210, 205);
    colors[ImGuiCol_TabDimmed] = rgba(0, 43, 54, 200);
    colors[ImGuiCol_TabDimmedSelected] = rgba(7, 54, 66, 220);
    colors[ImGuiCol_DockingPreview] = rgba(42, 161, 152, 90);
    colors[ImGuiCol_DockingEmptyBg] = rgba(0, 43, 54);
    colors[ImGuiCol_PlotLines] = rgba(42, 161, 152);
    colors[ImGuiCol_PlotLinesHovered] = rgba(203, 75, 22);
    colors[ImGuiCol_PlotHistogram] = rgba(181, 137, 0);
    colors[ImGuiCol_PlotHistogramHovered] = rgba(203, 75, 22);
    colors[ImGuiCol_TableHeaderBg] = rgba(7, 54, 66, 210);
    colors[ImGuiCol_TableBorderStrong] = rgba(7, 54, 66, 0);
    colors[ImGuiCol_TableBorderLight] = rgba(7, 54, 66, 0);
    colors[ImGuiCol_TableRowBg] = rgba(0, 0, 0, 0);
    colors[ImGuiCol_TableRowBgAlt] = rgba(7, 54, 66, 45);
    colors[ImGuiCol_TextLink] = rgba(38, 139, 210);
    colors[ImGuiCol_DragDropTarget] = rgba(42, 161, 152, 220);
    colors[ImGuiCol_NavCursor] = rgba(38, 139, 210, 180);
    colors[ImGuiCol_NavWindowingHighlight] = rgba(38, 139, 210, 170);
    colors[ImGuiCol_NavWindowingDimBg] = rgba(0, 43, 54, 110);
    colors[ImGuiCol_ModalWindowDimBg] = rgba(0, 20, 25, 165);
}

void configureFonts(const fs::path& executableDir) {
    ImGuiIO& io = ImGui::GetIO();
    const fs::path regular = "C:\\Windows\\Fonts\\segoeui.ttf";
    const fs::path semibold = "C:\\Windows\\Fonts\\seguisb.ttf";
    const fs::path materialIcons = executableDir / "assets" / "ui" / "MaterialIcons-Regular.ttf";
    ImFontConfig config{};
    config.OversampleH = 2;
    config.OversampleV = 2;
    config.PixelSnapH = false;

    if (fs::exists(regular)) {
        ImFont* defaultFont = io.Fonts->AddFontFromFileTTF(regular.string().c_str(), 18.0f, &config);
        if (defaultFont != nullptr) {
            io.FontDefault = defaultFont;
        }
        if (fs::exists(semibold)) {
            io.Fonts->AddFontFromFileTTF(semibold.string().c_str(), 20.0f, &config);
        }
    }

    if (fs::exists(materialIcons)) {
        static const ImWchar iconRanges[] = {0xE000, 0xF8FF, 0};
        ImFontConfig iconConfig{};
        iconConfig.MergeMode = true;
        iconConfig.PixelSnapH = true;
        iconConfig.GlyphMinAdvanceX = 18.0f;
        io.Fonts->AddFontFromFileTTF(materialIcons.string().c_str(), 18.0f, &iconConfig, iconRanges);
    }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    if (!glfwInit()) {
        return 1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(1600, 900, "Venge Mod Manager", nullptr, nullptr);
    if (window == nullptr) {
        glfwTerminate();
        CoUninitialize();
        return 1;
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    if (!gladLoadGL(reinterpret_cast<GLADloadfunc>(glfwGetProcAddress))) {
        glfwDestroyWindow(window);
        glfwTerminate();
        CoUninitialize();
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

    ImGui::StyleColorsDark();
    applySolarizedDarkTheme();
    configureFonts(executableDirectory());

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    venge::VengeApp app(executableDirectory());
    app.initialize();

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        app.render();

        ImGui::Render();
        int displayWidth = 0;
        int displayHeight = 0;
        glfwGetFramebufferSize(window, &displayWidth, &displayHeight);
        glViewport(0, 0, displayWidth, displayHeight);
        glClearColor(0.0f, 0.168f, 0.211f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }

    app.shutdown();

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();

    glfwDestroyWindow(window);
    glfwTerminate();
    CoUninitialize();
    return 0;
}
