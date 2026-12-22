#pragma once
#include <json-json.hpp>
#include <cmath>
#include <algorithm>
#include <array>
#include <vector>
#include <stdexcept>
#include <fstream>
#include <filesystem>

namespace preview {
using Json=nlohmann::json;
using Bytes=std::vector<unsigned char>;
inline Bytes file(const std::filesystem::path &p,size_t limit){
    auto n=std::filesystem::file_size(p);
    if(!n || n>limit || std::filesystem::is_symlink(p))throw std::runtime_error("Invalid asset size or path");
    Bytes data(static_cast<size_t>(n),0);
    if(!std::ifstream(p,std::ios::binary).read(reinterpret_cast<char*>(data.data()),std::streamsize(n)))
        throw std::runtime_error("Cannot read asset");
    return data;
}
inline void require(bool valid){
    if(!valid)throw std::runtime_error("Invalid or unsupported GLB");
}
template<class T> T read(const unsigned char *at){T v;std::memcpy(&v,at,sizeof v);return v;}
struct Point{double x,y,z;};
struct Face{Point a,b,c;uint32_t rgb;};
struct Buffer {
    const unsigned char* data{};
    size_t stride{},count{};unsigned component{};
    const unsigned char* at(size_t i)const{require(i<count);return data+i*stride;}
    unsigned index(size_t i)const{
        auto p=at(i);
        return component==5121?*p:component==5123?read<uint16_t>(p):read<uint32_t>(p);
    }
};
struct Scene {
    Json doc;
    const unsigned char *binary{};
    size_t bytes{};
    std::vector<Face> faces;
    explicit Scene(const Bytes& b){
        auto word=[&](size_t offset){require(offset+4<=b.size());return read<uint32_t>(b.data()+offset);};
        require(word(0)==0x46546c67 && word(4)==2 && word(8)==b.size() && word(16)==0x4e4f534a);
        size_t end=20ull+word(12);
        require(end<=16777216 && end+8<=b.size() && word(end+4)==0x004e4942);
        bytes=word(end);require(end+8+bytes<=b.size());
        binary=b.data()+end+8;
        doc=Json::parse(b.begin()+20,b.begin()+end);
    }
    Buffer accessor(size_t id,bool vertex)const{
        auto &a=doc.at("accessors").at(id);
        auto &v=doc.at("bufferViews").at(a.at("bufferView").get<size_t>());
        auto component=a.at("componentType").get<unsigned>();
        require(!a.contains("sparse") && v.value("buffer",0u)==0);
        require(vertex?(component==5126 && a.at("type")=="VEC3"):
            ((component==5121 || component==5123 || component==5125) && a.at("type")=="SCALAR"));
        size_t width=vertex?12:component==5121?1:component==5123?2:4;
        size_t stride=v.value("byteStride",width),off=v.value("byteOffset",size_t(0));
        size_t start=a.value("byteOffset",size_t(0)),len=v.at("byteLength").get<size_t>(),count=a.at("count").get<size_t>();
        require(off<=bytes && len<=bytes-off && start<=len && width<=len-start && stride>=width &&
            count>0 && count<=6000000 && count-1<=(len-start-width)/stride);
        return {binary+off+start,stride,count,component};
    }
    using Matrix=std::array<double,16>;
    static constexpr Matrix identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    static Matrix transform(const Json& node,Matrix parent){
        Matrix m=identity,r{};
        if(node.contains("matrix"))m=node.at("matrix").get<Matrix>();
        else{
            auto q=node.value("rotation",std::array<double,4>{0,0,0,1});
            auto s=node.value("scale",std::array<double,3>{1,1,1});
            auto t=node.value("translation",std::array<double,3>{});
            auto [x,y,z,w]=q;
            m={1-2*(y*y+z*z),2*(x*y+z*w),2*(x*z-y*w),0,
               2*(x*y-z*w),1-2*(x*x+z*z),2*(y*z+x*w),0,
               2*(x*z+y*w),2*(y*z-x*w),1-2*(x*x+y*y),0,t[0],t[1],t[2],1};
            for(int i=0;i<12;i++)m[i]*=s[i/4];
        }
        for(int j=0;j<4;j++)for(int i=0;i<4;i++)for(int k=0;k<4;k++)r[4*j+i]+=parent[4*k+i]*m[4*j+k];
        return r;
    }
    void mesh(size_t id,const Matrix &m){
        for(auto &prim:doc.at("meshes").at(id).at("primitives")){
            if(prim.value("mode",4)!=4)continue;
            auto vertices=accessor(prim.at("attributes").at("POSITION").get<size_t>(),true);
            Buffer indices;
            if(prim.contains("indices"))indices=accessor(prim.at("indices").get<size_t>(),false);
            auto count=indices.count?indices.count:vertices.count;
            require(count%3==0 && count/3+faces.size()<=1000000);
            auto project=[&](size_t i){
                auto addr=vertices.at(indices.count?indices.index(i):i);
                auto world=[&](int k){
                    double p=m[k+12]+m[k]*read<float>(addr)+m[k+4]*read<float>(addr+4)+m[k+8]*read<float>(addr+8);
                    require(std::abs(p)<1e8);return p;
                };
                double x=world(0),y=world(1),z=world(2),d=.6*x+.8*z;
                return Point{.8*x-.6*z,.3*d-.954*y,.954*d+.3*y};
            };
            uint32_t rgb=0xc5ccda;
            if(prim.contains("material")){
                auto &mat=doc.at("materials").at(prim.at("material").get<size_t>());
                if(mat.contains("pbrMetallicRoughness")){
                    auto color=mat.at("pbrMetallicRoughness").value("baseColorFactor",std::array<double,4>{.65,.72,.82,1});
                    rgb=0;
                    for(int i=0;i<3;i++)rgb=(rgb<<8)|uint32_t(255*std::sqrt(std::clamp(color[i],0.,1.)));
                }
            }
            for(size_t i=0;i<count;i+=3)faces.push_back({project(i),project(i+1),project(i+2),rgb});
        }
    }
    unsigned visited{};
    void node(size_t id,const Matrix &parent,unsigned depth){
        require(++visited<32768 && depth<64);
        auto &n=doc.at("nodes").at(id);
        auto m=transform(n,parent);
        if(n.contains("mesh"))mesh(n.at("mesh").get<size_t>(),m);
        if(n.contains("children"))for(auto &child:n.at("children"))node(child.get<size_t>(),m,depth+1);
    }
    std::vector<uint32_t> render(int size){
        require(size>=16 && size<=1024);
        if(doc.contains("scenes"))for(auto &root:doc.at("scenes").at(doc.value("scene",0u)).at("nodes"))
            node(root.get<size_t>(),identity,0);
        else for(size_t i=0;i<doc.at("meshes").size();i++)mesh(i,identity);
        require(!faces.empty());
        double x0=1e10,x1=-1e10,y0=x0,y1=x1;
        for(auto &f:faces)for(auto p:{f.a,f.b,f.c}){
            x0=std::min(x0,p.x);x1=std::max(x1,p.x);y0=std::min(y0,p.y);y1=std::max(y1,p.y);
        }
        auto extent=std::max(x1-x0,y1-y0);require(extent>1e-9);
        double scale=.91*size/extent;
        auto fit=[&](Point p){return Point{size*.5+scale*(p.x-(x0+x1)*.5),size*.5+scale*(p.y-(y0+y1)*.5),scale*p.z};};
        std::vector<uint32_t> pixels(size*size);
        std::vector<double> depth(size*size,-1e100);
        uint64_t processed=0;
        bool drawn=false;
        for(auto &f:faces){
            auto a=fit(f.a),b=fit(f.b),c=fit(f.c);
            double u=b.x-a.x,v=b.y-a.y,s=c.x-a.x,t=c.y-a.y,z=b.z-a.z,w=c.z-a.z,area=u*t-s*v;
            if(std::abs(area)<1e-6)continue;
            auto nx=v*w-z*t,ny=z*s-u*w;
            auto light=.38+.62*std::abs((-.38*nx-.68*ny+.625*area)/std::hypot(nx,ny,area));
            uint32_t shade=0xff000000;
            for(int k=0;k<24;k+=8)shade|=uint32_t(((f.rgb>>k)&255)*light)<<k;
            int left=int(std::min({a.x,b.x,c.x})),right=int(std::max({a.x,b.x,c.x}));
            int top=int(std::min({a.y,b.y,c.y})),bottom=int(std::max({a.y,b.y,c.y}));
            processed+=uint64_t(right-left+1)*(bottom-top+1);require(processed<300000000);
            for(int j=top;j<=bottom;j++)for(int i=left;i<=right;i++){
                auto p=i+.5-a.x,q=j+.5-a.y;
                auto first=(p*t-q*s)/area,second=(q*u-p*v)/area;
                if(first<0 || second<0 || first+second>1)continue;
                auto d=a.z+first*z+second*w;int index=j*size+i;
                if(d>depth[index]){depth[index]=d;pixels[index]=shade;drawn=true;}
            }
        }
        require(drawn);return pixels;
    }
};
}
