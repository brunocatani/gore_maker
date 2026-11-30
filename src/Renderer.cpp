#include "Renderer.h"
// CommonLib's point header, which SCISSORS' paint header names, specialises
// both formatters and includes neither.
#include <cstddef>
#include <format>
#include <spdlog/spdlog.h>
// SCISSORS' own paint pass: its shaders, states, buffers and the draws of one
// painted shape. Included in this one file, as its header asks.
#include <SurfacePaintDraw.h>
#include <DirectXTex.h>
#include <wrl/client.h>
#include <cmath>
#include <stdexcept>

namespace paint=scissors::surface_paint;
using Microsoft::WRL::ComPtr;

namespace gore {
    namespace {
        // The lab's own shading of a body into the G-buffer. Its vertex shader
        // places a vertex exactly as SCISSORS' paint vertex shader does (the
        // same bone rows, eye origin and view-projection rows), so the paint
        // redraw meets the depth this pass wrote.
        constexpr char kBaseShader[]=R"(
cbuffer Camera : register(b12) { float4 camera[77]; };
cbuffer Bones : register(b10) { float4 shape; float4 uvTransform; float4 bones[768]; };
cbuffer Lab : register(b0) { float4 viewRight; float4 viewUp; float4 viewForward; float4 surface; };
Texture2D baseColour : register(t0);
SamplerState baseSampler : register(s0);
struct In { float4 position : POSITION; float4 normal : NORMAL; float4 weights : BLENDWEIGHT; float4 indices : BLENDINDICES; float2 texcoord : TEXCOORD; };
struct Out { float4 position : SV_POSITION; float3 normal : NORMAL; float2 texcoord : TEXCOORD0; };
Out vertex(In v) {
    Out o;
    int4 row = (int4)(v.indices * 765.01);
    float weight[4] = { v.weights.x, v.weights.y, v.weights.z, 1.0 - saturate(v.weights.x + v.weights.y + v.weights.z) };
    float3 origin = camera[59].xyz;
    float4 r0 = 0, r1 = 0, r2 = 0;
    [unroll] for (int i = 0; i < 4; ++i) {
        r0 += weight[i] * (bones[row[i]]     - float4(0, 0, 0, origin.x));
        r1 += weight[i] * (bones[row[i] + 1] - float4(0, 0, 0, origin.y));
        r2 += weight[i] * (bones[row[i] + 2] - float4(0, 0, 0, origin.z));
    }
    float4 p = float4(v.position.xyz, 1.0);
    float4 world = float4(dot(p, r0), dot(p, r1), dot(p, r2), 1.0);
    o.position = float4(dot(camera[12], world), dot(camera[13], world), dot(camera[14], world), dot(camera[15], world));
    float3 n = v.normal.xyz * 2.0 - 1.0;
    float3 outward = normalize(float3(dot(n, r0.xyz), dot(n, r1.xyz), dot(n, r2.xyz)));
    o.normal = float3(dot(outward, viewRight.xyz), dot(outward, viewUp.xyz), dot(outward, viewForward.xyz));
    o.texcoord = v.texcoord;
    return o;
}
struct GBuffer { float4 albedo : SV_Target0; float2 normal : SV_Target1; float4 material : SV_Target2; float4 specular : SV_Target3; };
GBuffer pixel(Out i) {
    GBuffer g;
    // View space, z into the scene: the normal target holds the half facing the eye.
    float3 n = normalize(i.normal);
    n.z = min(n.z, -0.001);
    n = normalize(n);
    g.albedo = float4(baseColour.Sample(baseSampler, i.texcoord).rgb, 0.0);
    g.normal = n.xy / sqrt(8.0 - 8.0 * n.z) + 0.5;
    // The channels SCISSORS' paint raises: gloss in material.z, specular strength in specular.y.
    g.material = float4(0.0, 0.0, surface.x, 0.0);
    g.specular = float4(0.0, surface.y, 0.0, 0.0);
    return g;
}
)";
        // The light: one sun fixed to the eye and an ambient term over what
        // the G-buffer holds. mode picks a single G-buffer channel instead.
        constexpr char kResolveShader[]=R"(
cbuffer Resolve : register(b0) { float4 projection; float4 sun; float4 sunColour; float4 ambient; float4 mode; float4 size; };
Texture2D albedoTarget : register(t0);
Texture2D<float2> normalTarget : register(t1);
Texture2D materialTarget : register(t2);
Texture2D specularTarget : register(t3);
Texture2D<float> depthTarget : register(t4);
float4 vertex(uint id : SV_VertexID) : SV_POSITION {
    float2 p = float2((id << 1) & 2, id & 2);
    return float4(p * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
float4 pixel(float4 position : SV_POSITION) : SV_Target {
    int3 at = int3(position.xy, 0);
    float d = depthTarget.Load(at);
    if (d >= 1.0) return float4(0.18, 0.18, 0.19, 1.0);
    float3 albedo = albedoTarget.Load(at).rgb;
    float2 e = normalTarget.Load(at) - 0.5;
    float ee = dot(e, e);
    float3 n = float3(e * 4.0 * sqrt(saturate(1.0 - 4.0 * ee)), 8.0 * ee - 1.0);
    float gloss = materialTarget.Load(at).z;
    float strength = specularTarget.Load(at).y;
    if (mode.x == 1.0) return float4(albedo, 1.0);
    if (mode.x == 2.0) return float4(n * 0.5 + 0.5, 1.0);
    if (mode.x == 3.0) return float4(gloss, gloss, gloss, 1.0);
    if (mode.x == 4.0) return float4(strength, strength, strength, 1.0);
    // The eye's own point on this pixel: depth = a + b / z.
    float z = projection.w / (d - projection.z);
    float2 ndc = float2(position.x / size.x * 2.0 - 1.0, 1.0 - position.y / size.y * 2.0);
    float3 toEye = -normalize(float3(ndc.x * z / projection.x, ndc.y * z / projection.y, z));
    float3 l = normalize(sun.xyz);
    float nl = saturate(dot(n, l));
    // Gloss is sqrt(0.02 * power), as SCISSORS' paint writes it.
    float power = max(gloss * gloss / 0.02, 1.0);
    float highlight = pow(saturate(dot(n, normalize(l + toEye))), power) * strength * nl;
    return float4(albedo * (ambient.rgb + sunColour.rgb * nl) + sunColour.rgb * highlight, 1.0);
}
)";
        constexpr float kNear=2.0f,kFar=4000.0f;
        // The paint clock's present. Paint laid `age` seconds ago was made at kNow - age.
        constexpr float kNow=100000.0f;

        void check(HRESULT result,const char* what) {
            if(FAILED(result))throw std::runtime_error(std::string(what)+" failed (HRESULT "+std::to_string(static_cast<unsigned long>(result))+")");
        }
        ComPtr<ID3DBlob> compile(const char* source,std::size_t length,const char* entry,const char* target) {
            ComPtr<ID3DBlob> code,errors;
            if(FAILED(D3DCompile(source,length,entry,nullptr,nullptr,entry,target,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors)))
                throw std::runtime_error(std::string("the lab's shader ")+entry+" did not compile: "+(errors?static_cast<const char*>(errors->GetBufferPointer()):"no message"));
            return code;
        }
        using Vec=std::array<float,3>;
        Vec cross(const Vec& a,const Vec& b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
        Vec unit(const Vec& v){const float l=std::sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);return l>1e-6f?Vec{v[0]/l,v[1]/l,v[2]/l}:Vec{0.0f,0.0f,1.0f};}
    }

