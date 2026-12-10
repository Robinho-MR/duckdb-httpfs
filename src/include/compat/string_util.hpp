#pragma once

#include "compat/common.hpp"

#include <cctype>
#include <variant>

namespace duckdb {
inline namespace httpfs_stable {

//! printf-style formatting that, like the engine's, does not care about the length modifiers of a conversion
namespace format_detail {

using FormatArg = std::variant<long long, unsigned long long, double, string>;

inline FormatArg MakeArg(const string &value) {
	return value;
}
inline FormatArg MakeArg(const string_view &value) {
	return string(value);
}
inline FormatArg MakeArg(const char *value) {
	return string(value ? value : "(null)");
}
inline FormatArg MakeArg(char *value) {
	return string(value ? value : "(null)");
}
inline FormatArg MakeArg(bool value) {
	return static_cast<long long>(value);
}
template <class T, typename std::enable_if<std::is_floating_point<T>::value, int>::type = 0>
FormatArg MakeArg(T value) {
	return static_cast<double>(value);
}
template <class T,
          typename std::enable_if<
              std::is_integral<T>::value && std::is_signed<T>::value && !std::is_same<T, bool>::value, int>::type = 0>
FormatArg MakeArg(T value) {
	return static_cast<long long>(value);
}
template <class T,
          typename std::enable_if<
              std::is_integral<T>::value && std::is_unsigned<T>::value && !std::is_same<T, bool>::value, int>::type = 0>
FormatArg MakeArg(T value) {
	return static_cast<unsigned long long>(value);
}
template <class T, typename std::enable_if<std::is_enum<T>::value, int>::type = 0>
FormatArg MakeArg(T value) {
	return static_cast<long long>(value);
}

string FormatInternal(const string &format, const vector<FormatArg> &args);

} // namespace format_detail

struct StringUtil {
	template <typename... ARGS>
	static string Format(const string &format, ARGS... params) {
		vector<format_detail::FormatArg> args;
		args.reserve(sizeof...(params));
		(void)std::initializer_list<int> {0, (args.push_back(format_detail::MakeArg(params)), 0)...};
		return format_detail::FormatInternal(format, args);
	}

	static bool CharacterIsSpace(char c) {
		return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r';
	}
	static bool CharacterIsDigit(char c) {
		return c >= '0' && c <= '9';
	}
	static bool CharacterIsHex(char c) {
		return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
	}
	static bool CharacterIsAlpha(char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
	}
	static bool CharacterIsAlphaNumeric(char c) {
		return CharacterIsAlpha(c) || CharacterIsDigit(c);
	}
	static uint8_t GetHexValue(char c) {
		if (c >= '0' && c <= '9') {
			return static_cast<uint8_t>(c - '0');
		}
		if (c >= 'a' && c <= 'f') {
			return static_cast<uint8_t>(c - 'a' + 10);
		}
		return static_cast<uint8_t>(c - 'A' + 10);
	}

	static char CharacterToLower(char c) {
		return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
	}
	static string Lower(const string &str) {
		string copy(str);
		for (auto &c : copy) {
			c = CharacterToLower(c);
		}
		return copy;
	}
	static string Upper(const string &str) {
		string copy(str);
		for (auto &c : copy) {
			c = (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
		}
		return copy;
	}

	static bool StartsWith(const string &str, const string &prefix) {
		return str.size() >= prefix.size() && str.compare(0, prefix.size(), prefix) == 0;
	}
	static bool EndsWith(const string &str, const string &suffix) {
		return str.size() >= suffix.size() && str.compare(str.size() - suffix.size(), suffix.size(), suffix) == 0;
	}
	static bool Contains(const string &haystack, const string &needle) {
		return haystack.find(needle) != string::npos;
	}
	static bool CIEquals(string_view l1, string_view l2) {
		if (l1.size() != l2.size()) {
			return false;
		}
		for (idx_t i = 0; i < l1.size(); i++) {
			if (CharacterToLower(l1[i]) != CharacterToLower(l2[i])) {
				return false;
			}
		}
		return true;
	}
	static bool CILessThan(const string &s1, const string &s2) {
		const auto n = MinValue(s1.size(), s2.size());
		for (idx_t i = 0; i < n; i++) {
			auto a = static_cast<unsigned char>(CharacterToLower(s1[i]));
			auto b = static_cast<unsigned char>(CharacterToLower(s2[i]));
			if (a != b) {
				return a < b;
			}
		}
		return s1.size() < s2.size();
	}
	static bool CIStartsWith(const string &str, const string &prefix) {
		return str.size() >= prefix.size() && CIEquals(string_view(str).substr(0, prefix.size()), prefix);
	}

	//! Removes the characters of `chars` from the end
	static void RTrim(string &str, const string &chars) {
		while (!str.empty() && chars.find(str.back()) != string::npos) {
			str.pop_back();
		}
	}
	static void RTrim(string &str) {
		str.erase(std::find_if(str.rbegin(), str.rend(), [](unsigned char ch) { return !CharacterIsSpace(ch); }).base(),
		          str.end());
	}
	static void LTrim(string &str) {
		auto it = std::find_if(str.begin(), str.end(), [](unsigned char ch) { return !CharacterIsSpace(ch); });
		str.erase(str.begin(), it);
	}
	static void Trim(string &str) {
		LTrim(str);
		RTrim(str);
	}

	static vector<string> Split(const string &str, char delimiter) {
		std::stringstream ss(str);
		vector<string> lines;
		string temp;
		while (std::getline(ss, temp, delimiter)) {
			lines.push_back(temp);
		}
		return lines;
	}
	static vector<string> Split(const string &input, const string &split) {
		vector<string> splits;
		idx_t last = 0;
		idx_t input_len = input.size();
		idx_t split_len = split.size();
		while (last <= input_len) {
			idx_t next = input.find(split, last);
			if (next == string::npos) {
				next = input_len;
			}
			string substr = input.substr(last, next - last);
			if (!substr.empty()) {
				splits.push_back(substr);
			}
			last = next + split_len;
		}
		if (splits.empty()) {
			splits.push_back(input);
		}
		return splits;
	}
	static vector<string> Split(const string &input, const char *split) {
		return Split(input, string(split));
	}

	static string Join(const vector<string> &input, const string &separator) {
		string result;
		for (idx_t i = 0; i < input.size(); i++) {
			if (i > 0) {
				result += separator;
			}
			result += input[i];
		}
		return result;
	}
	static string Join(const set<string> &input, const string &separator) {
		string result;
		bool first = true;
		for (auto &entry : input) {
			if (!first) {
				result += separator;
			}
			first = false;
			result += entry;
		}
		return result;
	}

	static string Replace(string source, const string &from, const string &to) {
		if (from.empty()) {
			throw cxx::InternalException("Invalid argument to StringUtil::Replace - empty FROM");
		}
		if (source.empty() || from == to) {
			return source;
		}
		idx_t start_pos = 0;
		while ((start_pos = source.find(from, start_pos)) != string::npos) {
			source.replace(start_pos, from.length(), to);
			start_pos += to.length();
		}
		return source;
	}

	static string BytesToHumanReadableString(idx_t bytes, idx_t multiplier = 1024) {
		idx_t array[6] = {};
		const char *unit[2][6] = {{"bytes", "KiB", "MiB", "GiB", "TiB", "PiB"},
		                          {"bytes", "kB", "MB", "GB", "TB", "PB"}};
		const int sel = (multiplier == 1000);
		array[0] = bytes;
		for (idx_t i = 1; i < 6; i++) {
			array[i] = array[i - 1] / multiplier;
			array[i - 1] %= multiplier;
		}
		for (idx_t i = 5; i >= 1; i--) {
			if (array[i]) {
				idx_t fractional_part = (array[i - 1] * 10) / multiplier;
				return to_string(array[i]) + "." + to_string(fractional_part) + " " + unit[sel][i];
			}
		}
		return to_string(array[0]) + (bytes == 1 ? " byte" : " bytes");
	}

	static string URLEncode(const string &input, bool encode_slash = true) {
		static const char *HEX_DIGIT = "0123456789ABCDEF";
		string result;
		for (char ch : input) {
			if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' ||
			    ch == '-' || ch == '~' || ch == '.') {
				result += ch;
			} else if (ch == '/' && !encode_slash) {
				result += ch;
			} else {
				result += '%';
				result += HEX_DIGIT[static_cast<unsigned char>(ch) >> 4];
				result += HEX_DIGIT[static_cast<unsigned char>(ch) & 15];
			}
		}
		return result;
	}
	static string URLDecode(const string &input, bool plus_to_space = false) {
		string result;
		for (idx_t i = 0; i < input.size(); i++) {
			char ch = input[i];
			if (plus_to_space && ch == '+') {
				result += ' ';
			} else if (ch == '%' && i + 2 < input.size() && CharacterIsHex(input[i + 1]) &&
			           CharacterIsHex(input[i + 2])) {
				result += static_cast<char>((GetHexValue(input[i + 1]) << 4) + GetHexValue(input[i + 2]));
				i += 2;
			} else {
				result += ch;
			}
		}
		return result;
	}
};

struct CaseInsensitiveStringCompare {
	bool operator()(const string &s1, const string &s2) const {
		return StringUtil::CILessThan(s1, s2);
	}
};

struct CaseInsensitiveStringHashFunction {
	size_t operator()(const string &str) const {
		return std::hash<string>()(StringUtil::Lower(str));
	}
};

struct CaseInsensitiveStringEquality {
	bool operator()(const string &a, const string &b) const {
		return StringUtil::CIEquals(a, b);
	}
};

template <typename T>
using case_insensitive_map_t =
    unordered_map<string, T, CaseInsensitiveStringHashFunction, CaseInsensitiveStringEquality>;
using case_insensitive_set_t = unordered_set<string, CaseInsensitiveStringHashFunction, CaseInsensitiveStringEquality>;
template <typename T>
using case_insensitive_tree_t = map<string, T, CaseInsensitiveStringCompare>;

} // namespace httpfs_stable
} // namespace duckdb
