#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_D3D11
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <openxr/openxr_platform.h>

#include "book_vr_shared.h"
#include "screen_layout.h"
#include "stereo.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

static void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

static void checkXr(XrResult result, const char* operation) {
    if (XR_FAILED(result))
        throw std::runtime_error(std::string(operation) + " failed (OpenXR " + std::to_string(result) + ").");
}
#define XR(call) checkXr((call), #call)

struct Handle {
    HANDLE value{};
    ~Handle() { if (value) CloseHandle(value); }
};

static LONG flag(volatile LONG& value) { return InterlockedCompareExchange(&value, 0, 0); }

struct Channel {
    Handle mapping, mutex, stop;
    BookVrShared* data{};
    Channel(const std::wstring& name) {
        mutex.value = CreateMutexW(nullptr, FALSE, (name + L".lock").c_str());
        stop.value = OpenEventW(SYNCHRONIZE, FALSE, (name + L".stop").c_str());
        mapping.value = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                           sizeof(BookVrShared), name.c_str());
        require(mutex.value && stop.value && mapping.value && GetLastError() != ERROR_ALREADY_EXISTS,
                "Cannot create the VR frame channel.");
        data = static_cast<BookVrShared*>(MapViewOfFile(mapping.value, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(*data)));
        require(data != nullptr, "Cannot map the VR frame channel.");
        data->version = BOOK_VR_VERSION;
        InterlockedExchange(&data->eye_separation_tenths_mm, 500);
        InterlockedExchange(&data->alive, 1);
    }
    ~Channel() {
        InterlockedExchange(&data->alive, 0);
        UnmapViewOfFile(data);
    }
    bool stopped() const { return WaitForSingleObject(stop.value, 0) == WAIT_OBJECT_0; }
    bool lock() const {
        const auto status = WaitForSingleObject(mutex.value, 0);
        return status == WAIT_OBJECT_0 || status == WAIT_ABANDONED;
    }
    void unlock() const { ReleaseMutex(mutex.value); }
    bool read(BookVrFrame& frame, BookVrOverlay* overlay = nullptr) const {
        if (!lock()) return false;
        const bool changed = data->frame.serial != frame.serial;
        if (changed) {
            frame.serial = data->frame.serial;
            frame.has_right_eye = data->frame.has_right_eye;
            memcpy(frame.rgba, data->frame.rgba, sizeof(frame.rgba));
            if (frame.has_right_eye) memcpy(frame.right_rgba, data->frame.right_rgba, sizeof(frame.right_rgba));
        }
        const bool overlayChanged = overlay && data->overlay.serial != overlay->serial;
        if (overlayChanged) {
            overlay->serial = data->overlay.serial;
            overlay->visible = data->overlay.visible;
            overlay->linear_color = data->overlay.linear_color;
            if (overlay->visible) memcpy(overlay->rgba, data->overlay.rgba, sizeof(overlay->rgba));
        }
        unlock();
        return changed || overlayChanged;
    }
    void tracking(const std::array<float, 5>& look, bool tracked) const {
        if (!lock()) return;
        memcpy(data->look, look.data(), sizeof(data->look));
        data->look_time = tracked ? GetTickCount64() : 0;
        unlock();
    }
};

struct Options {
    bool menu{}, headLook{}, recenter{}, performance{};
    int row{}, depth{100}, eyeSeparationMm{50};

    bool update(BookVrShared& shared) {
        bool changed = false;
        for (LONG i = flag(shared.key_read); i != flag(shared.key_write); i = (i + 1) % 32) {
            const int key = shared.keys[i];
            InterlockedExchange(&shared.key_read, (i + 1) % 32);
            // SDL scancodes use USB keyboard usages.
            if (key == 53) menu = !menu;                          // grave
            else if (menu && key == 41) menu = false;             // Escape
            else if (menu && key == 74) recenter = true;           // Home
            else if (menu && (key == 81 || key == 82)) row = std::clamp(row + (key == 81 ? 1 : -1), 0, 3);
            else if (menu && (key == 79 || key == 80)) {
                if (row == 0) headLook = key == 79;
                if (row == 1) depth = std::clamp(depth + (key == 79 ? 10 : -10), 0, 150);
                if (row == 2) eyeSeparationMm = std::clamp(eyeSeparationMm + (key == 79 ? 2 : -2), 0, 80);
                if (row == 3) performance = key == 79;
            }
            changed = true;
        }
        if (changed) {
            InterlockedExchange(&shared.menu_open, menu);
            InterlockedExchange(&shared.eye_separation_tenths_mm, std::min(800, eyeSeparationMm * depth / 10));
            printf("VR menu %s, view %s, 3D depth %d%%, eye separation %d mm, FPS %s\n",
                   menu ? "open" : "closed", headLook ? "head-look" : "screen", depth,
                   eyeSeparationMm, performance ? "on" : "off");
        }
        return changed;
    }
};

static constexpr int panelWidth = 560, panelHeight = 258;
static constexpr int width = BOOK_VR_WIDTH, height = BOOK_VR_HEIGHT;