    struct Renderer::Impl {
        std::uint32_t width{},height{};
        ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;
        struct Target {ComPtr<ID3D11Texture2D> texture;ComPtr<ID3D11RenderTargetView> rtv;ComPtr<ID3D11ShaderResourceView> srv;};
        Target albedo,normal,material,specular,lit;
        ComPtr<ID3D11Texture2D> depthTexture;ComPtr<ID3D11DepthStencilView> depth,depthReadOnly;ComPtr<ID3D11ShaderResourceView> depthView;
        ComPtr<ID3DBlob> baseVsCode;
        ComPtr<ID3D11VertexShader> baseVs,screenVs;ComPtr<ID3D11PixelShader> basePs,resolvePs;
        ComPtr<ID3D11Buffer> cameraBuffer,stereoBuffer,bonesBuffer,labBuffer,resolveBuffer;
        ComPtr<ID3D11SamplerState> sampler;ComPtr<ID3D11RasterizerState> raster;ComPtr<ID3D11DepthStencilState> depthWrite,depthOff;
        ComPtr<ID3D11ShaderResourceView> white,meat,collar;
        struct Drawn {
            const Shape* shape{};ComPtr<ID3D11Buffer> vertices,indices;ComPtr<ID3D11ShaderResourceView> baseColour;ComPtr<ID3D11InputLayout> layout;
            std::vector<Rows> palette;
        };
        std::vector<Drawn> shapes;
        // The paint each shape holds, as SCISSORS' draws read it: slot i is shape i.
        std::unique_ptr<std::array<paint::SlotData,paint::kMaxShapes>> slots{std::make_unique<std::array<paint::SlotData,paint::kMaxShapes>>()};
        std::uint64_t paintVersion{};
        float projection[4]{};

