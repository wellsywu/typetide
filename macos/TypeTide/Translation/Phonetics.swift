//
//  Phonetics.swift
//  TypeTide
//
//  离线英语音标（CMUdict → 美式 IPA）。数据为仓库根目录 data/phonetics/en-us-ipa.tsv，
//  以 Resources 引用打进 app（与 Windows RCDATA 同一份）：按单词排序的 "word\tipa[\tipa2]" 行，
//  内存映射后直接二分查找，零解析。
//

import Foundation

enum Phonetics {
    private static let data: Data = {
        guard let url = Bundle.main.url(forResource: "en-us-ipa", withExtension: "tsv"),
              let data = try? Data(contentsOf: url, options: .alwaysMapped) else { return Data() }
        return data
    }()

    /// 查英语单词音标，返回 "/ˈæpəl/" 或 "/rɛd/, /rid/"；查不到返回 nil。
    static func lookup(_ word: String) -> String? {
        guard let key = key(for: word), let raw = lookup(in: data, key: key), !raw.isEmpty else { return nil }
        let variants = raw.split(separator: "\t").filter { !$0.isEmpty }
        return variants.isEmpty ? nil : variants.map { "/\($0)/" }.joined(separator: ", ")
    }

    /// 纯函数版本（测试用）：在有序数据上二分查找，返回原始 IPA 字段（Tab 分隔）。
    static func lookup(in data: Data, key: String) -> String? {
        let keyBytes = Array(key.utf8)
        return data.withUnsafeBytes { (buffer: UnsafeRawBufferPointer) -> String? in
            let bytes = buffer.bindMemory(to: UInt8.self)
            var lo = 0, hi = bytes.count
            while lo < hi {
                let mid = lo + (hi - lo) / 2
                var lineStart = mid
                while lineStart > lo && bytes[lineStart - 1] != 0x0A { lineStart -= 1 }
                var lineEnd = lineStart
                while lineEnd < bytes.count && bytes[lineEnd] != 0x0A { lineEnd += 1 }
                let next = lineEnd + 1
                if lineEnd > lineStart && bytes[lineEnd - 1] == 0x0D { lineEnd -= 1 }  // 容忍 CRLF 检出
                var tab = lineStart
                while tab < lineEnd && bytes[tab] != 0x09 { tab += 1 }
                let cmp = compare(keyBytes, bytes, from: lineStart, to: tab)
                if cmp == 0 {
                    guard tab < lineEnd else { return nil }
                    return String(decoding: UnsafeBufferPointer(rebasing: bytes[(tab + 1)..<lineEnd]), as: UTF8.self)
                }
                if cmp < 0 { hi = lineStart } else { lo = next }
            }
            return nil
        }
    }

    /// 词典只收 ASCII 小写字母、' 和 -：其他字符直接判定查不到
    private static func key(for word: String) -> String? {
        var key = ""
        for scalar in word.trimmingCharacters(in: .whitespacesAndNewlines).unicodeScalars {
            var c = scalar
            if ("A"..."Z").contains(c) { c = Unicode.Scalar(c.value + 32)! }
            if c.value == 0x2019 { c = "'" }
            guard ("a"..."z").contains(c) || c == "'" || c == "-" else { return nil }
            key.unicodeScalars.append(c)
        }
        return key.isEmpty ? nil : key
    }

    private static func compare(_ key: [UInt8], _ bytes: UnsafeBufferPointer<UInt8>, from: Int, to: Int) -> Int {
        let n = min(key.count, to - from)
        for i in 0..<n where key[i] != bytes[from + i] {
            return key[i] < bytes[from + i] ? -1 : 1
        }
        return key.count == to - from ? 0 : (key.count < to - from ? -1 : 1)
    }
}