static std::vector<uint32_t> drawPanel(const Options& options, unsigned fps) {
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), panelWidth, -panelHeight, 1, 32, BI_RGB};
    HDC dc = CreateCompatibleDC(nullptr);
    void* pixels{};
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!dc || !bitmap) {
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        throw std::runtime_error("Cannot draw the VR settings panel.");
    }
    auto original = SelectObject(dc, bitmap);
    SetBkMode(dc, TRANSPARENT);
    const auto fill = [&](RECT area, COLORREF color) {
        HBRUSH brush = CreateSolidBrush(color);
        FillRect(dc, &area, brush);
        DeleteObject(brush);
    };
    const auto label = [&](const wchar_t* text, RECT area, int size, COLORREF color, UINT alignment = DT_LEFT) {
        HFONT font = CreateFontW(-size, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
        auto old = SelectObject(dc, font);
        SetTextColor(dc, color);
        DrawTextW(dc, text, -1, &area, alignment | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, old);
        DeleteObject(font);
    };
    constexpr auto white = RGB(248, 243, 255), purple = RGB(199, 161, 255);
    fill({0, 0, panelWidth, panelHeight}, RGB(21, 16, 30));
    fill({0, 0, panelWidth, 3}, purple);
    if (options.menu) {
        label(L"VR display", {22, 10, 540, 51}, 32, white);
        const wchar_t* names[] = {L"View", L"3D depth", L"Eye separation (IPD)", L"Game FPS"};
        const auto depth = std::to_wstring(options.depth) + L"%";
        const auto separation = std::to_wstring(options.eyeSeparationMm) + L" mm";
        const wchar_t* values[] = { options.headLook ? L"Head-look" : L"Floating screen",
                                    depth.c_str(), separation.c_str(), options.performance ? L"On" : L"Off" };
        for (int i = 0; i < 4; ++i) {
            const int y = 57 + 38 * i;
            if (i == options.row) fill({12, y, 548, y + 35}, RGB(64, 42, 94));
            label(names[i], {24, y, 260, y + 35}, 22, white);
            label(values[i], {260, y, 526, y + 35}, 22, purple, DT_RIGHT);
        }
        label(L"Arrows to adjust     ~ or Esc to close     Home to recenter",
              {22, 218, 540, 252}, 17, purple);
    } else {
        const auto rate = L"Game capture  " + std::to_wstring(fps) + L" FPS";
        label(rate.c_str(), {22, 5, 540, 40}, 24, white);
    }
    GdiFlush();
    std::vector<uint32_t> rgba(panelWidth * panelHeight);
    const auto* source = static_cast<const uint32_t*>(pixels);
    for (size_t i = 0; i < rgba.size(); ++i) {
        uint32_t c = source[i];
        rgba[i] = 0xff000000u | (c & 0xff00u) | ((c & 0xffu) << 16) | ((c >> 16) & 0xffu);
    }
    SelectObject(dc, original);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return rgba;
}

struct Renderer {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
    ComPtr<ID3D11Buffer> uniforms;
    ComPtr<ID3D11RasterizerState> rasterizer;
    ComPtr<ID3D11Texture2D> color, right, menu, hostOverlay;
    ComPtr<ID3D11ShaderResourceView> colorView, rightView, menuView, hostOverlayView;
    DXGI_FORMAT format{DXGI_FORMAT_R8G8B8A8_UNORM_SRGB};
    uint32_t serial{}, overlaySerial{};
    bool validStereo{}, overlayVisible{}, overlayLinear{};
    int previousPanel{};
    unsigned captured{}, fps{};
    uint64_t fpsTime{GetTickCount64()};

    void createDevice(IDXGIAdapter* adapter, D3D_FEATURE_LEVEL minimum) {
        const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
        D3D_FEATURE_LEVEL actual{};
        require(SUCCEEDED(D3D11CreateDevice(adapter, adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE,
                                           nullptr, 0, levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
                                           &device, &actual, &context)) && actual >= minimum,
                "Cannot create the Direct3D 11 device.");
    }
    ComPtr<ID3D11Texture2D> texture(int w, int h, DXGI_FORMAT fmt, UINT bind, bool read = false) {
        D3D11_TEXTURE2D_DESC info{};
        info.Width = w; info.Height = h;
        info.MipLevels = info.ArraySize = info.SampleDesc.Count = 1;
        info.Format = fmt;
        info.Usage = read ? D3D11_USAGE_STAGING : D3D11_USAGE_DEFAULT;
        info.BindFlags = bind;
        info.CPUAccessFlags = read ? D3D11_CPU_ACCESS_READ : 0;
        ComPtr<ID3D11Texture2D> result;
        require(SUCCEEDED(device->CreateTexture2D(&info, nullptr, &result)), "Cannot allocate a VR texture.");
        return result;
    }
    static ComPtr<ID3DBlob> shader(const char* entry, const char* target) {
        ComPtr<ID3DBlob> code, diagnostic;
        if (FAILED(D3DCompile(stereoShader, sizeof(stereoShader) - 1, "Book VR stereo", nullptr, nullptr,
                              entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &diagnostic))) {
            throw std::runtime_error(diagnostic ? static_cast<const char*>(diagnostic->GetBufferPointer()) :
                                     "Cannot compile the VR stereo shader.");
        }
        return code;
    }
    void setup() {
        auto vs = shader("vertex", "vs_5_0"), ps = shader("fragment", "ps_5_0");
        require(SUCCEEDED(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &vertex)) &&
                SUCCEEDED(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &pixel)),
                "Cannot create the VR shaders.");
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = 16;
        desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        require(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &uniforms)), "Cannot create VR shader uniforms.");
        D3D11_RASTERIZER_DESC raster{};
        raster.FillMode = D3D11_FILL_SOLID;
        raster.CullMode = D3D11_CULL_NONE;
        raster.DepthClipEnable = TRUE;
        require(SUCCEEDED(device->CreateRasterizerState(&raster, &rasterizer)),
                "Cannot create VR rasterizer state.");
        color = texture(width, height, format, D3D11_BIND_SHADER_RESOURCE);
        right = texture(width, height, format, D3D11_BIND_SHADER_RESOURCE);
        menu = texture(panelWidth, panelHeight, format, D3D11_BIND_SHADER_RESOURCE);
        hostOverlay = texture(width, height, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
        require(SUCCEEDED(device->CreateShaderResourceView(color.Get(), nullptr, &colorView)) &&
                SUCCEEDED(device->CreateShaderResourceView(right.Get(), nullptr, &rightView)) &&
                SUCCEEDED(device->CreateShaderResourceView(menu.Get(), nullptr, &menuView)) &&
                SUCCEEDED(device->CreateShaderResourceView(hostOverlay.Get(), nullptr, &hostOverlayView)),
                "Cannot load the VR shader textures.");
    }
    bool upload(const BookVrFrame& frame, const Options& options, bool dirty, const BookVrOverlay* overlay = nullptr) {
        const bool fresh = frame.serial != serial;
        if (fresh) {
            serial = frame.serial;
            context->UpdateSubresource(color.Get(), 0, nullptr, frame.rgba, width * 4, 0);
            validStereo = frame.has_right_eye != 0;
            if (validStereo) context->UpdateSubresource(right.Get(), 0, nullptr, frame.right_rgba, width * 4, 0);
            ++captured;
        }
        if (overlay && overlay->serial != overlaySerial) {
            overlaySerial = overlay->serial;
            overlayVisible = overlay->visible != 0;
            overlayLinear = overlay->linear_color != 0;
            if (overlayVisible)
                context->UpdateSubresource(hostOverlay.Get(), 0, nullptr, overlay->rgba, width * 4, 0);
            dirty = true;
        }
        const auto now = GetTickCount64();
        const bool elapsed = now - fpsTime >= 1000;
        if (elapsed) {
            fps = static_cast<unsigned>(captured * 1000ull / (now - fpsTime));
            captured = 0;
            fpsTime = now;
        }
        const int panel = options.menu ? 2 : options.performance ? 1 : 0;
        if (panel && (dirty || panel != previousPanel || (elapsed && panel == 1))) {
            const auto rgba = drawPanel(options, fps);
            context->UpdateSubresource(menu.Get(), 0, nullptr, rgba.data(), panelWidth * 4, 0);
            dirty = true;
        }
        previousPanel = panel;
        return (fresh || dirty) && serial;
    }
    void draw(ID3D11RenderTargetView* output, int eye, const Options& options) {
        const uint32_t overlayFlags = (overlayVisible ? 1u : 0u) | (overlayLinear ? 2u : 0u) |
                                      (format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ? 4u : 0u);
        const struct {
            uint32_t panel, width, height, overlayFlags;
        } params = { options.menu ? 2u : options.performance ? 1u : 0u, width, height, overlayFlags };
        context->UpdateSubresource(uniforms.Get(), 0, nullptr, &params, 0, 0);
        const D3D11_VIEWPORT viewport{ 0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1 };
        context->RSSetViewports(1, &viewport);
        context->RSSetState(rasterizer.Get());
        context->OMSetRenderTargets(1, &output, nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vertex.Get(), nullptr, 0);
        context->PSSetShader(pixel.Get(), nullptr, 0);
        ID3D11Buffer* buffers[]{uniforms.Get()};
        const bool useRight = eye == 1 && validStereo && options.depth > 0 && options.eyeSeparationMm > 0;
        ID3D11ShaderResourceView* inputs[]{useRight ? rightView.Get() : colorView.Get(), menuView.Get(),
                                           hostOverlayView.Get()};
        context->PSSetConstantBuffers(0, 1, buffers);
        context->PSSetShaderResources(0, 3, inputs);
        context->Draw(3, 0);
        context->OMSetRenderTargets(0, nullptr, nullptr);
    }
};
static std::vector<uint32_t> readEye(Renderer& renderer, ID3D11Texture2D* surface);
static void writePpm(const fs::path& file, const std::vector<uint32_t>& pixels);
static void writeOverlayCapture(const fs::path& folder, const BookVrFrame& frame, const BookVrOverlay& overlay);