        Target target(DXGI_FORMAT format) const {
            Target t;
            D3D11_TEXTURE2D_DESC desc{};desc.Width=width;desc.Height=height;desc.MipLevels=1;desc.ArraySize=1;desc.Format=format;desc.SampleDesc.Count=1;
            desc.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
            check(device->CreateTexture2D(&desc,nullptr,&t.texture),"creating a render target");
            check(device->CreateRenderTargetView(t.texture.Get(),nullptr,&t.rtv),"creating a render target view");
            check(device->CreateShaderResourceView(t.texture.Get(),nullptr,&t.srv),"creating a render target's shader view");
            return t;
        }
        ComPtr<ID3D11Buffer> constants(std::size_t bytes) const {
            D3D11_BUFFER_DESC desc{};desc.ByteWidth=static_cast<UINT>((bytes+15)/16*16);desc.Usage=D3D11_USAGE_DYNAMIC;
            desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;desc.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
            ComPtr<ID3D11Buffer> buffer;
            check(device->CreateBuffer(&desc,nullptr,&buffer),"creating a constant buffer");
            return buffer;
        }
        void write(ID3D11Buffer* buffer,const void* data,std::size_t bytes) const {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            check(context->Map(buffer,0,D3D11_MAP_WRITE_DISCARD,0,&mapped),"writing a constant buffer");
            std::memcpy(mapped.pData,data,bytes);context->Unmap(buffer,0);
        }
        void resolve(View view) {
            auto* c=context.Get();
            struct {float projection[4],sun[4],sunColour[4],ambient[4],mode[4],size[4];} constants{};
            std::memcpy(constants.projection,projection,sizeof(projection));
            // Toward the light, in view space (x right, y up, z into the scene): over the eye's left shoulder.
            const Vec sun=unit({-0.45f,0.55f,-0.70f});
            constants.sun[0]=sun[0];constants.sun[1]=sun[1];constants.sun[2]=sun[2];
            constants.sunColour[0]=constants.sunColour[1]=constants.sunColour[2]=1.0f;
            constants.ambient[0]=constants.ambient[1]=constants.ambient[2]=0.22f;
            constants.mode[0]=static_cast<float>(view);
            constants.size[0]=static_cast<float>(width);constants.size[1]=static_cast<float>(height);
            write(resolveBuffer.Get(),&constants,sizeof(constants));
            ID3D11RenderTargetView* out[1]{lit.rtv.Get()};
            c->OMSetRenderTargets(1,out,nullptr);
            c->OMSetBlendState(nullptr,nullptr,0xFFFFFFFF);c->OMSetDepthStencilState(depthOff.Get(),0);c->RSSetState(raster.Get());
            c->IASetInputLayout(nullptr);c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            c->VSSetShader(screenVs.Get(),nullptr,0);c->PSSetShader(resolvePs.Get(),nullptr,0);
            ID3D11Buffer* buffers[1]{resolveBuffer.Get()};
            c->PSSetConstantBuffers(0,1,buffers);
            ID3D11ShaderResourceView* views[5]{albedo.srv.Get(),normal.srv.Get(),material.srv.Get(),specular.srv.Get(),depthView.Get()};
            c->PSSetShaderResources(0,5,views);
            c->Draw(3,0);
            ID3D11ShaderResourceView* none[5]{};
            c->PSSetShaderResources(0,5,none);
        }
    };

