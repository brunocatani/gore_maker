#include "Window.h"
#include "Actor.h"
#include "Hits.h"
#include "Renderer.h"
#include "Scenario.h"
#include "Skin.h"
#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>
#include <Windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND window,UINT message,WPARAM wParam,LPARAM lParam);

namespace gore {
    namespace {
        using json=nlohmann::json;
        using Microsoft::WRL::ComPtr;

        // How a tool is aimed: one click; one click that scatters a shell's
        // pellets; one click that stabs and then drives the blade through; a
        // drag across the body, which is the swing's path over the skin.
        enum class Aim {Point,Shell,Through,Swing};
        struct Tool {
            const char* name;Aim aim;const char* cause;
            float speed,damage;                     // metres a second; health damage
            bool handgun;float diameter,energy;     // its round: inches and ft lb (0: no round)
            const char* stroke;float bladeWidth,bladeThickness,depth; // a blade: game units
        };
        constexpr Tool kTools[]{
            {"10mm pistol",Aim::Point,"ballistic",370.0f,25.0f,true,0.40f,500.0f,"unknown",0.0f,0.0f,0.0f},
            {".45 pistol",Aim::Point,"ballistic",260.0f,30.0f,true,0.45f,400.0f,"unknown",0.0f,0.0f,0.0f},
            {"5.56 rifle",Aim::Point,"ballistic",940.0f,40.0f,false,0.224f,1300.0f,"unknown",0.0f,0.0f,0.0f},
            {".308 rifle",Aim::Point,"ballistic",830.0f,70.0f,false,0.308f,2600.0f,"unknown",0.0f,0.0f,0.0f},
            {".50 rifle",Aim::Point,"ballistic",900.0f,120.0f,false,0.50f,12000.0f,"unknown",0.0f,0.0f,0.0f},
            {"Shotgun shell",Aim::Shell,"shotgun",400.0f,12.0f,false,0.729f,1900.0f,"unknown",0.0f,0.0f,0.0f},
            {"Laser",Aim::Point,"laser",2000.0f,30.0f,false,0.0f,0.0f,"unknown",0.0f,0.0f,0.0f},
            {"Plasma",Aim::Point,"plasma",300.0f,45.0f,false,0.0f,0.0f,"unknown",0.0f,0.0f,0.0f},
            {"Knife stab",Aim::Point,"knife",4.0f,30.0f,false,0.0f,0.0f,"pierce",2.52f,0.30f,8.0f},
            {"Sword through",Aim::Through,"sword",5.0f,45.0f,false,0.0f,0.0f,"pierce",2.72f,0.35f,30.0f},
            {"Knife slash",Aim::Swing,"knife",5.0f,20.0f,false,0.0f,0.0f,"slash",2.52f,0.30f,0.0f},
            {"Machete slash",Aim::Swing,"machete",6.0f,40.0f,false,0.0f,0.0f,"slash",5.94f,0.30f,0.0f},
            {"Axe chop",Aim::Swing,"axe",7.0f,50.0f,false,0.0f,0.0f,"slash",4.0f,0.6f,0.0f},
            {"Claw rake",Aim::Swing,"claw",8.0f,45.0f,false,0.0f,0.0f,"unknown",0.0f,0.0f,0.0f},
            {"Fist",Aim::Point,"fist",7.0f,20.0f,false,0.0f,0.0f,"unknown",0.0f,0.0f,0.0f},
            {"Baseball bat",Aim::Point,"blunt",9.0f,35.0f,false,0.0f,0.0f,"unknown",0.0f,0.0f,0.0f},
            {"Sledgehammer",Aim::Point,"sledgehammer",8.0f,70.0f,false,0.0f,0.0f,"unknown",0.0f,0.0f,0.0f},
            {"Bite",Aim::Point,"bite",5.0f,30.0f,false,0.0f,0.0f,"unknown",0.0f,0.0f,0.0f}};
        constexpr int kPellets=8;
        constexpr float kGamePerMetre=69.99f;
        constexpr float kDragPixels=8.0f;

