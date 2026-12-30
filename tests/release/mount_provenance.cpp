// SPDX-License-Identifier: GPL-3.0-or-later
// Offline probe of the production extracted-tree loader. Return counts only.
#include "../../runtime/files/extracted.h"
#include <algorithm>
#include <array>
#include <cstdio>

namespace {
namespace tree = content::extracted;
namespace fs = std::filesystem;
struct Sample {
    const char* name;
    bool update;
    bool seen = false;
};

// Compare a mounted head and tail to the expected physical file. A default
// overlay could still return matching bytes from the wrong layer, so the
// caller checks the origin and relative path of every file independently.
bool compare(const fs::path& path, uint64_t size) {
    if (!size) return false;
    std::array<char,64> actual{}, expected{};
    const auto bytes = uint32_t(std::min<uint64_t>(actual.size(),size));
    std::ifstream source(path,std::ios::binary);
    for (uint64_t at : {uint64_t(0),size-bytes}) {
        if (!source.seekg(std::streamoff(at)).read(expected.data(),bytes) ||
            !tree::read(path,size,at,actual.data(),bytes) || expected!=actual) return false;
    }
    return true;
}

bool audit(const fs::path& parent, const fs::path& base, const fs::path& update) {
    constexpr uint64_t US = 0x0005000010144f00ull;
    if (!parent.is_absolute() || base.parent_path()!=parent || update.parent_path()!=parent ||
        !tree::plain(parent,true) || !tree::plain(base,true) || !tree::plain(update,true) ||
        tree::title_id(base)!=US || tree::title_id(update,true)!=0x0005000e10144f00ull) return false;
    std::vector<content::Node> nodes;
    tree::Paths files;
    uint64_t title = 0;
    std::string problem;
    if (!tree::mount(parent,false,nullptr,title,nodes,files,problem) ||
        title!=US || nodes.empty() || nodes.size()!=files.size()) return false;
    std::array<Sample,7> samples{{
        {"content/dt00",false}, {"content/dt01",false}, {"content/ls",false},
        {"code/app.xml",true}, {"code/cross_f.rpx",true},
        {"content/patch/resource",true}, {"content/patch/patchlist",true}
    }};
    std::vector<std::string> paths(nodes.size());
    size_t layers[2]{};
    for (size_t i=0; i<nodes.size(); ++i) {
        const auto& node = nodes[i];
        const auto& path = paths[i];
        if (i && path.empty()) return false;
        if (node.dir) {
            if (!files[i].empty() || uint64_t(node.first)+node.count>nodes.size()) return false;
            for (size_t j=node.first; j<size_t(node.first)+node.count; ++j) {
                if (j<=i || !paths[j].empty()) return false;
                const auto name = tree::key(nodes[j].name);
                if (!i && (name!="code" && name!="content" && name!="meta")) return false;
                paths[j] = i ? path+"/"+name : name;
                // The supported add-on consists of these files. They must
                // remain outside the ordinary game namespace in any layer.
                if (name=="dummy_content.txt") return false;
            }
            continue;
        }
        const auto& file = files[i];
        const auto rel = file.lexically_relative(parent);
        if (rel.empty() || rel.is_absolute()) return false;
        auto it = rel.begin();
        const bool upper = *it==update.filename();
        if (!upper && *it!=base.filename()) return false;
        ++layers[upper];
        std::string logical;
        for (++it; it!=rel.end(); ++it) {
            if (*it=="." || *it=="..") return false;
            if (!logical.empty()) logical+='/';
            logical+=tree::key(tree::filename(*it));
        }
        if (logical!=path) return false;
        for (auto& sample : samples) if (path==sample.name) {
            if (sample.seen || upper!=sample.update || !compare(file,node.size)) return false;
            sample.seen = true;
        }
    }
    for (auto& sample : samples) if (!sample.seen) return false;
    std::printf("%zu %zu %zu\n",layers[0],layers[1],samples.size());
    return true;
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        return argc==4 && audit(argv[1],argv[2],argv[3]) ? 0 : 1;
    } catch (...) {
        return 1; // never print private paths or data
    }
}