struct XrViewer {
    struct Eye {
        XrSwapchain chain{};
        std::vector<ComPtr<ID3D11Texture2D>> images;
    } eyes[2];

    Renderer renderer;
    ComPtr<ID3D11Texture2D> eyeSurface;
    ComPtr<ID3D11RenderTargetView> eyeTarget;
    XrInstance instance{};
    XrSystemId system{};
    XrSession session{};
    XrSpace room{}, local{}, view{}, hands[2]{};
    XrActionSet actions{};
    XrAction grip[2]{}, handPose[2]{}, resize{}, reset{}, otherStick{};
    XrSessionState state{XR_SESSION_STATE_UNKNOWN};
    XrReferenceSpaceType reference{XR_REFERENCE_SPACE_TYPE_STAGE};
    Screen screen;
    QuestExit exitHold;
    fs::path layoutFolder, layoutFile;
    std::optional<XrPosef> neutral;
    std::optional<XrEventDataReferenceSpaceChangePending> originChange;
    bool running{}, exiting{}, layoutDirty{}, lastHeadLook{}, initializedImage{}, roomLocated{}, previousReset{};
    uint64_t lastFrame{};
    bool trace{};
    XrVector3f grabOrigin{};
    XrQuaternionf grabOrientation{};
    uint32_t submittedFrames{};
    int lastSubmittedDepth = -1;
    bool lastSubmittedStereo{};

