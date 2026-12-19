#include "Cook.h"

#include <Windows.h>
#include <bcrypt.h>
#include <charconv>
#include <limits>
#include <system_error>

namespace Cook
{
    void Require(bool ok, const string& message)
    {
        if (!ok)
        {
            throw runtime_error(message);
        }
    }

    string Utf8(const fs::path& path)
    {
        const auto value = path.generic_u8string();
        return string(value.begin(), value.end());
    }

    string Read_Bytes(const fs::path& path)
    {
        ifstream input(path, ios::binary | ios::ate);
        const auto size = input.tellg();
        Require(input && size >= 0, "파일 열기 실패 · " + Utf8(path));
        string bytes(static_cast<size_t>(size), '\0');
        input.seekg(0);
        Require(bool(input.read(bytes.data(), size)), "파일 읽기 실패 · " + Utf8(path));
        return bytes;
    }

    // 백업이나 후보 파일에 다른 작업의 데이터를 덮어쓰지 않는다.
    void Write_Bytes(const fs::path& path, const string& bytes)
    {
        HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        Require(file != INVALID_HANDLE_VALUE, "새 파일 생성 실패 · " + Utf8(path));
        DWORD written = 0;
        const bool ok = bytes.size() <= MAXDWORD &&
            WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
            written == bytes.size() && FlushFileBuffers(file);
        CloseHandle(file);
        if (!ok)
        {
            DeleteFileW(path.c_str());
            throw runtime_error("새 파일 기록 실패 · " + Utf8(path));
        }
    }

    Json Read_Json(const fs::path& path)
    {
        try
        {
            return Json::parse(Read_Bytes(path));
        }
        catch (const Json::exception& error)
        {
            throw runtime_error(Utf8(path) + " · " + error.what());
        }
    }

    // 같은 수치라도 1.0, 1 또는 지수 표기가 달라지면 문서의 SHA-256이 바뀐다.
    // 기존 저작 문서와 같은 최단 십진수 및 지수 전환 경계를 사용한다.
    static string Decimal(double value)
    {
        Require(isfinite(value), "유한한 수만 기록할 수 있습니다.");
        if (value == 0.)
        {
            return "0";
        }
        char buf[64];
        auto result = to_chars(begin(buf), end(buf), abs(value), chars_format::scientific);
        Require(result.ec == errc{}, "숫자 변환 실패");
        string digits(buf, result.ptr);
        size_t pos = digits.find('e');
        const int power = stoi(digits.substr(pos + 1));
        digits.resize(pos);
        const string sign = value < 0 ? "-" : "";
        if (power < -6 || power >= 21)
        {
            return sign + digits + (power >= 0 ? "e+" : "e") + to_string(power);
        }
        erase(digits, '.');
        if (power < 0)
        {
            return sign + "0." + string(-1 - power, '0') + digits;
        }
        const size_t boundary = static_cast<size_t>(power) + 1;
        if (digits.size() > boundary)
        {
            digits.insert(boundary, ".");
        }
        else
        {
            digits.resize(boundary, '0');
        }
        return sign + digits;
    }

    static void Append_Json(string& bytes, const Json& value, size_t depth)
    {
        if (value.is_number_float())
        {
            bytes += Decimal(value.get<double>());
            return;
        }
        if (!value.is_structured() || value.empty())
        {
            bytes += value.dump();
            return;
        }
        const bool object = value.is_object();
        bytes += object ? '{' : '[';
        for (auto it = value.begin(); it != value.end(); ++it)
        {
            if (it != value.begin())
            {
                bytes += ',';
            }
            bytes += '\n';
            bytes.append(depth + 2, ' ');
            if (object)
            {
                bytes += Json(it.key()).dump();
                bytes += ": ";
            }
            Append_Json(bytes, it.value(), depth + 2);
        }
        bytes += '\n';
        bytes.append(depth, ' ');
        bytes += object ? '}' : ']';
    }

    string Encode(const Json& document)
    {
        string bytes;
        Append_Json(bytes, document, 0);
        bytes += '\n';
        return bytes;
    }

    string Hash(const string& bytes)
    {
        unsigned char digest[32]{};
        Require(bytes.size() <= MAXDWORD &&
            BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
                reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())),
                static_cast<ULONG>(bytes.size()), digest, sizeof(digest)) >= 0, "SHA-256 실패");
        constexpr char Hex[] = "0123456789abcdef";
        string out;
        out.reserve(64);
        for (auto octet : digest)
        {
            out += Hex[octet >> 4];
            out += Hex[octet & 15];
        }
        return out;
    }

    string Disk_Hash(const fs::path& path)
    {
        return fs::exists(path) ? Hash(Read_Bytes(path)) : "missing";
    }

    string Unique_Id()
    {
        GUID id{};
        Require(SUCCEEDED(CoCreateGuid(&id)), "작업 ID 생성 실패");
        wchar_t text[39]{};
        Require(StringFromGUID2(id, text, 39) == 39, "작업 ID 변환 실패");
        return Utf8(fs::path(wstring(text + 1, text + 37)));
    }

    void Atomic(const fs::path& path, const string& bytes, const string& expected)
    {
        fs::path temp = path;
        temp += "." + Unique_Id() + ".tmp";
        Write_Bytes(temp, bytes);
        try
        {
            Require(expected.empty() || Disk_Hash(path) == expected,
                "열어 둔 동안 디스크 파일이 변경되었습니다. 재실행 후 병합하세요.");
            Require(MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0,
                "파일 교체 실패 · " + Utf8(path));
        }
        catch (...)
        {
            DeleteFileW(temp.c_str());
            throw;
        }
    }
}
