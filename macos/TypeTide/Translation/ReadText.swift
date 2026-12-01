//
//  ReadText.swift
//  TypeTide
//
//  划词阅读的文本处理（纯函数，与 Windows ReadText.cpp 规则一致，contracts 守护）：
//  输入清洗、译文分段兜底、单词判定、模型首行音标解析。
//  按 Unicode 标量处理（BMP 内与 Windows 的 UTF-16 计数一致）。
//

import Foundation

enum ReadText {
    struct PhoneticSplit: Equatable {
        /// 含分隔符，如 /ˈæpəl/；无则为空
        var phonetic = ""
        /// 去掉音标后的正文
        var body = ""
        /// 流式中首行还不完整：先不显示，等更多内容
        var pending = false
    }

    private typealias S = [Unicode.Scalar]

    private static let shortLine = 25
    private static let longParagraphCJK = 150
    private static let longParagraphOther = 450
    private static let chunkCJK = 80
    private static let chunkOther = 200
    private static let maxWord = 40
    private static let maxPhonetic = 60
    private static let pendingLimit = 80

    // MARK: - 公开接口

    /// 输入清洗：合并句中硬换行（PDF/网页复制）、去行尾断词连字符、折叠多余空行。
    /// 空行（段落）、列表项、缩进代码行、以句末标点结尾的行保留换行；含 ``` 的文本只统一换行符。
    static func normalize(_ text: String) -> String {
        var s: S = []
        let input = Array(text.unicodeScalars)
        s.reserveCapacity(input.count)
        var i = 0
        while i < input.count {
            let c = input[i]
            if c == "\r" {
                s.append("\n")
                if i + 1 < input.count && input[i + 1] == "\n" { i += 1 }
            } else if c.value == 0x2028 || c.value == 0x2029 {
                s.append("\n")
            } else {
                s.append(c)
            }
            i += 1
        }
        if contains(s, Array("```".unicodeScalars)) { return string(trimAll(s)) }

        var out: S = []
        out.reserveCapacity(s.count)
        var pendingBlank = false
        var prev: S = []
        var started = false
        for raw in splitLines(s) {
            let line = rtrim(raw)
            if isBlank(line) {
                pendingBlank = started  // 连续空行折叠成一个段落分隔
                prev = []
                continue
            }
            if !started {
                out += line
                started = true
            } else if pendingBlank {
                out += ["\n", "\n"]
                out += line
            } else if shouldJoin(prev, line) {
                let next = ltrim(line)
                if out.count >= 2, out[out.count - 1] == "-", isLetter(out[out.count - 2]), isLower(next[0]) {
                    out.removeLast()  // experi-\nment → experiment
                } else if !isCJK(out[out.count - 1]) && !isCJK(next[0]) {
                    out.append(" ")
                }
                out += next
            } else {
                out.append("\n")
                out += line
            }
            pendingBlank = false
            prev = line
        }
        return string(out)
    }

    /// 分段兜底：无换行的超长段（CJK ≥ 150 字 / 其他 ≥ 450 字符）在句末标点处切成约 2–3 句一段。
    /// streaming = true 时末尾未完成的句子不参与切分、也不做结尾小段合并，已显示内容不跳动。
    static func paragraphize(_ text: String, streaming: Bool) -> String {
        let paragraphs = splitParagraphs(Array(text.unicodeScalars))
        var out: S = []
        for (i, paragraph) in paragraphs.enumerated() {
            let last = i + 1 == paragraphs.count
            let p = (last && streaming) ? paragraph : rtrim(paragraph)
            if i > 0 { out += ["\n", "\n"] }
            out += paragraphizeOne(p, streaming: streaming && last)
        }
        return string(out)
    }

    /// 是否单个单词：去空白后 1–40 字符，只含字母与词内 ' ’ -，不含 CJK/假名/韩文/泰文与数字。
    static func isSingleWord(_ text: String) -> Bool {
        let w = trimAll(Array(text.unicodeScalars))
        guard !w.isEmpty, w.count <= maxWord else { return false }
        var letter = false
        for (i, c) in w.enumerated() {
            if c.value > 0xFFFF { return false }  // 与 Windows 一致：BMP 外不当单词
            if c == "'" || c.value == 0x2019 || c == "-" {
                if i == 0 || i + 1 == w.count { return false }
                continue
            }
            if !isLetter(c) || isNoSpaceScript(c) { return false }
            letter = true
        }
        return letter
    }