    ~XrViewer() {
        saveLayout();
        for (auto& eye : eyes) {
            eye.images.clear();
            if (eye.chain) xrDestroySwapchain(eye.chain);
        }
        for (auto hand : hands) if (hand) xrDestroySpace(hand);
        if (view) xrDestroySpace(view);
        if (room && room != local) xrDestroySpace(room);
        if (local) xrDestroySpace(local);
        if (session) xrDestroySession(session);
        if (actions) xrDestroyActionSet(actions);
        if (instance) xrDestroyInstance(instance);
    }
    void saveLayout() {
        if (!layoutDirty || !screen.anchored || layoutFile.empty()) return;
        const auto temp = layoutFile.wstring() + L".tmp";
        std::ofstream file{fs::path(temp)};
        writeScreenLayout(file, reference, screen);
        file.close();
        if (file && MoveFileExW(temp.c_str(), layoutFile.c_str(), MOVEFILE_REPLACE_EXISTING))
            layoutDirty = false;
    }
    XrPath path(const char* name) {
        XrPath result{};
        XR(xrStringToPath(instance, name, &result));
        return result;
    }
    XrAction action(const char* name, const char* label, XrActionType type) {
        XrActionCreateInfo ci{XR_TYPE_ACTION_CREATE_INFO};
        strcpy_s(ci.actionName, name);
        strcpy_s(ci.localizedActionName, label);
        ci.actionType = type;
        XrAction result{};
        XR(xrCreateAction(actions, &ci, &result));
        return result;
    }
    void bindControls() {
        XrActionSetCreateInfo ci{XR_TYPE_ACTION_SET_CREATE_INFO};
        strcpy_s(ci.actionSetName, "floating_screen");
        strcpy_s(ci.localizedActionSetName, "Book of Memories VR display");
        XR(xrCreateActionSet(instance, &ci, &actions));
        std::vector<XrActionSuggestedBinding> bindings;
        for (int i = 0; i < 2; ++i) {
            grip[i] = action(i ? "grab_right" : "grab_left", i ? "Grab screen (right)" : "Grab screen (left)",
                             XR_ACTION_TYPE_FLOAT_INPUT);
            handPose[i] = action(i ? "pose_right" : "pose_left", i ? "Right hand" : "Left hand",
                                 XR_ACTION_TYPE_POSE_INPUT);
            const std::string input = i ? "/user/hand/right/input/" : "/user/hand/left/input/";
            bindings.push_back({grip[i], path((input + "squeeze/value").c_str())});
            bindings.push_back({handPose[i], path((input + "grip/pose").c_str())});
        }
        resize = action("resize", "Resize screen", XR_ACTION_TYPE_VECTOR2F_INPUT);
        reset = action("reset", "Recenter", XR_ACTION_TYPE_BOOLEAN_INPUT);
        otherStick = action("left_click", "Hold both sticks to exit VR", XR_ACTION_TYPE_BOOLEAN_INPUT);
        bindings.push_back({resize, path("/user/hand/right/input/thumbstick")});
        bindings.push_back({reset, path("/user/hand/right/input/thumbstick/click")});
        bindings.push_back({otherStick, path("/user/hand/left/input/thumbstick/click")});
        XrInteractionProfileSuggestedBinding profile{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        profile.interactionProfile = path("/interaction_profiles/oculus/touch_controller");
        profile.countSuggestedBindings = static_cast<uint32_t>(bindings.size());
        profile.suggestedBindings = bindings.data();
        XR(xrSuggestInteractionProfileBindings(instance, &profile));
        XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
        attach.countActionSets = 1;
        attach.actionSets = &actions;
        XR(xrAttachSessionActionSets(session, &attach));
        for (int i = 0; i < 2; ++i) {
            XrActionSpaceCreateInfo space{XR_TYPE_ACTION_SPACE_CREATE_INFO};
            space.action = handPose[i];
            space.poseInActionSpace = identity;
            XR(xrCreateActionSpace(session, &space, &hands[i]));
        }
    }
    void initialize(const fs::path& layoutDirectory) {
        layoutFolder = layoutDirectory;
        const char* ext = XR_KHR_D3D11_ENABLE_EXTENSION_NAME;
        XrInstanceCreateInfo ic{XR_TYPE_INSTANCE_CREATE_INFO};
        strcpy_s(ic.applicationInfo.applicationName, "Silent Hill Book of Memories VR");
        ic.applicationInfo.apiVersion = XR_API_VERSION_1_0;
        ic.enabledExtensionCount = 1;
        ic.enabledExtensionNames = &ext;
        XR(xrCreateInstance(&ic, &instance));
        XrInstanceProperties properties{XR_TYPE_INSTANCE_PROPERTIES};
        XR(xrGetInstanceProperties(instance, &properties));
        printf("OpenXR runtime %s\n", properties.runtimeName);
        XrSystemGetInfo systemInfo{XR_TYPE_SYSTEM_GET_INFO};
        systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        const XrResult status = xrGetSystem(instance, &systemInfo, &system);
        if (status == XR_ERROR_FORM_FACTOR_UNAVAILABLE)
            throw std::runtime_error(std::string(properties.runtimeName) +
                                     " cannot see a headset (XR_ERROR_FORM_FACTOR_UNAVAILABLE).");
        XR(status);

        PFN_xrGetD3D11GraphicsRequirementsKHR graphics{};
        XR(xrGetInstanceProcAddr(instance, "xrGetD3D11GraphicsRequirementsKHR",
                                 reinterpret_cast<PFN_xrVoidFunction*>(&graphics)));
        XrGraphicsRequirementsD3D11KHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR};
        XR(graphics(instance, system, &req));
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> adapter;
        require(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) &&
                SUCCEEDED(factory->EnumAdapterByLuid(req.adapterLuid, IID_PPV_ARGS(&adapter))),
                "Cannot find the graphics adapter selected by the OpenXR runtime.");
        renderer.createDevice(adapter.Get(), req.minFeatureLevel);
        XrGraphicsBindingD3D11KHR binding{XR_TYPE_GRAPHICS_BINDING_D3D11_KHR};
        binding.device = renderer.device.Get();
        XrSessionCreateInfo si{XR_TYPE_SESSION_CREATE_INFO};
        si.next = &binding;
        si.systemId = system;
        XR(xrCreateSession(instance, &si, &session));
        XrReferenceSpaceCreateInfo space{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
        space.poseInReferenceSpace = identity;
        space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
        XR(xrCreateReferenceSpace(session, &space, &local));
        space.referenceSpaceType = reference;
        if (xrCreateReferenceSpace(session, &space, &room) != XR_SUCCESS) {
            reference = XR_REFERENCE_SPACE_TYPE_LOCAL;
            room = local;
        }
        space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
        XR(xrCreateReferenceSpace(session, &space, &view));
        bindControls();

        uint32_t count{};
        XR(xrEnumerateSwapchainFormats(session, 0, &count, nullptr));
        std::vector<int64_t> formats(count);
        XR(xrEnumerateSwapchainFormats(session, count, &count, formats.data()));
        const auto supported = [&](DXGI_FORMAT format) {
            return std::find(formats.begin(), formats.end(), format) != formats.end();
        };
        if (!supported(renderer.format)) renderer.format = DXGI_FORMAT_R8G8B8A8_UNORM;
        require(supported(renderer.format), "The OpenXR runtime has no RGBA8 swapchain format.");
        renderer.setup();

        XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        sc.usageFlags = XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        sc.format = renderer.format;
        sc.width = width;
        sc.height = height;
        sc.sampleCount = sc.faceCount = sc.arraySize = sc.mipCount = 1;
        for (auto& eye : eyes) {
            XR(xrCreateSwapchain(session, &sc, &eye.chain));
            XR(xrEnumerateSwapchainImages(eye.chain, 0, &count, nullptr));
            std::vector<XrSwapchainImageD3D11KHR> images(count, {XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
            XR(xrEnumerateSwapchainImages(eye.chain, count, &count,
                reinterpret_cast<XrSwapchainImageBaseHeader*>(images.data())));
            for (const auto& image : images) eye.images.emplace_back(image.texture);
        }
        // VDXR swapchain textures can be typeless and expose only copy access.
        // Render to a typed texture on the same device and copy each eye into its acquired image.
        eyeSurface = renderer.texture(width, height, renderer.format, D3D11_BIND_RENDER_TARGET);
        require(SUCCEEDED(renderer.device->CreateRenderTargetView(eyeSurface.Get(), nullptr, &eyeTarget)),
                "Cannot create the game eye render target.");
    }
    void events() {
        XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
        while (xrPollEvent(instance, &event) == XR_SUCCESS) {
            if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) exiting = true;
            if (event.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
                const auto& change = reinterpret_cast<const XrEventDataReferenceSpaceChangePending&>(event);
                if (change.referenceSpaceType == reference) originChange = change;
            }
            if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
                state = reinterpret_cast<const XrEventDataSessionStateChanged&>(event).state;
                printf("OpenXR session state %d\n", static_cast<int>(state));
                if (state == XR_SESSION_STATE_READY) {
                    XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO};
                    bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                    XR(xrBeginSession(session, &bi));
                    running = true;
                } else if (state == XR_SESSION_STATE_STOPPING) {
                    XR(xrEndSession(session));
                    running = false;
                } else if (state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING) {
                    exiting = true;
                }
            }
            event = {XR_TYPE_EVENT_DATA_BUFFER};
        }
    }
    void controls(XrTime time, float seconds, Options& options, Channel& channel) {
        constexpr XrSpaceLocationFlags valid = XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
        XrSpaceLocation head{XR_TYPE_SPACE_LOCATION};
        XR(xrLocateSpace(view, room, time, &head));
        if (!roomLocated) {
            if (room != local && (head.locationFlags & valid) != valid) {
                XR(xrLocateSpace(view, local, time, &head));
                if ((head.locationFlags & valid) == valid) {
                    xrDestroySpace(room);
                    room = local;
                    reference = XR_REFERENCE_SPACE_TYPE_LOCAL;
                    originChange.reset();
                }
            }
            if ((head.locationFlags & valid) == valid) {
                roomLocated = true;
                layoutFile = layoutFolder / (reference == XR_REFERENCE_SPACE_TYPE_STAGE
                                              ? L"screen-stage.txt" : L"screen-local.txt");
                std::ifstream file(layoutFile);
                if (file && readScreenLayout(file, reference, screen)) puts("Restored floating-screen placement.");
            }
        }
        if (originChange && originChange->changeTime <= time) {
            if (screen.anchored && originChange->poseValid) {
                screen.pose = relativeTo(originChange->poseInPreviousSpace, screen.pose);
                layoutDirty = true;
            } else screen.anchored = false;
            screen.screenInHand.reset();
            neutral.reset();
            originChange.reset();
        }
        if ((head.locationFlags & valid) != valid) {
            channel.tracking({}, false);
            screen.screenInHand.reset();
            return;
        }
        bool held[2]{}, clicked = false, left = false;
        std::optional<XrPosef> poses[2];
        float size = 0;
        if (state == XR_SESSION_STATE_FOCUSED) {
            const XrActiveActionSet set{actions, XR_NULL_PATH};
            XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
            sync.countActiveActionSets = 1;
            sync.activeActionSets = &set;
            const auto status = xrSyncActions(session, &sync);
            XR(status);
            if (status == XR_SUCCESS) {
                XrActionStateGetInfo ai{XR_TYPE_ACTION_STATE_GET_INFO};
                XrActionStateBoolean button{XR_TYPE_ACTION_STATE_BOOLEAN};
                ai.action = reset;
                XR(xrGetActionStateBoolean(session, &ai, &button));
                clicked = button.isActive && button.currentState;
                ai.action = otherStick;
                XR(xrGetActionStateBoolean(session, &ai, &button));
                left = button.isActive && button.currentState;
                ai.action = resize;
                XrActionStateVector2f stick{XR_TYPE_ACTION_STATE_VECTOR2F};
                XR(xrGetActionStateVector2f(session, &ai, &stick));
                if (stick.isActive) size = stick.currentState.y;
                for (int i = 0; i < 2; ++i) {
                    ai.action = grip[i];
                    XrActionStateFloat pressure{XR_TYPE_ACTION_STATE_FLOAT};
                    XR(xrGetActionStateFloat(session, &ai, &pressure));
                    if (!pressure.isActive || pressure.currentState < (screen.grabbed == i ? .35f : .65f)) continue;
                    XrSpaceLocation pose{XR_TYPE_SPACE_LOCATION};
                    XR(xrLocateSpace(hands[i], room, time, &pose));
                    if ((pose.locationFlags & valid) == valid) {
                        held[i] = true;
                        poses[i] = pose.pose;
                    }
                }
            }
        }
        if (exitHold.update(left, clicked, QuestExit::Clock::now())) {
            exiting = true;
            return;
        }
        const bool controllerReset = clicked && !left;
        const bool recenter = options.recenter || (controllerReset && !previousReset);
        previousReset = controllerReset;
        const int previousGrab = screen.grabbed;
        const float previousWidth = screen.width;
        if (options.headLook || options.menu) {
            held[0] = held[1] = false;
            size = 0;
        }
        const bool resetScreen = recenter && !options.headLook;
        screen.update(head.pose, resetScreen, held, poses, size, seconds);
        if (trace) {
            const auto& p = screen.pose.position;
            const auto& q = screen.pose.orientation;
            if (previousGrab >= 0 && previousGrab != screen.grabbed) {
                const auto d = p - grabOrigin;
                const float angle = 2 * std::acos(std::clamp(std::abs(q.x * grabOrientation.x +
                    q.y * grabOrientation.y + q.z * grabOrientation.z + q.w * grabOrientation.w), 0.f, 1.f));
                printf("Grip %s released after moving %.3f m and rotating %.1f degrees\n",
                       previousGrab ? "right" : "left", std::sqrt(d.x*d.x + d.y*d.y + d.z*d.z), angle * 57.29578f);
            }
            if (screen.grabbed >= 0 && previousGrab != screen.grabbed) {
                grabOrigin = p;
                grabOrientation = q;
                printf("Grip %s grabbed screen at %.3f %.3f %.3f\n", screen.grabbed ? "right" : "left", p.x, p.y, p.z);
            }
            if (resetScreen) printf("Screen recentered, width %.2f m\n", screen.width);
        }
        layoutDirty |= resetScreen || screen.grabbed >= 0 || previousWidth != screen.width;
        if (resetScreen || (previousGrab >= 0 && screen.grabbed < 0)) saveLayout();
        options.recenter = false;

        if (options.headLook != lastHeadLook || recenter) neutral.reset();
        lastHeadLook = options.headLook;
        if (!options.headLook) { channel.tracking({}, false); return; }
        if (options.menu || state != XR_SESSION_STATE_FOCUSED) return;
        if (!neutral) neutral = head.pose;
        const auto relative = relativeTo(*neutral, head.pose);
        const auto forward = rotate(relative.orientation, {0, 0, -1});
        channel.tracking({
            std::clamp(std::atan2(forward.x, -forward.z), -.70f, .70f),
            std::clamp(std::asin(std::clamp(forward.y, -1.f, 1.f)), -.40f, .40f),
            std::clamp(relative.position.x * 3, -2.f, 2.f),
            std::clamp(relative.position.y * 3, -2.f, 2.f),
            std::clamp(relative.position.z * -3, -2.f, 2.f)
        }, true);
    }
    void frame(Channel& channel, BookVrFrame& data, BookVrOverlay& overlay, Options& options, bool& dirty,
               const fs::path& captureFolder) {
        XrFrameState frameState{XR_TYPE_FRAME_STATE};
        XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
        XR(xrWaitFrame(session, &wait, &frameState));
        XrFrameBeginInfo begin{XR_TYPE_FRAME_BEGIN_INFO};
        XR(xrBeginFrame(session, &begin));
        const auto now = GetTickCount64();
        const float seconds = lastFrame ? std::min((now - lastFrame) * .001f, .05f) : .011f;
        lastFrame = now;
        controls(frameState.predictedDisplayTime, seconds, options, channel);
        XrCompositionLayerQuad layers[2]{{XR_TYPE_COMPOSITION_LAYER_QUAD}, {XR_TYPE_COMPOSITION_LAYER_QUAD}};
        const XrCompositionLayerBaseHeader* headers[2]{};
        XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
        end.displayTime = frameState.predictedDisplayTime;
        end.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        const bool capture = !captureFolder.empty() && state == XR_SESSION_STATE_FOCUSED &&
                             fs::exists(captureFolder / L"capture");
        std::vector<uint32_t> capturedEyes[2];
        if (frameState.shouldRender && screen.anchored && !exiting) {
            channel.read(data, &overlay);
            if (renderer.upload(data, options, dirty || capture, &overlay)) {
                for (int i = 0; i < 2; ++i) {
                    auto& eye = eyes[i];
                    uint32_t index{};
                    XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
                    XR(xrAcquireSwapchainImage(eye.chain, &acquire, &index));
                    XrSwapchainImageWaitInfo imageWait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
                    imageWait.timeout = XR_INFINITE_DURATION;
                    XR(xrWaitSwapchainImage(eye.chain, &imageWait));
                    renderer.draw(eyeTarget.Get(), i, options);
                    renderer.context->CopyResource(eye.images.at(index).Get(), eyeSurface.Get());
                    renderer.context->Flush();
                    XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
                    XR(xrReleaseSwapchainImage(eye.chain, &release));
                    if (capture) capturedEyes[i] = readEye(renderer, eyeSurface.Get());
                }
                initializedImage = true;
            }
            dirty = false;
            if (initializedImage) {
                for (int i = 0; i < 2; ++i) {
                    auto& layer = layers[i];
                    layer.space = options.headLook ? view : room;
                    layer.eyeVisibility = i == 0 ? XR_EYE_VISIBILITY_LEFT : XR_EYE_VISIBILITY_RIGHT;
                    layer.subImage = {eyes[i].chain, {{0, 0}, {width, height}}, 0};
                    layer.pose = options.headLook ? XrPosef{identity.orientation, {0, 0, -1.55f}} : screen.pose;
                    const float w = options.headLook ? 2.55f : screen.width;
                    layer.size = {w, w * height / width};
                    headers[i] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer);
                }
                end.layerCount = 2;
                end.layers = headers;
            }
        }
        XR(xrEndFrame(session, &end));
        if (end.layerCount == 2) {
            if (!submittedFrames++) puts("Submitted the first game frame to the OpenXR compositor.");
            const bool stereo = renderer.validStereo && options.depth > 0 && options.eyeSeparationMm > 0;
            if (trace && (lastSubmittedDepth != options.depth || lastSubmittedStereo != stereo ||
                          submittedFrames % 900 == 0)) {
                printf("OpenXR presented %u frames, game frame %u, depth %d%%, %s, head tracking %s\n",
                       submittedFrames, renderer.serial, options.depth, stereo ? "stereo" : "mono",
                       flag(channel.data->tracking_applied) ? "applied" : "idle");
            }
            lastSubmittedDepth = options.depth;
            lastSubmittedStereo = stereo;
            if (!capturedEyes[0].empty() && !capturedEyes[1].empty()) {
                writePpm(captureFolder / L"left.ppm", capturedEyes[0]);
                writePpm(captureFolder / L"right.ppm", capturedEyes[1]);
                writeOverlayCapture(captureFolder, data, overlay);
                printf("OpenXR accepted both captured eyes at submission %u, game frame %u, overlay %u (%s), focused\n",
                       submittedFrames, data.serial, overlay.serial, overlay.visible ? "visible" : "hidden");
                fs::remove(captureFolder / L"capture");
            }
        }
    }
};
static void ready(const fs::path& folder) {
    std::ofstream readyFile(folder / L"ready");
    readyFile << "ready\n";
    readyFile.close();
    require(bool(readyFile), "Cannot tell the launcher that VR is ready.");
}