        struct Client {std::uint32_t width{},height{};bool resized{};};
        Client* client{};
        LRESULT CALLBACK proc(HWND window,UINT message,WPARAM wParam,LPARAM lParam) {
            if(ImGui_ImplWin32_WndProcHandler(window,message,wParam,lParam))return 1;
            switch(message) {
            case WM_SIZE:
                if(client&&wParam!=SIZE_MINIMIZED){client->width=LOWORD(lParam);client->height=HIWORD(lParam);client->resized=true;}
                return 0;
            case WM_DESTROY:PostQuitMessage(0);return 0;
            default:return DefWindowProcW(window,message,wParam,lParam);
            }
        }
        void check(HRESULT result,const char* what) {if(FAILED(result))throw std::runtime_error(std::string("the window failed ")+what);}
        Vec3 unit(const Vec3& v) {const float l=std::sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);return l>1e-6f?Vec3{v[0]/l,v[1]/l,v[2]/l}:Vec3{0.0f,0.0f,1.0f};}
        Vec3 cross(const Vec3& a,const Vec3& b) {return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
        float dot(const Vec3& a,const Vec3& b) {return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
        // The body part the engine would name for a hit there. The engine reads
        // it from the race's own body-part data; this is by where it landed.
        const char* spotOf(const Actor& actor,const SkinHit& met) {
            if(actor.shapes[met.shape].name.find("Head")!=std::string::npos)return "head";
            return std::abs(met.world[0])>11.0f||met.world[2]<72.0f?"limb":"torso";
        }
    }

    int openWindow(const std::filesystem::path& scenarioPath,const std::filesystem::path& actionsPath,const std::filesystem::path& pictures) {
        std::ifstream stream(scenarioPath);
        if(!stream)throw std::runtime_error("cannot open "+scenarioPath.string());
        const json scenario=json::parse(stream,nullptr,true,true);
        const auto actor=loadActor(scenarioPath.parent_path()/scenario.at("actor").get<std::string>());
        const Skin skin(actor);

        // Started on its own (the launcher, a shortcut), the program's console is nobody's: it goes.
        if(DWORD sharing[2]{};actionsPath.empty()&&GetConsoleProcessList(sharing,2)==1)FreeConsole();
        // The picture is drawn pixel for pixel on a scaled display, and the panel is sized for it.
        ImGui_ImplWin32_EnableDpiAwareness();
        Client size;client=&size;
        WNDCLASSEXW windowClass{};windowClass.cbSize=sizeof(windowClass);windowClass.style=CS_CLASSDC;windowClass.lpfnWndProc=proc;
        windowClass.hInstance=GetModuleHandleW(nullptr);windowClass.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));windowClass.lpszClassName=L"GoreMaker";
        RegisterClassExW(&windowClass);
        const HWND window=CreateWindowExW(0,windowClass.lpszClassName,L"Gore Maker",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1600,1000,nullptr,nullptr,windowClass.hInstance,nullptr);
        if(!window)throw std::runtime_error("the window could not be made");
        RECT area{};GetClientRect(window,&area);
        size.width=static_cast<std::uint32_t>(area.right);size.height=static_cast<std::uint32_t>(area.bottom);size.resized=false;

        Renderer renderer(size.width,size.height,false);
        renderer.load(actor);
        hits::start();
        bool craterCuts=scenario.value("craterMeshCuts",false);
        hits::craterCuts(craterCuts);
        if(scenario.contains("flesh")) {
            const auto& flesh=scenario.at("flesh");
            renderer.flesh(scenarioPath.parent_path()/flesh.at("meat").get<std::string>(),scenarioPath.parent_path()/flesh.at("collar").get<std::string>());
        }
        // What the scenario already does to him; what is clicked comes after it.
        json before=scenario.value("paint",json::array());
        (void)scenario::play(before,actor,skin,renderer);

