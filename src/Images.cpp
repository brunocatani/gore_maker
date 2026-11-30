#include "Images.h"
#include <DirectXTex.h>
#include <algorithm>
#include <cstdlib>

namespace gore {
    namespace {
        bool load(const std::filesystem::path& path,DirectX::ScratchImage& out) {
            DirectX::ScratchImage raw;
            if(FAILED(DirectX::LoadFromWICFile(path.c_str(),DirectX::WIC_FLAGS_IGNORE_SRGB,nullptr,raw)))return false;
            if(raw.GetMetadata().format==DXGI_FORMAT_R8G8B8A8_UNORM){out=std::move(raw);return true;}
            return SUCCEEDED(DirectX::Convert(*raw.GetImage(0,0,0),DXGI_FORMAT_R8G8B8A8_UNORM,DirectX::TEX_FILTER_DEFAULT,DirectX::TEX_THRESHOLD_DEFAULT,out));
        }
    }
    Difference compare(const std::filesystem::path& image,const std::filesystem::path& reference,std::uint32_t tolerance,const std::filesystem::path& marked) {
        Difference result;
        DirectX::ScratchImage a,b;
        if(!load(image,a)||!load(reference,b))return result;
        const auto* ia=a.GetImage(0,0,0);const auto* ib=b.GetImage(0,0,0);
        if(ia->width!=ib->width||ia->height!=ib->height)return result;
        result.comparable=true;result.pixels=static_cast<std::uint64_t>(ia->width)*ia->height;
        DirectX::ScratchImage out;
        if(FAILED(out.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM,ia->width,ia->height,1,1)))return result;
        const auto* io=out.GetImage(0,0,0);
        for(std::size_t y=0;y<ia->height;++y) {
            const std::uint8_t* pa=ia->pixels+y*ia->rowPitch;const std::uint8_t* pb=ib->pixels+y*ib->rowPitch;
            std::uint8_t* po=io->pixels+y*io->rowPitch;
            for(std::size_t x=0;x<ia->width;++x,pa+=4,pb+=4,po+=4) {
                std::uint32_t apart{};
                for(int c=0;c<3;++c)apart=std::max(apart,static_cast<std::uint32_t>(std::abs(static_cast<int>(pa[c])-static_cast<int>(pb[c]))));
                result.worst=std::max(result.worst,apart);
                if(apart>tolerance) {
                    ++result.differing;
                    po[0]=255;po[1]=0;po[2]=255;po[3]=255;
                }else {po[0]=pa[0]/3;po[1]=pa[1]/3;po[2]=pa[2]/3;po[3]=255;}
            }
        }
        if(result.differing)DirectX::SaveToWICFile(*io,DirectX::WIC_FLAGS_NONE,DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG),marked.c_str());
        return result;
    }
}