static std::vector<uint32_t> readEye(Renderer& renderer, ID3D11Texture2D* surface) {
    auto staging = renderer.texture(width, height, renderer.format, 0, true);
    renderer.context->CopyResource(staging.Get(), surface);
    D3D11_MAPPED_SUBRESOURCE map{};
    require(SUCCEEDED(renderer.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map)),
            "Cannot read the test eye.");
    std::vector<uint32_t> output(BOOK_VR_PIXELS);
    for (int y = 0; y < height; ++y)
        memcpy(output.data() + y * width, static_cast<const char*>(map.pData) + y * map.RowPitch, width * 4);
    renderer.context->Unmap(staging.Get(), 0);
    return output;
}

static std::vector<uint32_t> captureEye(Renderer& renderer, const Options& options, int eye) {
    auto surface = renderer.texture(width, height, renderer.format, D3D11_BIND_RENDER_TARGET);
    ComPtr<ID3D11RenderTargetView> target;
    require(SUCCEEDED(renderer.device->CreateRenderTargetView(surface.Get(), nullptr, &target)),
            "Cannot create the test eye target.");
    renderer.draw(target.Get(), eye, options);
    return readEye(renderer, surface.Get());
}

static void writePpm(const fs::path& file, const std::vector<uint32_t>& pixels) {
    std::ofstream out(file, std::ios::binary);
    out << "P6\n" << width << ' ' << height << "\n255\n";
    for (const auto pixel : pixels) {
        const char channels[] = {char(pixel), char(pixel >> 8), char(pixel >> 16)};
        out.write(channels, sizeof channels);
    }
    require(bool(out), "Cannot save the VR capture.");
}

