//
//  Phonetics.h — 离线英语音标（CMUdict → 美式 IPA，`data/phonetics/en-us-ipa.tsv` 以 RCDATA 内嵌）。
//  数据是按单词排序的 "word\tipa[\tipa2]" 行，直接在资源内存上二分查找：零加载、零拷贝、线程安全。
//
#pragma once
#include <optional>
#include <string>
#include <string_view>

namespace phonetics {

/// 查英语单词音标，返回 "/ˈæpəl/" 或 "/rɛd/, /rid/"；查不到返回 nullopt。
std::optional<std::wstring> Lookup(std::wstring_view word);

/// 纯函数版本（测试用）：在给定的有序数据上查找，返回原始 IPA 字段（UTF-8，Tab 分隔）。
std::optional<std::string> LookupIn(std::string_view data, std::string_view key);

} // namespace phonetics