        ComPtr<IDXGIDevice> dxgi;ComPtr<IDXGIAdapter> adapter;ComPtr<IDXGIFactory2> factory;ComPtr<IDXGISwapChain1> chain;
        check(renderer.device()->QueryInterface(IID_PPV_ARGS(&dxgi)),"asking the device for its adapter");
        check(dxgi->GetAdapter(&adapter),"finding the adapter");
        check(adapter->GetParent(IID_PPV_ARGS(&factory)),"finding the DXGI factory");
        DXGI_SWAP_CHAIN_DESC1 description{};description.Format=DXGI_FORMAT_R8G8B8A8_UNORM;description.SampleDesc.Count=1;
        description.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;description.BufferCount=2;description.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
        check(factory->CreateSwapChainForHwnd(renderer.device(),window,&description,nullptr,nullptr,&chain),"making the swap chain");

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGui::StyleColorsDark();
        ImGui::GetIO().IniFilename=nullptr; // the panel keeps no file of its own
        const float scale=ImGui_ImplWin32_GetDpiScaleForHwnd(window);
        ImGui::GetIO().FontGlobalScale=1.15f*scale;
        ImGui::GetStyle().ScaleAllSizes(scale);
        ImGui_ImplWin32_Init(window);
        ImGui_ImplDX11_Init(renderer.device(),renderer.context());
        if(actionsPath.empty()){ShowWindow(window,SW_SHOWDEFAULT);UpdateWindow(window);}

        Camera camera;
        camera.target={(skin.low[0]+skin.high[0])*0.5f,(skin.low[1]+skin.high[1])*0.5f,(skin.low[2]+skin.high[2])*0.5f};
        camera.yaw=0.0f;camera.pitch=5.0f;camera.distance=240.0f;
        int tool=0,view=0;
        float damage=kTools[0].damage,fromMetres=6.0f,spread=4.0f,bite=0.45f;
        bool running=true,pressing=false;ImVec2 pressed{};
        float elapsed=0.0f; // seconds since the scenario's own moment
        struct Done {json entry;float at{};};
        std::vector<Done> done;
        json last;std::string status="Left click on the body uses the tool.";
        char name[64]="recorded";
        std::mt19937 scatter{0x5EED5EEDu};
        auto then=std::chrono::steady_clock::now();
        ComPtr<ID3D11Texture2D> back;ComPtr<ID3D11RenderTargetView> backView;

