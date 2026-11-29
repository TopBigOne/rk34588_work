#pragma once

#include <cctype>
#include <charconv>
#include <random>
#include <string>
#include <string_view>

inline std::string trimSpaces(std::string_view text) {
    size_t beginIndex = 0;
    size_t endIndex = text.size();
    while (beginIndex < endIndex && std::isspace(static_cast<unsigned char>(text[beginIndex])) != 0) {
        ++beginIndex;
    }
    while (endIndex > beginIndex && std::isspace(static_cast<unsigned char>(text[endIndex - 1])) != 0) {
        --endIndex;
    }
    return std::string(text.substr(beginIndex, endIndex - beginIndex));
}

inline std::string toLowerAscii(std::string_view text) {
    std::string lowerText(text);
    for (char &character : lowerText) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return lowerText;
}

inline bool equalsIgnoreCase(std::string_view left, std::string_view right) {
    if (left.size() != right.size()) {
        return false;
    }
    for (size_t i = 0; i < left.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(left[i])) != std::tolower(static_cast<unsigned char>(right[i]))) {
            return false;
        }
    }
    return true;
}

inline bool startsWith(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
}

// 整段（去掉首尾空白后）都是数字才算成功。
// 不用 atoi / strtol：工具链头文件是 glibc 2.38，C++20 下会链到板子上没有的 __isoc23_strtol（N4 踩过）
template <typename IntType> bool parseIntText(std::string_view text, IntType &value) {
    const std::string trimmedText = trimSpaces(text);
    if (trimmedText.empty()) {
        return false;
    }
    const char *const textEnd = trimmedText.data() + trimmedText.size();
    const auto [parseEnd, errorCode] = std::from_chars(trimmedText.data(), textEnd, value);
    return errorCode == std::errc() && parseEnd == textEnd;
}

inline std::string makeRandomHexText(int charCount) {
    static const char kHexDigits[] = "0123456789abcdef";
    thread_local std::mt19937 generator{std::random_device{}()};
    std::uniform_int_distribution<int> digitDistribution(0, 15);
    std::string hexText;
    for (int i = 0; i < charCount; ++i) {
        hexText.push_back(kHexDigits[digitDistribution(generator)]);
    }
    return hexText;
}
