#include "manifest.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

#include "common.h"

namespace tb {
namespace {

std::string EscapeJson(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (unsigned char c : text) {
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            case '\b':
                out += "\\b";
                break;
            case '\f':
                out += "\\f";
                break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

void AppendUtf8(std::string& out, uint32_t code) {
    if (code <= 0x7F) {
        out.push_back(static_cast<char>(code));
    } else if (code <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (code >> 6)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else if (code <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (code >> 12)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (code >> 18)));
        out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }
}

struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    bool boolean = false;
    long double number = 0;
    std::string text;
    std::vector<JsonValue> array;
    std::vector<std::pair<std::string, JsonValue>> object;

    const JsonValue* Find(const std::string& key) const {
        for (const auto& item : object) {
            if (item.first == key) {
                return &item.second;
            }
        }
        return nullptr;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& text) : text_(text) {}

    JsonValue Parse() {
        JsonValue value = ParseValue();
        SkipSpace();
        return value;
    }

private:
    void SkipSpace() {
        while (pos_ < text_.size()) {
            char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    char Peek() {
        if (pos_ >= text_.size()) {
            throw std::runtime_error("JSON 意外结束");
        }
        return text_[pos_];
    }

    void Expect(char expected) {
        if (pos_ >= text_.size() || text_[pos_] != expected) {
            throw std::runtime_error("JSON 语法错误");
        }
        ++pos_;
    }

    JsonValue ParseValue() {
        SkipSpace();
        char c = Peek();
        if (c == '{') {
            return ParseObject();
        }
        if (c == '[') {
            return ParseArray();
        }
        if (c == '"') {
            JsonValue value;
            value.type = JsonValue::Type::String;
            value.text = ParseString();
            return value;
        }
        if (c == 't' || c == 'f') {
            JsonValue value;
            value.type = JsonValue::Type::Bool;
            if (text_.compare(pos_, 4, "true") == 0) {
                value.boolean = true;
                pos_ += 4;
            } else if (text_.compare(pos_, 5, "false") == 0) {
                value.boolean = false;
                pos_ += 5;
            } else {
                throw std::runtime_error("JSON 布尔值错误");
            }
            return value;
        }
        if (c == 'n') {
            if (text_.compare(pos_, 4, "null") == 0) {
                pos_ += 4;
                return JsonValue();
            }
            throw std::runtime_error("JSON null 错误");
        }
        return ParseNumber();
    }

    JsonValue ParseNumber() {
        SkipSpace();
        size_t start = pos_;
        while (pos_ < text_.size()) {
            char c = text_[pos_];
            if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' ||
                c == 'E') {
                ++pos_;
            } else {
                break;
            }
        }
        if (start == pos_) {
            throw std::runtime_error("JSON 数字错误");
        }
        JsonValue value;
        value.type = JsonValue::Type::Number;
        value.number = std::strtold(text_.substr(start, pos_ - start).c_str(), nullptr);
        return value;
    }

    std::string ParseString() {
        Expect('"');
        std::string out;
        while (pos_ < text_.size()) {
            char c = text_[pos_++];
            if (c == '"') {
                return out;
            }
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (pos_ >= text_.size()) {
                break;
            }
            char esc = text_[pos_++];
            switch (esc) {
                case '"':
                    out.push_back('"');
                    break;
                case '\\':
                    out.push_back('\\');
                    break;
                case '/':
                    out.push_back('/');
                    break;
                case 'b':
                    out.push_back('\b');
                    break;
                case 'f':
                    out.push_back('\f');
                    break;
                case 'n':
                    out.push_back('\n');
                    break;
                case 'r':
                    out.push_back('\r');
                    break;
                case 't':
                    out.push_back('\t');
                    break;
                case 'u': {
                    if (pos_ + 4 > text_.size()) {
                        throw std::runtime_error("JSON 转义错误");
                    }
                    uint32_t code = static_cast<uint32_t>(
                        std::strtoul(text_.substr(pos_, 4).c_str(), nullptr, 16));
                    pos_ += 4;
                    if (code >= 0xD800 && code <= 0xDBFF && pos_ + 6 <= text_.size() &&
                        text_[pos_] == '\\' && text_[pos_ + 1] == 'u') {
                        uint32_t low = static_cast<uint32_t>(
                            std::strtoul(text_.substr(pos_ + 2, 4).c_str(), nullptr, 16));
                        if (low >= 0xDC00 && low <= 0xDFFF) {
                            pos_ += 6;
                            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                        }
                    }
                    AppendUtf8(out, code);
                    break;
                }
                default:
                    out.push_back(esc);
                    break;
            }
        }
        throw std::runtime_error("JSON 字符串未结束");
    }

    JsonValue ParseArray() {
        Expect('[');
        JsonValue value;
        value.type = JsonValue::Type::Array;
        SkipSpace();
        if (pos_ < text_.size() && text_[pos_] == ']') {
            ++pos_;
            return value;
        }
        for (;;) {
            value.array.push_back(ParseValue());
            SkipSpace();
            char c = Peek();
            if (c == ',') {
                ++pos_;
                continue;
            }
            Expect(']');
            return value;
        }
    }

    JsonValue ParseObject() {
        Expect('{');
        JsonValue value;
        value.type = JsonValue::Type::Object;
        SkipSpace();
        if (pos_ < text_.size() && text_[pos_] == '}') {
            ++pos_;
            return value;
        }
        for (;;) {
            SkipSpace();
            std::string key = ParseString();
            SkipSpace();
            Expect(':');
            JsonValue item = ParseValue();
            value.object.emplace_back(std::move(key), std::move(item));
            SkipSpace();
            char c = Peek();
            if (c == ',') {
                ++pos_;
                continue;
            }
            Expect('}');
            return value;
        }
    }

    const std::string& text_;
    size_t pos_ = 0;
};

bool ReadWholeFile(const std::wstring& path, std::string& out, std::wstring& error) {
    FILE* file = _wfopen(LongPath(path).c_str(), L"rb");
    if (file == nullptr) {
        error = L"无法打开清单文件";
        return false;
    }
    char buffer[65536];
    size_t got = 0;
    while ((got = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        out.append(buffer, got);
    }
    bool failed = ferror(file) != 0;
    fclose(file);
    if (failed) {
        error = L"读取清单文件失败";
        return false;
    }
    return true;
}

}  // namespace

bool WriteManifest(const std::wstring& path, const Manifest& manifest, std::wstring& error) {
    std::string text;
    text += "{\n";
    text += " \"format\": " + std::to_string(manifest.format) + ",\n";
    text += " \"compress\": \"" + EscapeJson(manifest.compress) + "\",\n";
    text += " \"added_count\": " + std::to_string(manifest.addedCount) + ",\n";
    text += " \"total_bytes\": " + std::to_string(manifest.totalBytes) + ",\n";
    text += " \"files\": {";
    if (!manifest.files.empty()) {
        text += "\n";
        for (size_t i = 0; i < manifest.files.size(); ++i) {
            text += "  \"" + EscapeJson(manifest.files[i].arc) + "\": " +
                    std::to_string(manifest.files[i].size);
            text += (i + 1 < manifest.files.size()) ? ",\n" : "\n";
        }
        text += " ";
    }
    text += "},\n";
    text += " \"sha256\": \"" + EscapeJson(manifest.sha256) + "\",\n";
    text += " \"created\": \"" + EscapeJson(manifest.created) + "\"\n";
    text += "}";

    FILE* file = _wfopen(LongPath(path).c_str(), L"wb");
    if (file == nullptr) {
        error = L"无法创建清单文件";
        return false;
    }
    size_t written = fwrite(text.data(), 1, text.size(), file);
    bool failed = (written != text.size()) || ferror(file) != 0;
    if (fclose(file) != 0) {
        failed = true;
    }
    if (failed) {
        error = L"写入清单文件失败";
        return false;
    }
    return true;
}

bool ReadManifest(const std::wstring& path, Manifest& manifest, std::wstring& error) {
    std::string text;
    if (!ReadWholeFile(path, text, error)) {
        return false;
    }
    JsonValue root;
    try {
        JsonParser parser(text);
        root = parser.Parse();
    } catch (const std::exception& e) {
        error = Utf8ToWide(e.what());
        return false;
    }
    if (root.type != JsonValue::Type::Object) {
        error = L"校验清单格式错误：顶层必须是对象";
        return false;
    }
    manifest = Manifest();
    if (const JsonValue* format = root.Find("format")) {
        if (format->type == JsonValue::Type::Number) {
            manifest.format = static_cast<int>(format->number);
        }
    }
    if (const JsonValue* compress = root.Find("compress")) {
        if (compress->type == JsonValue::Type::String) {
            manifest.compress = compress->text;
        }
    }
    if (const JsonValue* count = root.Find("added_count")) {
        if (count->type == JsonValue::Type::Number) {
            manifest.addedCount = static_cast<uint64_t>(count->number);
        }
    }
    if (const JsonValue* total = root.Find("total_bytes")) {
        if (total->type == JsonValue::Type::Number) {
            manifest.totalBytes = static_cast<uint64_t>(total->number);
        }
    }
    if (const JsonValue* sha = root.Find("sha256")) {
        if (sha->type == JsonValue::Type::String) {
            manifest.sha256 = sha->text;
        }
    }
    if (const JsonValue* created = root.Find("created")) {
        if (created->type == JsonValue::Type::String) {
            manifest.created = created->text;
        }
    }
    const JsonValue* files = root.Find("files");
    if (files == nullptr) {
        error = L"校验清单缺少 files 字段";
        return false;
    }
    if (files->type != JsonValue::Type::Object) {
        error = L"校验清单格式错误：files 必须是对象";
        return false;
    }
    for (const auto& item : files->object) {
        if (item.second.type != JsonValue::Type::Number) {
            error = L"校验清单格式错误：文件大小必须是数字";
            return false;
        }
        manifest.files.push_back({item.first, static_cast<uint64_t>(item.second.number)});
    }
    return true;
}

}  // namespace tb