    Renderer::Renderer(std::uint32_t width,std::uint32_t height,bool software):_impl(std::make_unique<Impl>()) {
        auto& m=*_impl;
        m.width=width;m.height=height;
        // WIC, for PNG in and out.
        check(CoInitializeEx(nullptr,COINIT_MULTITHREADED),"starting COM");
        const D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
        check(D3D11CreateDevice(nullptr,software?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&level,1,D3D11_SDK_VERSION,&m.device,nullptr,&m.context),
            "creating the D3D11 device");
        // The game's G-buffer formats (FO4VR render targets 99, 100, 102, 103 and depth 12).
        m.albedo=m.target(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);m.normal=m.target(DXGI_FORMAT_R16G16_UNORM);
        m.material=m.target(DXGI_FORMAT_R8G8B8A8_UNORM);m.specular=m.target(DXGI_FORMAT_R8G8B8A8_UNORM);
        m.lit=m.target(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
        D3D11_TEXTURE2D_DESC depth{};depth.Width=width;depth.Height=height;depth.MipLevels=1;depth.ArraySize=1;depth.Format=DXGI_FORMAT_R24G8_TYPELESS;
        depth.SampleDesc.Count=1;depth.BindFlags=D3D11_BIND_DEPTH_STENCIL|D3D11_BIND_SHADER_RESOURCE;
        check(m.device->CreateTexture2D(&depth,nullptr,&m.depthTexture),"creating the scene depth");
        D3D11_DEPTH_STENCIL_VIEW_DESC dsv{};dsv.Format=DXGI_FORMAT_D24_UNORM_S8_UINT;dsv.ViewDimension=D3D11_DSV_DIMENSION_TEXTURE2D;
        check(m.device->CreateDepthStencilView(m.depthTexture.Get(),&dsv,&m.depth),"creating the depth view");
        dsv.Flags=D3D11_DSV_READ_ONLY_DEPTH|D3D11_DSV_READ_ONLY_STENCIL;
        check(m.device->CreateDepthStencilView(m.depthTexture.Get(),&dsv,&m.depthReadOnly),"creating the read-only depth view");
        D3D11_SHADER_RESOURCE_VIEW_DESC srv{};srv.Format=DXGI_FORMAT_R24_UNORM_X8_TYPELESS;srv.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;srv.Texture2D.MipLevels=1;
        check(m.device->CreateShaderResourceView(m.depthTexture.Get(),&srv,&m.depthView),"creating the depth's shader view");

        m.baseVsCode=compile(kBaseShader,sizeof(kBaseShader)-1,"vertex","vs_5_0");
        const auto basePs=compile(kBaseShader,sizeof(kBaseShader)-1,"pixel","ps_5_0");
        const auto screenVs=compile(kResolveShader,sizeof(kResolveShader)-1,"vertex","vs_5_0");
        const auto resolvePs=compile(kResolveShader,sizeof(kResolveShader)-1,"pixel","ps_5_0");
        check(m.device->CreateVertexShader(m.baseVsCode->GetBufferPointer(),m.baseVsCode->GetBufferSize(),nullptr,&m.baseVs),"creating the base vertex shader");
        check(m.device->CreatePixelShader(basePs->GetBufferPointer(),basePs->GetBufferSize(),nullptr,&m.basePs),"creating the base pixel shader");
        check(m.device->CreateVertexShader(screenVs->GetBufferPointer(),screenVs->GetBufferSize(),nullptr,&m.screenVs),"creating the screen vertex shader");
        check(m.device->CreatePixelShader(resolvePs->GetBufferPointer(),resolvePs->GetBufferSize(),nullptr,&m.resolvePs),"creating the light's pixel shader");
        m.cameraBuffer=m.constants(77*16);m.stereoBuffer=m.constants(16);m.bonesBuffer=m.constants((2+paint::kMaxBones*3)*16);
        m.labBuffer=m.constants(4*16);m.resolveBuffer=m.constants(6*16);
        D3D11_SAMPLER_DESC sampler{};sampler.Filter=D3D11_FILTER_ANISOTROPIC;sampler.MaxAnisotropy=8;
        sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;sampler.MaxLOD=D3D11_FLOAT32_MAX;
        check(m.device->CreateSamplerState(&sampler,&m.sampler),"creating the sampler");
        D3D11_RASTERIZER_DESC raster{};raster.FillMode=D3D11_FILL_SOLID;raster.CullMode=D3D11_CULL_NONE;raster.DepthClipEnable=TRUE;
        check(m.device->CreateRasterizerState(&raster,&m.raster),"creating the raster state");
        D3D11_DEPTH_STENCIL_DESC state{};state.DepthEnable=TRUE;state.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL;state.DepthFunc=D3D11_COMPARISON_LESS_EQUAL;
        check(m.device->CreateDepthStencilState(&state,&m.depthWrite),"creating the depth state");
        state.DepthEnable=FALSE;state.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;
        check(m.device->CreateDepthStencilState(&state,&m.depthOff),"creating the depth-off state");
        // A shape without a base colour texture is drawn in a plain skin tone.
        {
            const std::uint8_t tone[4]{186,140,120,255};
            D3D11_TEXTURE2D_DESC desc{};desc.Width=desc.Height=1;desc.MipLevels=1;desc.ArraySize=1;desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;desc.SampleDesc.Count=1;
            desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA data{tone,4,4};
            ComPtr<ID3D11Texture2D> texture;
            check(m.device->CreateTexture2D(&desc,&data,&texture),"creating the plain texture");
            check(m.device->CreateShaderResourceView(texture.Get(),nullptr,&m.white),"creating the plain texture's view");
        }
        // SCISSORS' paint pass: its shaders, then its states and buffers.
        if(!paint::compileShaders()||!paint::create(m.device.Get()))throw std::runtime_error("SCISSORS' paint shaders or resources could not be made");
    }
    Renderer::~Renderer()=default;

    void Renderer::load(const Actor& actor) {
        auto& m=*_impl;
        m.shapes.clear();
        if(actor.shapes.size()>paint::kMaxShapes)throw std::runtime_error("an actor of more than 64 shapes");
        for(const auto& shape:actor.shapes) {
            Impl::Drawn drawn;drawn.shape=&shape;drawn.palette=shape.palette();
            D3D11_BUFFER_DESC desc{};desc.ByteWidth=static_cast<UINT>(shape.vertices.size());desc.Usage=D3D11_USAGE_IMMUTABLE;desc.BindFlags=D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA data{shape.vertices.data(),0,0};
            check(m.device->CreateBuffer(&desc,&data,&drawn.vertices),"creating a vertex buffer");
            desc.ByteWidth=static_cast<UINT>(shape.indices.size()*2);desc.BindFlags=D3D11_BIND_INDEX_BUFFER;
            data.pSysMem=shape.indices.data();
            check(m.device->CreateBuffer(&desc,&data,&drawn.indices),"creating an index buffer");
            // The layout SCISSORS' paint uses for a skinned shape (layoutFor), for the base shader's inputs.
            const auto d=shape.desc;
            const UINT normal=(d&paint::kHasNormal)?static_cast<UINT>((d>>16)&0xF)*4:0u,texcoord=(d&paint::kHasUv)?static_cast<UINT>((d>>8)&0xF)*4:0u;
            const UINT skin=static_cast<UINT>((d>>28)&0xF)*4;
            const D3D11_INPUT_ELEMENT_DESC elements[5]{
                {"POSITION",0,(d&paint::kFullPrecision)?DXGI_FORMAT_R32G32B32A32_FLOAT:DXGI_FORMAT_R16G16B16A16_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
                {"NORMAL",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,normal,D3D11_INPUT_PER_VERTEX_DATA,0},
                {"BLENDWEIGHT",0,DXGI_FORMAT_R16G16B16A16_FLOAT,0,skin,D3D11_INPUT_PER_VERTEX_DATA,0},
                {"BLENDINDICES",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,skin+8,D3D11_INPUT_PER_VERTEX_DATA,0},
                {"TEXCOORD",0,DXGI_FORMAT_R16G16_FLOAT,0,texcoord,D3D11_INPUT_PER_VERTEX_DATA,0}};
            check(m.device->CreateInputLayout(elements,5,m.baseVsCode->GetBufferPointer(),m.baseVsCode->GetBufferSize(),&drawn.layout),"creating a shape's input layout");
            if(!shape.baseColour.empty()) {
                DirectX::ScratchImage image,chain;
                check(DirectX::LoadFromWICMemory(shape.baseColour.data(),shape.baseColour.size(),DirectX::WIC_FLAGS_FORCE_SRGB,nullptr,image),"decoding a base colour texture");
                const bool mipped=SUCCEEDED(DirectX::GenerateMipMaps(image.GetImages(),image.GetImageCount(),image.GetMetadata(),DirectX::TEX_FILTER_DEFAULT,0,chain));
                const auto& used=mipped?chain:image;
                check(DirectX::CreateShaderResourceViewEx(m.device.Get(),used.GetImages(),used.GetImageCount(),used.GetMetadata(),D3D11_USAGE_DEFAULT,
                    D3D11_BIND_SHADER_RESOURCE,0,0,DirectX::CREATETEX_FORCE_SRGB,&drawn.baseColour),"creating a base colour texture");
            }
            m.shapes.push_back(std::move(drawn));
        }
    }

    void Renderer::flesh(const std::filesystem::path& meat,const std::filesystem::path& collar) {
        auto& m=*_impl;
        const auto load=[&](const std::filesystem::path& path,ComPtr<ID3D11ShaderResourceView>& view) {
            DirectX::ScratchImage image;
            if(FAILED(DirectX::LoadFromDDSFile(path.c_str(),DirectX::DDS_FLAGS_NONE,nullptr,image)))throw std::runtime_error("cannot read the flesh texture "+path.string());
            check(DirectX::CreateShaderResourceViewEx(m.device.Get(),image.GetImages(),image.GetImageCount(),image.GetMetadata(),D3D11_USAGE_DEFAULT,
                D3D11_BIND_SHADER_RESOURCE,0,0,DirectX::CREATETEX_FORCE_SRGB,&view),"creating a flesh texture");
        };
        load(meat,m.meat);load(collar,m.collar);
        // checked, usable, and sRGB views: nothing for the shaders to linearise.
        paint::flesh={m.meat.Get(),m.collar.Get(),true,true,false};
    }

    void Renderer::paint(const Paint& laid) {
        auto& m=*_impl;
        auto& slots=*m.slots;
        for(auto& slot:slots){slot.marks.clear();slot.holes.clear();slot.open.clear();}
        for(const auto& k:laid.marks) {
            if(k.shape>=m.shapes.size())throw std::runtime_error("a mark names a shape the actor does not have");
            auto& marks=slots[k.shape].marks;
            if(marks.size()>=paint::kMaxMarks)throw std::runtime_error("more marks on one shape than it keeps (1024)");
            marks.push_back({k.from[0],k.from[1],k.from[2],k.radius,k.to[0],k.to[1],k.to[2],std::clamp(k.strength,0.0f,1.0f),kNow-k.age,static_cast<float>(k.kind)});
        }
        for(const auto& h:laid.holes) {
            if(h.shape>=m.shapes.size())throw std::runtime_error("a hole names a shape the actor does not have");
            auto& holes=slots[h.shape].holes;
            if(holes.size()>=paint::kMaxHoles)throw std::runtime_error("more holes on one shape than it keeps (256)");
            const Vec axis=unit(h.into);
            // Across the axis: the given direction with its share along the axis taken out.
            const float along=h.across[0]*axis[0]+h.across[1]*axis[1]+h.across[2]*axis[2];
            Vec major=unit({h.across[0]-axis[0]*along,h.across[1]-axis[1]*along,h.across[2]-axis[2]*along});
            if(std::fabs(major[0]*axis[0]+major[1]*axis[1]+major[2]*axis[2])>0.5f)major=unit(cross(axis,std::fabs(axis[2])<0.9f?Vec{0.0f,0.0f,1.0f}:Vec{1.0f,0.0f,0.0f}));
            const auto profile=static_cast<paint::HoleProfile>(h.profile);
            holes.push_back({h.centre[0],h.centre[1],h.centre[2],h.radiusAcross,axis[0],axis[1],axis[2],h.depth,major[0],major[1],major[2],h.radiusSide,
                kNow-h.age,h.ragged,paint::bandOf(profile,h.radiusAcross,h.radiusSide),profile});
        }
        ++m.paintVersion;
        for(auto& slot:slots)slot.version=slot.grid=m.paintVersion;
    }

    void Renderer::render(const Camera& camera) {
        auto& m=*_impl;
        auto* c=m.context.Get();
        const float degrees=3.14159265f/180.0f;
        const float yaw=camera.yaw*degrees,pitch=camera.pitch*degrees;
        const Vec eye{camera.target[0]+camera.distance*std::sin(yaw)*std::cos(pitch),camera.target[1]+camera.distance*std::cos(yaw)*std::cos(pitch),
            camera.target[2]+camera.distance*std::sin(pitch)};
        // View space: x right, y up, z into the scene.
        const Vec forward=unit({camera.target[0]-eye[0],camera.target[1]-eye[1],camera.target[2]-eye[2]});
        const Vec right=unit(cross(forward,{0.0f,0.0f,1.0f}));
        const Vec up=cross(right,forward);
        const float sy=1.0f/std::tan(camera.fov*degrees*0.5f),sx=sy*static_cast<float>(m.height)/static_cast<float>(m.width);
        const float a=kFar/(kFar-kNear),b=-kNear*kFar/(kFar-kNear);
        m.projection[0]=sx;m.projection[1]=sy;m.projection[2]=a;m.projection[3]=b;
        // The engine's camera buffer as SCISSORS' vertex shaders read it: each
        // eye's view-projection rows for a point relative to that eye (12-15,
        // 16-19) and the eyes' origins (59, 60). One eye here, written twice.
        std::array<float,77*4> rows{};
        for(const int first:{12,16}) {
            const float values[16]{sx*right[0],sx*right[1],sx*right[2],0.0f,sy*up[0],sy*up[1],sy*up[2],0.0f,
                a*forward[0],a*forward[1],a*forward[2],b,forward[0],forward[1],forward[2],0.0f};
            std::memcpy(&rows[static_cast<std::size_t>(first)*4],values,sizeof(values));
        }
        for(const int origin:{59,60})std::memcpy(&rows[static_cast<std::size_t>(origin)*4],eye.data(),12);
        m.write(m.cameraBuffer.Get(),rows.data(),sizeof(rows));
        // stereo.x zero: one eye over the whole target.
        const float mono[4]{};
        m.write(m.stereoBuffer.Get(),mono,sizeof(mono));
        const float lab[16]{right[0],right[1],right[2],0.0f,up[0],up[1],up[2],0.0f,forward[0],forward[1],forward[2],0.0f,
            // Bare skin: a soft, weak highlight (gloss sqrt(0.02 * power), power about 12).
            0.49f,0.06f,0.0f,0.0f};
        m.write(m.labBuffer.Get(),lab,sizeof(lab));

        const float black[4]{},flat[4]{0.5f,0.5f,0.0f,0.0f};
        c->ClearRenderTargetView(m.albedo.rtv.Get(),black);c->ClearRenderTargetView(m.normal.rtv.Get(),flat);
        c->ClearRenderTargetView(m.material.rtv.Get(),black);c->ClearRenderTargetView(m.specular.rtv.Get(),black);
        c->ClearDepthStencilView(m.depth.Get(),D3D11_CLEAR_DEPTH|D3D11_CLEAR_STENCIL,1.0f,0);
        const D3D11_VIEWPORT viewport{0.0f,0.0f,static_cast<float>(m.width),static_cast<float>(m.height),0.0f,1.0f};
        c->RSSetViewports(1,&viewport);

        // 1. The bodies into the G-buffer.
        ID3D11RenderTargetView* gbuffer[4]{m.albedo.rtv.Get(),m.normal.rtv.Get(),m.material.rtv.Get(),m.specular.rtv.Get()};
        c->OMSetRenderTargets(4,gbuffer,m.depth.Get());
        c->OMSetBlendState(nullptr,nullptr,0xFFFFFFFF);c->OMSetDepthStencilState(m.depthWrite.Get(),0);c->RSSetState(m.raster.Get());
        c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        c->VSSetShader(m.baseVs.Get(),nullptr,0);c->PSSetShader(m.basePs.Get(),nullptr,0);
        ID3D11Buffer* cameraBuffers[1]{m.cameraBuffer.Get()};ID3D11Buffer* stereoBuffers[1]{m.stereoBuffer.Get()};
        ID3D11Buffer* boneBuffers[1]{m.bonesBuffer.Get()};ID3D11Buffer* labBuffers[1]{m.labBuffer.Get()};
        c->VSSetConstantBuffers(12,1,cameraBuffers);c->VSSetConstantBuffers(8,1,stereoBuffers);
        c->VSSetConstantBuffers(10,1,boneBuffers);c->VSSetConstantBuffers(0,1,labBuffers);c->PSSetConstantBuffers(0,1,labBuffers);
        ID3D11SamplerState* samplers[1]{m.sampler.Get()};
        c->PSSetSamplers(0,1,samplers);
        std::vector<float> bones;
        for(const auto& drawn:m.shapes) {
            bones.assign(8+drawn.palette.size()*12,0.0f);
            bones[6]=bones[7]=1.0f;
            std::memcpy(bones.data()+8,drawn.palette.data(),drawn.palette.size()*sizeof(Rows));
            m.write(m.bonesBuffer.Get(),bones.data(),bones.size()*sizeof(float));
            ID3D11Buffer* vertices[1]{drawn.vertices.Get()};const UINT stride=drawn.shape->stride,offset=0;
            c->IASetInputLayout(drawn.layout.Get());c->IASetVertexBuffers(0,1,vertices,&stride,&offset);
            c->IASetIndexBuffer(drawn.indices.Get(),DXGI_FORMAT_R16_UINT,0);
            ID3D11ShaderResourceView* views[1]{drawn.baseColour?drawn.baseColour.Get():m.white.Get()};
            c->PSSetShaderResources(0,1,views);
            c->DrawIndexed(static_cast<UINT>(drawn.shape->indices.size()),0,0);
        }

        // 2. SCISSORS' paint over them, as its pass draws the bodies in game:
        // albedo, material and specular with the scene's read-only depth,
        // whose view the marks and holes read.
        paint::pass=paint::Pass{};
        paint::pass.targets[0]=m.albedo.rtv.Get();paint::pass.targets[1]=m.material.rtv.Get();paint::pass.targets[2]=m.specular.rtv.Get();
        paint::pass.readOnly=m.depthReadOnly.Get();paint::pass.sceneDepth=m.depthView.Get();
        paint::bindBodies(c,paint::pass.targets,m.depthReadOnly.Get());
        for(std::size_t i=0;i<m.shapes.size();++i) {
            const auto& drawn=m.shapes[i];const auto& slot=(*m.slots)[i];
            if(slot.marks.empty()&&slot.holes.empty())continue;
            paint::DrawShape d{};
            d.indexCount=static_cast<std::uint32_t>(drawn.shape->indices.size());d.slot=static_cast<std::uint32_t>(i);
            d.count=static_cast<std::uint32_t>(slot.marks.size());d.holeCount=static_cast<std::uint32_t>(slot.holes.size());
            d.version=slot.version;d.grid=slot.grid;d.surface=static_cast<paint::SurfaceClass>(drawn.shape->surface);
            paint::ShapeStreams s{};
            s.desc=drawn.shape->desc;s.vertices=drawn.vertices.Get();s.indices=drawn.indices.Get();
            s.palette=drawn.palette.data();s.bones=static_cast<std::uint32_t>(drawn.palette.size());
            if(!paint::drawShape(c,m.device.Get(),d,s,*m.slots,1,kNow))throw std::runtime_error("SCISSORS' paint draw refused shape "+drawn.shape->name);
        }
        ID3D11ShaderResourceView* none[8]{};
        c->PSSetShaderResources(0,8,none);

        // 3. The light.
        m.resolve(View::Lit);
    }

    void Renderer::save(View view,const std::filesystem::path& png) {
        auto& m=*_impl;
        m.resolve(view);
        DirectX::ScratchImage image;
        check(DirectX::CaptureTexture(m.device.Get(),m.context.Get(),m.lit.texture.Get(),image),"reading the image back");
        check(DirectX::SaveToWICFile(*image.GetImage(0,0,0),DirectX::WIC_FLAGS_NONE,DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG),png.c_str()),"writing the PNG");
    }
}