static void writeOverlayCapture(const fs::path& folder, const BookVrFrame& frame, const BookVrOverlay& overlay) {
    std::ofstream raw(folder / L"overlay.rgba", std::ios::binary);
    if (overlay.visible) raw.write(reinterpret_cast<const char*>(overlay.rgba), sizeof(overlay.rgba));
    std::ofstream info(folder / L"capture-state");
    info << frame.serial << ' ' << overlay.serial << ' ' << overlay.visible << '\n';
    require(bool(raw) && bool(info), "Cannot save the VR overlay capture.");
}

static void captureOverlayTest(Channel& channel, const fs::path& folder) {
    Renderer renderer;
    renderer.createDevice(nullptr, D3D_FEATURE_LEVEL_11_0);
    renderer.setup();
    auto frame = std::make_unique<BookVrFrame>();
    auto overlay = std::make_unique<BookVrOverlay>();
    Options options;
    ready(folder);
    const auto request = folder / L"capture";
    while (!channel.stopped()) {
        channel.read(*frame, overlay.get());
        renderer.upload(*frame, options, options.update(*channel.data), overlay.get());
        if (frame->serial && fs::exists(request)) {
            writePpm(folder / L"left.ppm", captureEye(renderer, options, 0));
            writePpm(folder / L"right.ppm", captureEye(renderer, options, 1));
            writeOverlayCapture(folder, *frame, *overlay);
            fs::remove(request);
        }
        Sleep(12);
    }
}