    /// 模型按要求在首行输出 /IPA/（或 [IPA]）时拆出音标。
    static func splitPhoneticLine(_ rawText: String, finished: Bool) -> PhoneticSplit {
        let raw = Array(rawText.unicodeScalars)
        var r = PhoneticSplit()
        var start = 0
        while start < raw.count && (isSpace(raw[start]) || raw[start] == "\n" || raw[start] == "\r") { start += 1 }
        if start == raw.count {
            r.pending = !finished
            return r
        }
        let open = raw[start]
        guard open == "/" || open == "[" else {
            r.body = rawText
            return r
        }
        let close: Unicode.Scalar = open == "/" ? "/" : "]"
        var end = start + 1
        while end < raw.count && raw[end] != close && raw[end] != "\n" { end += 1 }
        if end < raw.count, raw[end] == close, end - start - 1 >= 1, end - start - 1 <= maxPhonetic {
            let lineEnd = raw[end...].firstIndex(of: "\n")
            if !finished && lineEnd == nil && raw.count - start <= pendingLimit {
                r.pending = true  // 首行还没写完（可能还有第二个读音）
                return r
            }
            // 读音可能有第二个：/rɛd/, /rid/ —— 同一行里的其余部分若仍是音标则一并收下
            var phonEnd = end + 1
            var k = end + 1
            let stop = lineEnd ?? raw.count
            while k < stop && isSpace(raw[k]) { k += 1 }
            if k < stop && (raw[k] == "," || raw[k] == ";") {
                var m = k + 1
                while m < stop && isSpace(raw[m]) { m += 1 }
                if m < stop && raw[m] == open {
                    var c2 = m + 1
                    while c2 < stop && raw[c2] != close { c2 += 1 }
                    if c2 < stop && c2 - m <= maxPhonetic { phonEnd = c2 + 1 }
                }
            }
            r.phonetic = string(Array(raw[start..<phonEnd]))
            r.body = string(trimAll(Array(raw[phonEnd...])))
            return r
        }
        if !finished && end == raw.count && end - start <= pendingLimit {
            r.pending = true  // 首个音标还没闭合
            return r
        }
        r.body = rawText
        return r
    }

    // MARK: - 字符分类

    private static func isCJK(_ c: Unicode.Scalar) -> Bool {
        let v = c.value
        return (0x2E80...0x9FFF).contains(v) || (0xAC00...0xD7AF).contains(v)
            || (0xF900...0xFAFF).contains(v) || (0xFF00...0xFFEF).contains(v)
    }

    private static func isNoSpaceScript(_ c: Unicode.Scalar) -> Bool {
        isCJK(c) || (0x0E00...0x0E7F).contains(c.value) || (0x1100...0x11FF).contains(c.value)
    }

    private static func isSpace(_ c: Unicode.Scalar) -> Bool {
        c == " " || c == "\t" || c.value == 0x00A0 || c.value == 0x3000
    }

    private static func isLetter(_ c: Unicode.Scalar) -> Bool { c.properties.isAlphabetic }
    private static func isLower(_ c: Unicode.Scalar) -> Bool { c.properties.isLowercase }

    private static func isClosing(_ c: Unicode.Scalar) -> Bool {
        [0x29, 0x5D, 0x22, 0x27, 0x201D, 0x2019, 0x300D, 0x300F, 0xFF09, 0x3011].contains(c.value)
    }

    private static func isLineTerminator(_ c: Unicode.Scalar) -> Bool {
        [0x2E, 0x21, 0x3F, 0x3A, 0x3B, 0x2026, 0x3002, 0xFF01, 0xFF1F, 0xFF1A, 0xFF1B].contains(c.value)
    }

    // MARK: - 辅助

    private static func string(_ s: S) -> String {
        var view = String.UnicodeScalarView()
        view.append(contentsOf: s)
        return String(view)
    }

    private static func contains(_ s: S, _ needle: S) -> Bool {
        guard needle.count <= s.count else { return false }
        for i in 0...(s.count - needle.count) where Array(s[i..<(i + needle.count)]) == needle { return true }
        return false
    }

    private static func rtrim(_ s: S) -> S {
        var e = s.count
        while e > 0 && (isSpace(s[e - 1]) || s[e - 1] == "\r") { e -= 1 }
        return Array(s[0..<e])
    }

    private static func ltrim(_ s: S) -> S {
        var b = 0
        while b < s.count && isSpace(s[b]) { b += 1 }
        return Array(s[b...])
    }

    private static func trimAll(_ s: S) -> S {
        func ws(_ c: Unicode.Scalar) -> Bool { isSpace(c) || c == "\n" || c == "\r" }
        var b = 0, e = s.count
        while b < e && ws(s[b]) { b += 1 }
        while e > b && ws(s[e - 1]) { e -= 1 }
        return Array(s[b..<e])
    }

    private static func isBlank(_ line: S) -> Bool { ltrim(line).isEmpty }

    private static func isCode(_ line: S) -> Bool {
        guard let first = line.first else { return false }
        return first == "\t" || (line.count >= 4 && line[0..<4].allSatisfy { $0 == " " })
    }

    private static func isListItem(_ raw: S) -> Bool {
        let line = ltrim(raw)
        guard let c = line.first else { return false }
        if c == "-" || c == "*" || c == "+" || [0x2022, 0x00B7, 0x25AA, 0x25E6].contains(c.value) {
            return line.count > 1 && isSpace(line[1])
        }
        var i = 0
        while i < line.count && i < 3 && ("0"..."9").contains(line[i]) { i += 1 }
        if i == 0 && line.count >= 2 && (("a"..."z").contains(c) || ("A"..."Z").contains(c)) { i = 1 }
        if i == 0 || i >= line.count { return false }
        let m = line[i]
        if m.value == 0x3001 { return true }  // 1、
        return (m == "." || m == ")") && i + 1 < line.count && isSpace(line[i + 1])
    }

