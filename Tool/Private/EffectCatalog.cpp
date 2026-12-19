#include "Cook.h"
#include <Windows.h>
#include <regex>

namespace Cook
{
namespace
{
    void Check(bool ok, const string& label)
    {
        if (!ok)
        {
            throw runtime_error("이펙트 카탈로그 검증 실패 · " + label);
        }
    }

    const Json& Field(const Json& value, const string& key)
    {
        static const Json missing;
        auto pos = value.find(key);
        return pos == value.end() ? missing : *pos;
    }

    const string& Text(const Json& value)
    {
        static const string empty;
        return value.is_string() ? value.get_ref<const string&>() : empty;
    }

    bool Number(const Json& value, double low, double high)
    {
        return value.is_number() && value.get<double>() >= low && value.get<double>() <= high;
    }

    bool Integer(const Json& value)
    {
        constexpr double limit = 9007199254740991.;
        return Number(value, -limit, limit) && value.get<double>() == trunc(value.get<double>());
    }

    uint32_t Read_U32(const string& bytes, size_t offset, bool bigEndian)
    {
        uint32_t value = 0;
        for (size_t i = 0; i < 4; ++i)
        {
            const size_t index = offset + (bigEndian ? i : 3 - i);
            value = (value << 8) | static_cast<unsigned char>(bytes[index]);
        }
        return value;
    }

    void Check_BC7(const fs::path& root, const Json& clip, uint32_t width, uint32_t height)
    {
        const auto& id = Text(clip.at("id"));
        const auto& gpu = clip.at("bc7");
        const string path = "BC7/" + id + ".dds";
        Check((id == "awakening" || id == "neo") && Field(gpu, "atlas") == path &&
            Field(gpu, "format") == "BC7_UNORM" && Field(gpu, "mipLevels") == 1 &&
            Field(gpu, "sourceSha256") == clip.at("sha256"), id + " BC7 원본");

        // DDS의 DX10 헤더와 4×4픽셀 블록 길이를 검사한다. 원본 PNG와 압축본은 각각 별도 해시를 갖는다.
        const auto dds = Read_Bytes(root / path);
        const auto field = [&](size_t offset) { return Read_U32(dds, offset, false); };
        const size_t bytes = ((width + 3) / 4) * ((height + 3) / 4) * 16;
        Check(dds.size() == 148 + bytes && dds.starts_with("DDS ") && dds.compare(84, 4, "DX10") == 0 &&
            field(12) == height && field(16) == width && field(28) == 1 && field(128) == 98 &&
            field(132) == 3 && field(136) == 0 && field(140) == 1 && Field(gpu, "sha256") == Hash(dds),
            id + " BC7 파일");
    }

    void Check_Layer(const Json& layer, size_t frameCount, const string& label)
    {
        static const regex crc("[0-9a-fA-F]{8}");
        const auto& start = Field(layer, "start");
        const auto& end = Field(layer, "end");
        const auto& sourceCount = Field(layer, "sourceFrameCount");
        const auto& source = Field(layer, "sourceFrames");
        Check(Text(Field(layer, "sourceImg")).ends_with(".img") &&
            regex_match(Text(Field(layer, "sourceCRC32")), crc) && Field(layer, "drawOrder") == "behind" &&
            Number(start, 0, 1) && Number(end, 0, 1) && start < end &&
            Integer(sourceCount) && sourceCount > 0 && source.is_array() && source.size() == frameCount, label);

        for (const auto& index : source)
        {
            Check(index.is_null() || (Integer(index) && index >= 0 && index < sourceCount), label);
        }
    }

    void Check_Frames(const Json& clip, uint32_t width, uint32_t height)
    {
        const auto& id = Text(clip.at("id"));
        const auto& frames = Field(clip, "frames");
        const auto& fps = Field(clip, "fps");
        Check(Number(fps, 0, 120) && fps > 0 && frames.is_array() && !frames.empty() && frames.size() <= 512, id + " 재생");
        if (clip.contains("nativeExtent"))
        {
            const auto& extent = clip.at("nativeExtent");
            Check(extent.is_array() && extent.size() == 2 &&
                all_of(extent.begin(), extent.end(), [](const Json& v) { return Integer(v) && v > 0 && v <= 8192; }),
                id + " 원본 도트 경계");
        }
        const auto& layers = Field(clip, "layers");
        Check(layers.is_null() || layers.is_array(), id + " 보조 IMG");
        for (const auto& layer : layers)
        {
            Check_Layer(layer, frames.size(), id + " 보조 IMG");
        }

        const auto& count = Field(clip, "sourceFrameCount");
        double previous = -1;
        for (const auto& frame : frames)
        {
            const auto& source = Field(frame, "sourceFrame");
            Check(Integer(source) && source > previous && count.is_number() && source < count, id + " 원본 프레임");
            previous = source.get<double>();

            const auto& rect = Field(frame, "rect");
            Check(rect.is_array() && rect.size() == 4 && all_of(rect.begin(), rect.end(), Integer), id + " rect");
            const auto [x, y, w, h] = rect.get<array<int64_t, 4>>();
            Check(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= width && y + h <= height, id + " 프레임 경계");
        }
    }