        const auto step=[&](float seconds){hits::advance(-elapsed,-(elapsed+seconds));elapsed+=seconds;};
        const auto layOne=[&](const json& entry) {
            json record;
            if(!scenario::lay(entry,actor,skin,renderer,record))return false;
            done.push_back({entry,elapsed});last=record;
            return true;
        };
        const auto use=[&](const ImVec2& from,const ImVec2& to) {
            const Tool& t=kTools[tool];
            const float width=static_cast<float>(size.width),height=static_cast<float>(size.height);
            const Ray ray=rayThrough(camera,width,height,from.x,from.y);
            const auto met=skin.cast(ray.origin,ray.direction);
            if(!met){status="That met no skin.";return;}
            json entry{{"type","hit"},{"cause",t.cause},{"from",ray.origin},{"toward",ray.direction},{"speed",t.speed},{"damage",damage},
                {"spot",spotOf(actor,*met)},{"age",0.0f}};
            if(t.handgun)entry["handgun"]=true;
            if(t.energy>0.0f){entry["round"]={{"diameter",t.diameter},{"energy",t.energy}};entry["range"]=fromMetres*kGamePerMetre;}
            if(t.bladeWidth>0.0f){entry["stroke"]=t.stroke;entry["bladeWidth"]=t.bladeWidth;entry["bladeThickness"]=t.bladeThickness;entry["across"]={0.0f,0.0f,1.0f};}
            switch(t.aim) {
            case Aim::Point:
                if(t.depth>0.0f)entry["depth"]=t.depth;
                (void)layOne(entry);
                break;
            case Aim::Through: {
                // The stab, then the same blade driven on out of the far side.
                entry["depth"]=6.0f;
                (void)layOne(entry);
                entry["phase"]="skewer";entry["depth"]=t.depth;
                (void)layOne(entry);
                break;
            }
            case Aim::Shell: {
                // The shell's pellets, scattered round the line of sight.
                const Vec3 right=unit(cross(ray.direction,{0.0f,0.0f,1.0f})),up=cross(right,ray.direction);
                std::uniform_real_distribution<float> turn(0.0f,6.2831853f),out(0.0f,1.0f);
                for(int pellet=0;pellet<kPellets;++pellet) {
                    const float angle=turn(scatter),radius=spread*std::sqrt(out(scatter));
                    const float x=radius*std::cos(angle),y=radius*std::sin(angle);
                    json one=entry;
                    one["from"]=Vec3{ray.origin[0]+right[0]*x+up[0]*y,ray.origin[1]+right[1]*x+up[1]*y,ray.origin[2]+right[2]*x+up[2]*y};
                    const auto landed=skin.cast(one["from"].get<Vec3>(),ray.direction);
                    if(!landed)continue;
                    one["spot"]=spotOf(actor,*landed);
                    (void)layOne(one);
                }
                break;
            }
            case Aim::Swing: {
                const Ray end=rayThrough(camera,width,height,to.x,to.y);
                const auto left=skin.cast(end.origin,end.direction);
                const float dragged=std::hypot(to.x-from.x,to.y-from.y);
                if(!left||dragged<kDragPixels){status="Drag across the body: the drag is the swing.";return;}
                // The path from where the swing met him to where it left, across the line of sight.
                Vec3 stretch{left->world[0]-met->world[0],left->world[1]-met->world[1],left->world[2]-met->world[2]};
                const float along=dot(stretch,ray.direction);
                stretch={stretch[0]-ray.direction[0]*along,stretch[1]-ray.direction[1]*along,stretch[2]-ray.direction[2]*along};
                if(dot(stretch,stretch)<0.25f){status="Drag across the body: the drag is the swing.";return;}
                const Vec3 across=unit(stretch);
                entry["stretch"]=stretch;entry["swingSeconds"]=0.15f;
                // The weapon moves along the swing and into him by as much as it bites.
                entry["travel"]=Vec3{across[0]*(1.0f-bite)+ray.direction[0]*bite,across[1]*(1.0f-bite)+ray.direction[1]*bite,across[2]*(1.0f-bite)+ray.direction[2]*bite};
                (void)layOne(entry);
                break;
            }
            }
            if(last.is_object()&&last.value("landed",false)) {
                status=std::string(t.name)+": "+last.value("family",std::string("no wound"))+", "+last.value("spray",std::string(""))+
                    (last.value("exits",false)?", comes out":last.value("stays",false)?", stays in":"")+(last.value("grazes",false)?", grazes":"");
            }
        };
        const auto save=[&] {
            json out{{"actor",scenario.at("actor")},{"size",{1024,1024}},{"views",{"lit","albedo"}},
                {"cameras",json::array({{{"name","view"},{"target",camera.target},{"yaw",camera.yaw},{"pitch",camera.pitch},{"distance",camera.distance}}})}};
            if(scenario.contains("flesh"))out["flesh"]=scenario.at("flesh");
            if(craterCuts)out["craterMeshCuts"]=true;
            json paint=json::array();
            for(auto entry:before){entry["age"]=entry.value("age",0.0f)+elapsed;paint.push_back(entry);}
            for(const auto& d:done){json entry=d.entry;entry["age"]=elapsed-d.at;paint.push_back(entry);}
            out["paint"]=paint;
            const auto path=scenarioPath.parent_path()/(std::string(name)+".json");
            std::ofstream(path)<<out.dump(1)<<'\n';
            status="Saved "+path.string();
        };