    private static func endsSentence(_ raw: S) -> Bool {
        var line = raw
        while let last = line.last, isClosing(last) { line.removeLast() }
        guard let last = line.last else { return false }
        return isLineTerminator(last)
    }

    private static func shouldJoin(_ prev: S, _ next: S) -> Bool {
        if isBlank(prev) || isBlank(next) { return false }
        if isCode(prev) || isCode(next) || isListItem(next) { return false }
        if endsSentence(prev) { return false }
        let n = ltrim(next)
        if ltrim(prev).count < shortLine && !isLower(n[0]) { return false }
        return true
    }

    private static func splitLines(_ s: S) -> [S] {
        var lines: [S] = []
        var start = 0
        for i in 0...s.count where i == s.count || s[i] == "\n" {
            lines.append(Array(s[start..<i]))
            start = i + 1
        }
        return lines
    }

    private static func splitParagraphs(_ s: S) -> [S] {
        var paragraphs: [S] = []
        var start = 0, i = 0
        while i < s.count {
            if s[i] == "\n" {
                // 换行后只有空白再换行 = 段落分隔
                var j = i + 1
                while j < s.count && isSpace(s[j]) { j += 1 }
                if j < s.count && s[j] == "\n" {
                    paragraphs.append(Array(s[start..<i]))
                    while j < s.count && (s[j] == "\n" || isSpace(s[j])) { j += 1 }
                    start = j
                    i = j
                    continue
                }
            }
            i += 1
        }
        paragraphs.append(Array(s[start...]))
        return paragraphs
    }

    private static func isAbbreviation(_ before: S) -> Bool {
        var b = before.count
        while b > 0 && (isLetter(before[b - 1]) || before[b - 1] == ".") { b -= 1 }
        let word = string(Array(before[b...]))
        if word.unicodeScalars.count == 1 { return true }  // 单字母缩写 / 首字母
        return ["Mr", "Mrs", "Ms", "Dr", "Prof", "St", "vs", "etc", "e.g", "i.e", "Inc", "Ltd", "No", "Fig", "Jr", "Sr"]
            .contains(word)
    }

    private static func splitSentences(_ p: S, streaming: Bool) -> [(text: S, complete: Bool)] {
        var out: [(text: S, complete: Bool)] = []
        var start = 0
        var i = 0
        while i < p.count {
            let c = p[i]
            let cjkEnd = c.value == 0x3002 || c.value == 0xFF01 || c.value == 0xFF1F
            let latinEnd = c == "." || c == "!" || c == "?"
            if !cjkEnd && !latinEnd { i += 1; continue }
            var end = i + 1
            while end < p.count && (isClosing(p[end]) || p[end] == c) { end += 1 }
            if latinEnd {
                if end < p.count && !isSpace(p[end]) { i += 1; continue }  // 3.14、a.b
                if c == "." && isAbbreviation(Array(p[start..<i])) { i += 1; continue }
            }
            if end == p.count && streaming { break }  // 末尾的句号可能还没写完（如小数）
            let sentence = trimAll(Array(p[start..<end]))
            if !sentence.isEmpty { out.append((text: sentence, complete: true)) }
            start = end
            i = end
        }
        let tail = trimAll(Array(p[start...]))
        if !tail.isEmpty { out.append((text: tail, complete: false)) }
        return out
    }

    private static func paragraphizeOne(_ p: S, streaming: Bool) -> S {
        if p.contains("\n") { return p }  // 已有结构（列表等）
        let cjk = p.reduce(0) { $0 + (isCJK($1) ? 1 : 0) }
        let cjkText = cjk * 3 > p.count
        if p.count < (cjkText ? longParagraphCJK : longParagraphOther) { return p }
        let target = cjkText ? chunkCJK : chunkOther

        var chunks: [S] = []
        var cur: S = []
        for s in splitSentences(p, streaming: streaming) {
            if let last = cur.last, !isCJK(last), !isCJK(s.text[0]) { cur.append(" ") }
            cur += s.text
            if s.complete && cur.count >= target {
                chunks.append(cur)
                cur = []
            }
        }
        if !cur.isEmpty {
            if !streaming, !chunks.isEmpty, cur.count < target / 3 {
                if let last = chunks[chunks.count - 1].last, !isCJK(last), !isCJK(cur[0]) {
                    chunks[chunks.count - 1].append(" ")
                }
                chunks[chunks.count - 1] += cur
            } else {
                chunks.append(cur)
            }
        }
        var out: S = []
        for (i, chunk) in chunks.enumerated() {
            if i > 0 { out += ["\n", "\n"] }
            out += chunk
        }
        return out
    }
}