    bool Valid_UIPath(const string& image)
    {
        if (!image.starts_with("UI/") || !image.ends_with(".png"))
        {
            return false;
        }
        const auto name = fs::u8path(image.substr(3, image.size() - 7)).wstring();
        const size_t fileStart = name.find_last_of(L'/') + 1;
        if (name.empty() || name.front() == L'/' || name.back() == L'/' || name.find(L"//") != wstring::npos)
        {
            return false;
        }
        vector<WORD> types(name.size());
        if (!GetStringTypeW(CT_CTYPE1, name.data(), static_cast<int>(name.size()), types.data()))
        {
            return false;
        }
        // 폴더 이름은 문자, 숫자, 밑줄, 하이픈만 허용한다. 확장자 앞의 점은 파일 이름에만 쓸 수 있다.
        for (size_t i = 0; i < name.size(); ++i)
        {
            const wchar_t c = name[i];
            if ((types[i] & (C1_ALPHA | C1_DIGIT)) || c == L'_' || c == L'-' || c == L'/' || (i >= fileStart && c == L'.'))
            {
                continue;
            }
            return false;
        }
        return true;
    }
}

map<string, Json> Read_EffectCatalog(const fs::path& resourceRoot)
{
    auto catalog = Read_Json((resourceRoot / ".." / "Data/effectCatalog.json").lexically_normal());
    Check(Field(catalog, "version") == 1 && Field(catalog, "effects").is_array(), "version/effects");
    static const regex rule("[a-z][a-z0-9_.-]{0,63}");
    map<string, Json> entries;
    for (auto& clip : catalog.at("effects"))
    {
        const string id = Text(Field(clip, "id"));
        Check(regex_match(id, rule) && !entries.contains(id), "id");
        const bool boss = Field(clip, "category") == "boss";
        const auto& name = Text(Field(clip, "name"));
        const auto wide = fs::u8path(name).wstring();
        constexpr auto spaces = L"\t\n\v\f\r \u00A0\u1680\u2000\u2001\u2002\u2003\u2004\u2005"
            L"\u2006\u2007\u2008\u2009\u200A\u2028\u2029\u202F\u205F\u3000\uFEFF";
        Check((boss || Field(clip, "category") == "player") && wide.find_first_not_of(spaces) != wstring::npos, id);
        if (clip.contains("owner"))
        {
            const auto& owner = clip.at("owner");
            Check(boss ? owner == "boss/warden" : owner == "character/breaker" ||
                owner == "character/diver" || owner == "character/keeper", id + " 이펙트 소유자");
        }

        const string atlas = id == "neo" ? "Trial/NeoBreaker.png" : "Effect/Atlas/" + id + ".png";
        Check(Field(clip, "atlas") == atlas, id + " atlas");
        Check(Field(clip, "blend") == "alpha" || Field(clip, "blend") == "additive", id + " 합성");

        // PNG의 IHDR 너비와 높이는 빅 엔디안이다. 프레임 사각형의 경계도 이 원본 크기를 사용한다.
        const auto bytes = Read_Bytes(resourceRoot / atlas);
        Check(bytes.size() >= 33 && bytes.starts_with("\x89PNG\r\n\x1a\n") && bytes.compare(12, 4, "IHDR") == 0 &&
            Field(clip, "sha256") == Hash(bytes), id + " PNG");
        const auto width = Read_U32(bytes, 16, true);
        const auto height = Read_U32(bytes, 20, true);
        Check(width > 0 && width <= 8192 && height > 0 && height <= 8192, id + " 크기");

        const auto& bc7 = Field(clip, "bc7");
        if (!bc7.is_null() && bc7 != false && bc7 != 0 && bc7 != "")
        {
            Check_BC7(resourceRoot, clip, width, height);
        }
        Check_Frames(clip, width, height);
        entries.emplace(id, std::move(clip));
    }
    return entries;
}

void Validate_Bindings(const Json& data, const fs::path& resourceRoot)
{
    const auto effects = Read_EffectCatalog(resourceRoot);
    const auto hasCategory = [&](const string& id, const string& category)
    {
        const auto pos = effects.find(id);
        return pos != effects.end() && pos->second.at("category") == category;
    };

    for (const string id : {"q", "pulse", "focus", "surge", "awakening", "neo"})
    {
        Check(hasCategory(id, "player"), id + " 플레이어 자산");
    }
    for (const auto& skill : data.at("extraSkills"))
    {
        const auto& id = Text(skill.at("id"));
        Check(hasCategory(id, "player"), id + " 플레이어 자산");
    }

    const auto skillBinding = [&](const Json& skill)
    {
        const auto& name = Text(Field(skill, "name"));
        if (skill.contains("effectId"))
        {
            const auto& id = Text(skill.at("effectId"));
            Check(hasCategory(id, "player"), name + " 플레이어 효과 " + id);
        }
        if (skill.contains("iconId"))
        {
            const auto& id = Text(skill.at("iconId"));
            Check(fs::is_regular_file(resourceRoot / "Skill" / fs::u8path(id + ".png")), name + " 아이콘 " + id);
        }
    };
    for (const auto& job : data.at("classes"))
    {
        for (const auto& skill : job.at("skills"))
        {
            skillBinding(skill);
        }
        for (const auto& skill : Field(job, "additionalSkills"))
        {
            skillBinding(skill);
        }
    }
    for (const auto& skill : data.at("extraSkills"))
    {
        skillBinding(skill);
    }
    skillBinding(data.at("neoAwakening"));
    for (const auto& node : data.at("tree"))
    {
        skillBinding(node.at("skill"));
    }
    for (const auto* key : {"patterns", "venusPatterns"})
    {
        for (const auto& pattern : Field(data, key))
        {
            for (const auto* kind : {"telegraphEffect", "impactEffect"})
            {
                const auto& id = Text(pattern.at(kind));
                Check(hasCategory(id, "boss"), Text(pattern.at("id")) + " 보스 효과 " + id);
            }
        }
    }
    for (const auto& [key, widget] : data.at("ui").items())
    {
        const auto& image = Field(widget, "image");
        if (!image.is_null())
        {
            const auto& file = Text(image);
            Check(Valid_UIPath(file) && fs::is_regular_file(resourceRoot / fs::u8path(file)), key + " UI 이미지");
        }
    }
}
}
