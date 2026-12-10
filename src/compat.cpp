#include "compat/string_util.hpp"

#include <ctime>

namespace duckdb {
inline namespace httpfs_stable {

bool TryParseHTTPDate(const string &text, timestamp_t &result) {
	static const char *const MONTHS[] = {"jan", "feb", "mar", "apr", "may", "jun",
	                                     "jul", "aug", "sep", "oct", "nov", "dec"};
	char weekday[16] = {};
	char month[16] = {};
	char zone[16] = {};
	int day = 0;
	int year = 0;
	int hour = 0;
	int minute = 0;
	int second = 0;
	if (sscanf(text.c_str(), "%15[A-Za-z], %d %15[A-Za-z] %d %d:%d:%d %15s", weekday, &day, month, &year, &hour,
	           &minute, &second, zone) < 7) {
		return false;
	}
	int month_index = -1;
	auto lower_month = StringUtil::Lower(month);
	for (int i = 0; i < 12; i++) {
		if (lower_month.compare(0, 3, MONTHS[i]) == 0) {
			month_index = i;
			break;
		}
	}
	if (month_index < 0 || day < 1 || day > 31 || hour > 23 || minute > 59 || second > 60) {
		return false;
	}
	struct tm parts = {};
	parts.tm_year = year - 1900;
	parts.tm_mon = month_index;
	parts.tm_mday = day;
	parts.tm_hour = hour;
	parts.tm_min = minute;
	parts.tm_sec = second;
	auto seconds = timegm(&parts);
	if (seconds == static_cast<time_t>(-1)) {
		return false;
	}
	result = timestamp_t(static_cast<int64_t>(seconds) * Interval::MICROS_PER_SEC);
	return true;
}

namespace format_detail {

static string Pad(string text, const string &flags, idx_t width, bool allow_zero_pad) {
	if (text.size() >= width) {
		return text;
	}
	auto pad = width - text.size();
	if (flags.find('-') != string::npos) {
		return text + string(pad, ' ');
	}
	if (allow_zero_pad && flags.find('0') != string::npos) {
		idx_t sign = (!text.empty() && (text[0] == '-' || text[0] == '+')) ? 1 : 0;
		return text.substr(0, sign) + string(pad, '0') + text.substr(sign);
	}
	return string(pad, ' ') + text;
}

string FormatInternal(const string &format, const vector<FormatArg> &args) {
	string result;
	idx_t next_arg = 0;
	for (idx_t i = 0; i < format.size(); i++) {
		if (format[i] != '%') {
			result += format[i];
			continue;
		}
		i++;
		if (i >= format.size()) {
			break;
		}
		if (format[i] == '%') {
			result += '%';
			continue;
		}
		string flags;
		while (i < format.size() && string("-+ #0").find(format[i]) != string::npos) {
			flags += format[i++];
		}
		idx_t width = 0;
		while (i < format.size() && StringUtil::CharacterIsDigit(format[i])) {
			width = width * 10 + static_cast<idx_t>(format[i++] - '0');
		}
		int precision = -1;
		if (i < format.size() && format[i] == '.') {
			i++;
			precision = 0;
			while (i < format.size() && StringUtil::CharacterIsDigit(format[i])) {
				precision = precision * 10 + (format[i++] - '0');
			}
		}
		while (i < format.size() && string("lhzjtqL").find(format[i]) != string::npos) {
			i++;
		}
		if (i >= format.size()) {
			break;
		}
		char conversion = format[i];
		if (next_arg >= args.size()) {
			throw cxx::InternalException("Format string \"" + format + "\" has more conversions than arguments");
		}
		auto &arg = args[next_arg++];
		string text;
		bool numeric = true;
		switch (conversion) {
		case 's':
			numeric = false;
			if (auto s = std::get_if<string>(&arg)) {
				text = *s;
			} else if (auto d = std::get_if<double>(&arg)) {
				text = std::to_string(*d);
			} else if (auto l = std::get_if<long long>(&arg)) {
				text = std::to_string(*l);
			} else {
				text = std::to_string(std::get<unsigned long long>(arg));
			}
			if (precision >= 0 && text.size() > static_cast<idx_t>(precision)) {
				text.resize(static_cast<idx_t>(precision));
			}
			break;
		case 'c':
			numeric = false;
			if (auto l = std::get_if<long long>(&arg)) {
				text = string(1, static_cast<char>(*l));
			} else if (auto u = std::get_if<unsigned long long>(&arg)) {
				text = string(1, static_cast<char>(*u));
			}
			break;
		case 'd':
		case 'i':
		case 'u':
			if (auto l = std::get_if<long long>(&arg)) {
				text = std::to_string(*l);
			} else if (auto u = std::get_if<unsigned long long>(&arg)) {
				text = std::to_string(*u);
			} else if (auto d = std::get_if<double>(&arg)) {
				text = std::to_string(static_cast<long long>(*d));
			} else {
				text = std::get<string>(arg);
				numeric = false;
			}
			if (flags.find('+') != string::npos && !text.empty() && text[0] != '-') {
				text = "+" + text;
			}
			break;
		case 'x':
		case 'X': {
			char buffer[32];
			unsigned long long value = 0;
			if (auto l = std::get_if<long long>(&arg)) {
				value = static_cast<unsigned long long>(*l);
			} else if (auto u = std::get_if<unsigned long long>(&arg)) {
				value = *u;
			}
			snprintf(buffer, sizeof(buffer), conversion == 'x' ? "%llx" : "%llX", value);
			text = buffer;
			break;
		}
		case 'f':
		case 'F':
		case 'e':
		case 'E':
		case 'g':
		case 'G': {
			double value = 0;
			if (auto d = std::get_if<double>(&arg)) {
				value = *d;
			} else if (auto l = std::get_if<long long>(&arg)) {
				value = static_cast<double>(*l);
			} else if (auto u = std::get_if<unsigned long long>(&arg)) {
				value = static_cast<double>(*u);
			}
			string spec = "%";
			if (precision >= 0) {
				spec += "." + std::to_string(precision);
			}
			spec += conversion;
			char buffer[512];
			snprintf(buffer, sizeof(buffer), spec.c_str(), value);
			text = buffer;
			break;
		}
		default:
			throw cxx::InternalException("Unsupported conversion in format string \"" + format + "\"");
		}
		result += Pad(std::move(text), flags, width, numeric);
	}
	return result;
}

} // namespace format_detail
bool TryParseISOTimestamp(const string &text, timestamp_t &result) {
	int year, month, day, hour, minute, second;
	char fraction_text[16] = {0};
	auto parsed = std::sscanf(text.c_str(), "%d-%d-%dT%d:%d:%d", &year, &month, &day, &hour, &minute, &second);
	if (parsed != 6) {
		return false;
	}
	std::tm tm_value = {};
	tm_value.tm_year = year - 1900;
	tm_value.tm_mon = month - 1;
	tm_value.tm_mday = day;
	tm_value.tm_hour = hour;
	tm_value.tm_min = minute;
	tm_value.tm_sec = second;
	auto seconds = static_cast<int64_t>(timegm(&tm_value));
	int64_t micros = 0;
	auto dot = text.find('.');
	if (dot != string::npos) {
		idx_t digits = 0;
		for (idx_t i = dot + 1; i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])) && digits < 6;
		     i++, digits++) {
			micros = micros * 10 + (text[i] - '0');
		}
		for (; digits < 6; digits++) {
			micros *= 10;
		}
	}
	(void)fraction_text;
	result = timestamp_t(seconds * 1000000 + micros);
	return true;
}