static void captureTest(Channel& channel, const fs::path& folder) {
    Renderer renderer;
    renderer.createDevice(nullptr, D3D_FEATURE_LEVEL_11_0);
    renderer.setup();
    auto frame = std::make_unique<BookVrFrame>();
    Options options;
    ready(folder);
    unsigned depthFrames = 0;
    const auto until = GetTickCount64() + 300000;
    unsigned cameraFrames = 0;
    while (!channel.stopped() && GetTickCount64() < until) {
        const bool changed = options.update(*channel.data);
        if (channel.read(*frame)) {
            renderer.upload(*frame, options, changed);
            if (renderer.validStereo) ++depthFrames;
            if (depthFrames >= 100) {
                const bool applied = InterlockedExchange(&channel.data->tracking_applied, 0) != 0;
                cameraFrames += applied && renderer.validStereo;
                channel.tracking({ .12f, .08f, .15f, 0, 0 }, true);
                if (cameraFrames >= 35) break;
            }
        }
        Sleep(4);
    }
    channel.tracking({}, false);
    require(depthFrames >= 100, "No sustained world depth was received from the game.");
    Options mono;
    mono.depth = 0;
    require(captureEye(renderer, mono, 0) == captureEye(renderer, mono, 1),
            "Stereo eyes differ with depth off.");
    Options stereo;
    const auto left = captureEye(renderer, stereo, 0), right = captureEye(renderer, stereo, 1);
    writePpm(folder / L"left.ppm", left);
    writePpm(folder / L"right.ppm", right);
    writePpm(folder / L"color.ppm", std::vector<uint32_t>(frame->rgba, frame->rgba + BOOK_VR_PIXELS));
    require(left != right, "The extra game camera did not produce a distinct right-eye image.");
    require(captureEye(renderer, stereo, 0) == captureEye(renderer, mono, 0),
            "Stereo changed the original left-eye camera.");
    stereo.menu = true;
    renderer.upload(*frame, stereo, true);
    writePpm(folder / L"menu.ppm", captureEye(renderer, stereo, 0));
    printf("PASS: %u paired game frames, matching eyes at 0%% and a distinct right camera at 100%%. Frame %u.\n",
           depthFrames, frame->serial);
    require(cameraFrames >= 35, "The replay did not reach a player camera that accepted head tracking.");
    printf("PASS: the player camera applied %u tracked VR samples during gameplay.\n", cameraFrames);
    const auto checkSeparation = [&](LONG tenthsMm) {
        InterlockedExchange(&channel.data->eye_separation_tenths_mm, tenthsMm);
        const auto until = GetTickCount64() + 10000;
        unsigned consecutive = 0;
        while (!channel.stopped() && GetTickCount64() < until) {
            if (channel.read(*frame)) {
                consecutive = (frame->has_right_eye != 0) == (tenthsMm != 0) ? consecutive + 1 : 0;
                if (consecutive >= 5) return;
            }
            Sleep(4);
        }
        throw std::runtime_error("The game render did not respond to the eye separation control.");
    };
    checkSeparation(0);
    checkSeparation(750);
    require(std::memcmp(frame->rgba, frame->right_rgba, sizeof frame->rgba) != 0,
            "The game returned identical images at 75 mm eye separation.");
    puts("PASS: the game omitted the second eye at 0 mm and rendered a separate right eye at 75 mm.");
}