        if(!actionsPath.empty()) {
            std::ifstream listed(actionsPath);
            if(!listed)throw std::runtime_error("cannot open "+actionsPath.string());
            const float width=static_cast<float>(size.width),height=static_cast<float>(size.height);
            std::filesystem::create_directories(pictures);
            for(const auto& action:json::parse(listed,nullptr,true,true)) {
                if(action.contains("tool")) {
                    const auto wanted=action.at("tool").get<std::string>();
                    int found=-1;
                    for(int i=0;i<static_cast<int>(std::size(kTools));++i)if(wanted==kTools[i].name)found=i;
                    if(found<0)throw std::runtime_error("no tool named "+wanted);
                    tool=found;damage=kTools[found].damage;
                }
                if(action.contains("set")) {
                    const auto& values=action.at("set");
                    if(values.contains("craterCuts")){craterCuts=values.at("craterCuts").get<bool>();hits::craterCuts(craterCuts);}
                    damage=values.value("damage",damage);bite=values.value("bite",bite);spread=values.value("spread",spread);fromMetres=values.value("firedFrom",fromMetres);
                }
                if(action.contains("turn")){camera.yaw=action.at("turn").at(0).get<float>();camera.pitch=action.at("turn").at(1).get<float>();}
                if(action.contains("distance"))camera.distance=action.at("distance").get<float>();
                if(action.contains("press")) {
                    const auto& at=action.at("press");const auto& to=action.contains("release")?action.at("release"):at;
                    use({at.at(0).get<float>()*width,at.at(1).get<float>()*height},{to.at(0).get<float>()*width,to.at(1).get<float>()*height});
                    std::puts(status.c_str());
                }
                if(action.contains("wait"))step(action.at("wait").get<float>());
                if(action.contains("picture")){renderer.render(camera);renderer.save(View::Lit,pictures/action.at("picture").get<std::string>());}
                if(action.contains("save")){const auto wanted=action.at("save").get<std::string>();strncpy_s(name,wanted.c_str(),_TRUNCATE);save();}
            }
            ImGui_ImplDX11_Shutdown();ImGui_ImplWin32_Shutdown();ImGui::DestroyContext();
            client=nullptr;DestroyWindow(window);
            return 0;
        }
        bool open=true;
        while(open) {
            MSG message{};
            while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
                TranslateMessage(&message);DispatchMessageW(&message);
                if(message.message==WM_QUIT)open=false;
            }
            if(!open)break;
            if(!size.width||!size.height){Sleep(50);continue;}
            if(size.resized) {
                back.Reset();backView.Reset();
                renderer.context()->OMSetRenderTargets(0,nullptr,nullptr);
                check(chain->ResizeBuffers(0,size.width,size.height,DXGI_FORMAT_UNKNOWN,0),"resizing");
                renderer.resize(size.width,size.height);
                size.resized=false;
            }
            if(!backView) {
                check(chain->GetBuffer(0,IID_PPV_ARGS(&back)),"taking its back buffer");
                check(renderer.device()->CreateRenderTargetView(back.Get(),nullptr,&backView),"making its back buffer's view");
            }
            const auto now=std::chrono::steady_clock::now();
            const float passed=std::min(0.1f,std::chrono::duration<float>(now-then).count());
            then=now;
            if(running&&passed>0.0f)step(passed);

            ImGui_ImplDX11_NewFrame();ImGui_ImplWin32_NewFrame();ImGui::NewFrame();
            const ImGuiIO& io=ImGui::GetIO();
            if(!io.WantCaptureMouse) {
                if(ImGui::IsMouseDragging(ImGuiMouseButton_Right,0.0f)) {
                    camera.yaw-=io.MouseDelta.x*0.4f;camera.pitch=std::clamp(camera.pitch+io.MouseDelta.y*0.4f,-85.0f,85.0f);
                }
                if(ImGui::IsMouseDragging(ImGuiMouseButton_Middle,0.0f)) {
                    const float yaw=camera.yaw*3.14159265f/180.0f,scale=camera.distance*0.0015f;
                    camera.target[0]+=std::cos(yaw)*io.MouseDelta.x*scale;camera.target[1]-=std::sin(yaw)*io.MouseDelta.x*scale;
                    camera.target[2]+=io.MouseDelta.y*scale;
                }
                if(io.MouseWheel!=0.0f)camera.distance=std::clamp(camera.distance*std::exp(-io.MouseWheel*0.12f),8.0f,800.0f);
                if(ImGui::IsMouseClicked(ImGuiMouseButton_Left)){pressing=true;pressed=io.MousePos;}
            }
            if(pressing&&ImGui::IsMouseReleased(ImGuiMouseButton_Left)){pressing=false;use(pressed,io.MousePos);}
            if(pressing&&kTools[tool].aim==Aim::Swing)ImGui::GetForegroundDrawList()->AddLine(pressed,io.MousePos,IM_COL32(255,255,255,200),2.0f);