bool GlobMatch(const char *text, idx_t text_len, const char *pattern, idx_t pattern_len) {
	idx_t t = 0;
	idx_t p = 0;
	while (p < pattern_len) {
		auto c = pattern[p];
		if (c == '*') {
			while (p < pattern_len && pattern[p] == '*') {
				p++;
			}
			if (p == pattern_len) {
				return true;
			}
			for (idx_t start = t; start <= text_len; start++) {
				if (GlobMatch(text + start, text_len - start, pattern + p, pattern_len - p)) {
					return true;
				}
			}
			return false;
		}
		if (t >= text_len) {
			return false;
		}
		if (c == '?') {
			t++;
			p++;
		} else if (c == '[') {
			idx_t q = p + 1;
			bool negate = q < pattern_len && (pattern[q] == '!' || pattern[q] == '^');
			if (negate) {
				q++;
			}
			bool matched = false;
			bool first = true;
			bool closed = false;
			while (q < pattern_len) {
				if (pattern[q] == ']' && !first) {
					closed = true;
					break;
				}
				first = false;
				auto low = pattern[q];
				auto high = low;
				if (q + 2 < pattern_len && pattern[q + 1] == '-' && pattern[q + 2] != ']') {
					high = pattern[q + 2];
					q += 2;
				}
				if (text[t] >= low && text[t] <= high) {
					matched = true;
				}
				q++;
			}
			if (!closed) {
				// not a character class: match the bracket literally
				if (text[t] != '[') {
					return false;
				}
				t++;
				p++;
				continue;
			}
			if (matched == negate) {
				return false;
			}
			t++;
			p = q + 1;
		} else {
			if (c == '\\' && p + 1 < pattern_len) {
				p++;
				c = pattern[p];
			}
			if (text[t] != c) {
				return false;
			}
			t++;
			p++;
		}
	}
	return t == text_len;
}

string FormatTimestamp(timestamp_t timestamp, const char *format) {
	std::time_t seconds = static_cast<std::time_t>(timestamp.value / 1000000);
	std::tm tm_value = {};
	gmtime_r(&seconds, &tm_value);
	char buffer[128];
	auto size = std::strftime(buffer, sizeof(buffer), format, &tm_value);
	return string(buffer, size);
}

} // namespace httpfs_stable
} // namespace duckdb