static void testControls(const fs::path& folder) {
    Screen screen;
    bool hold[2]{};
    std::optional<XrPosef> hands[2];
    screen.update(identity, false, hold, hands, 0, .011f);
    require(screen.anchored && screen.pose.position.z == -2.1f, "Initial placement failed.");
    hold[1] = true;
    hands[1] = identity;
    screen.update(identity, false, hold, hands, 0, .011f);
    require(screen.grabbed == 1 && screen.pose.position.x == 0, "Grab snapped the screen.");
    hands[1]->position.x = 1;
    for (int i = 0; i < 30; ++i) screen.update(identity, false, hold, hands, 1, .011f);
    require(screen.pose.position.x > .95f && screen.width > Screen::defaultWidth, "Move/resize failed.");
    hold[1] = false;
    screen.update(identity, false, hold, hands, 0, .011f);
    require(screen.grabbed < 0 && screen.pose.position.x > .95f, "Release moved the screen.");
    {
        std::ofstream file(folder / L"test-layout.txt");
        writeScreenLayout(file, XR_REFERENCE_SPACE_TYPE_STAGE, screen);
    }
    Screen restored;
    std::ifstream file(folder / L"test-layout.txt");
    require(readScreenLayout(file, XR_REFERENCE_SPACE_TYPE_STAGE, restored) &&
            screen.width == restored.width && screen.pose.position.x == restored.pose.position.x,
            "Screen layout round-trip failed.");
    screen.update(identity, true, hold, hands, 0, .011f);
    require(screen.width == Screen::defaultWidth && screen.pose.position.x == 0, "Recenter failed.");
    hold[0] = true;
    hands[0] = identity;
    screen.update(identity, false, hold, hands, 0, .011f);
    require(screen.grabbed == 0 && screen.pose.position.x == 0, "Left grab snapped the screen.");
    hands[0]->position.x = -.25f;
    hands[0]->orientation = {0, 0, std::sin(.125f), std::cos(.125f)};
    for (int i = 0; i < 30; ++i) screen.update(identity, false, hold, hands, 0, .011f);
    require(screen.pose.position.x < -.23f && screen.pose.orientation.z > .11f,
            "The screen did not follow the left grip position and tilt.");
    hold[0] = false;
    const auto released = screen.pose;
    screen.update(identity, false, hold, hands, 0, .011f);
    require(screen.grabbed < 0 && screen.pose.position.x == released.position.x &&
            screen.pose.orientation.z == released.orientation.z, "Left release moved the screen.");
    puts("PASS: both grips, movement, tilt, resize, release, persistence and recenter.");
    auto input = std::make_unique<BookVrShared>();
    Options options;
    const int keys[] = {53, 79, 81, 80, 81, 79, 81, 79, 74, 53};
    std::copy(std::begin(keys), std::end(keys), input->keys);
    input->key_write = ARRAYSIZE(keys);
    options.update(*input);
    require(!options.menu && options.headLook && options.depth == 90 &&
            options.eyeSeparationMm == 52 && flag(input->eye_separation_tenths_mm) == 468 &&
            options.performance && options.recenter, "VR tilde menu controls failed.");
    puts("PASS: tilde menu, view selection, depth, FPS and recenter keys.");
}

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    try {
        if (argc == 3 && std::wstring(argv[1]) == L"--test-controls") {
            testControls(argv[2]);
            return 0;
        }
        require(argc >= 4, "Usage: BookOfMemoriesVR.exe channel session-folder layout-folder [--capture-test]");
        Channel channel(argv[1]);
        const fs::path folder = argv[2];
        if (argc == 5 && std::wstring(argv[4]) == L"--capture-test") {
            captureTest(channel, folder);
            return 0;
        }
        if (argc == 5 && std::wstring(argv[4]) == L"--capture-overlay") {
            captureOverlayTest(channel, folder);
            return 0;
        }
        XrViewer viewer;
        const fs::path captureFolder = argc == 5 && std::wstring(argv[4]) == L"--capture-live-overlay" ? folder : fs::path{};
        viewer.trace = GetEnvironmentVariableW(L"BOOK_VR_TEST_TRACE", nullptr, 0) != 0;
        viewer.initialize(argv[3]);
        ready(folder);
        auto game = std::make_unique<BookVrFrame>();
        auto overlay = std::make_unique<BookVrOverlay>();
        Options options;
        bool dirty = true;
        while (!channel.stopped() && !viewer.exiting) {
            viewer.events();
            dirty |= options.update(*channel.data);
            if (viewer.running && !viewer.exiting) viewer.frame(channel, *game, *overlay, options, dirty, captureFolder);
            else Sleep(12);
        }
        channel.tracking({}, false);
        if (viewer.running && !viewer.exiting && xrRequestExitSession(viewer.session) == XR_SUCCESS) {
            const auto deadline = GetTickCount64() + 500;
            while (viewer.running && !viewer.exiting && GetTickCount64() < deadline) {
                viewer.events();
                Sleep(10);
            }
        }
        return 0;
    } catch (const std::exception& error) {
        fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