            ImGui::SetNextWindowPos({12.0f*scale,12.0f*scale},ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize({360.0f*scale,0.0f},ImGuiCond_FirstUseEver);
            ImGui::Begin("Gore Maker");
            ImGui::TextUnformatted("Tool");
            if(ImGui::BeginTable("tools",2)) {
                for(int i=0;i<static_cast<int>(std::size(kTools));++i) {
                    ImGui::TableNextColumn();
                    if(ImGui::Selectable(kTools[i].name,tool==i)){tool=i;damage=kTools[i].damage;}
                }
                ImGui::EndTable();
            }
            ImGui::Separator();
            ImGui::SliderFloat("Damage",&damage,5.0f,150.0f,"%.0f");
            if(kTools[tool].energy>0.0f)ImGui::SliderFloat("Fired from (m)",&fromMetres,0.5f,60.0f,"%.1f");
            if(kTools[tool].aim==Aim::Shell)ImGui::SliderFloat("Pellet spread",&spread,0.5f,12.0f,"%.1f");
            if(kTools[tool].aim==Aim::Swing)ImGui::SliderFloat("Bite",&bite,0.05f,0.9f,"%.2f");
            if(ImGui::Checkbox("Craters cut the mesh (developer setting)",&craterCuts))hits::craterCuts(craterCuts);
            ImGui::Separator();
            ImGui::Checkbox("Time runs",&running);
            ImGui::SameLine();ImGui::Text("%.0f s",elapsed);
            if(ImGui::Button("+10 s"))step(10.0f);
            ImGui::SameLine();if(ImGui::Button("+1 min"))step(60.0f);
            ImGui::SameLine();if(ImGui::Button("+5 min"))step(300.0f);
            const char* views[]{"Lit","Albedo","Normal","Gloss","Specular"};
            ImGui::Combo("View",&view,views,static_cast<int>(std::size(views)));
            if(ImGui::Button("Clear the body")){renderer.clearPaint();hits::clear();done.clear();before=json::array();last=nullptr;status="Cleared.";}
            ImGui::Separator();
            ImGui::InputText("Name",name,sizeof(name));
            if(ImGui::Button("Save as a scenario"))save();
            ImGui::Separator();
            ImGui::TextWrapped("%s",status.c_str());
            std::size_t marks{},holes{};
            for(const auto& p:renderer.painted()){marks+=p.marks;holes+=p.holes;}
            const auto asked=hits::asked();
            ImGui::Text("Paint: %zu marks, %zu openings",marks,holes);
            ImGui::TextWrapped("Asked and not drawn: %u decals, %u pool wounds, %u world stains, %u gore models",
                asked.decals,asked.poolWounds,asked.worldStains,asked.goreInsides);
            ImGui::Separator();
            ImGui::TextWrapped("Left: use the tool (drag for a swing). Right drag: turn. Middle drag: move. Wheel: zoom.");
            ImGui::End();

            renderer.render(camera);
            renderer.present(static_cast<View>(view),back.Get());
            ID3D11RenderTargetView* targets[1]{backView.Get()};
            renderer.context()->OMSetRenderTargets(1,targets,nullptr);
            const D3D11_VIEWPORT viewport{0.0f,0.0f,static_cast<float>(size.width),static_cast<float>(size.height),0.0f,1.0f};
            renderer.context()->RSSetViewports(1,&viewport);
            ImGui::Render();
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            check(chain->Present(1,0),"presenting");
        }
        ImGui_ImplDX11_Shutdown();ImGui_ImplWin32_Shutdown();ImGui::DestroyContext();
        client=nullptr;
        return 0;
    }
}
