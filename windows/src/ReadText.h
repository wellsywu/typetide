//
//  ReadText.h — 划词阅读的文本处理（纯函数，与 macOS ReadText.swift 规则一致，contracts 守护）：
//  输入清洗、译文分段兜底、单词判定、模型首行音标解析。
//
#pragma once
#include <string>
#include <string_view>

namespace readtext {

/// 输入清洗：合并句中硬换行（PDF/网页复制）、去行尾断词连字符、折叠多余空行。
/// 空行（段落）、列表项、缩进代码行、以句末标点结尾的行保留换行；含 ``` 的文本只统一换行符。
std::wstring Normalize(std::wstring_view text);

/// 分段兜底：无换行的超长段（CJK ≥ 150 字 / 其他 ≥ 450 字符）在句末标点处切成约 2–3 句一段。
/// streaming = true 时末尾未完成的句子不参与切分、也不做结尾小段合并，已显示内容不跳动。
std::wstring Paragraphize(std::wstring_view text, bool streaming);

/// 是否单个单词：去空白后 1–40 字符，只含字母与词内 ' ’ -，不含 CJK/假名/韩文/泰文与数字。
bool IsSingleWord(std::wstring_view text);

/// 模型按要求在首行输出 /IPA/（或 [IPA]）时拆出音标。
struct PhoneticSplit {
    std::wstring phonetic;  // 含分隔符，如 /ˈæpəl/；无则为空
    std::wstring body;      // 去掉音标后的正文
    bool pending = false;   // 流式中首行还不完整：先不显示，等更多内容
};
PhoneticSplit SplitPhoneticLine(std::wstring_view raw, bool finished);

} // namespace readtext
