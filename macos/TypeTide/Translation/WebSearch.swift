//
//  WebSearch.swift
//  TypeTide
//
//  解释前的联网搜索（Tavily / 博查）。纯函数（搜索词、结果格式化、来源、解析）与 Windows
//  websearch:: 逐字一致，contracts 守护。字符按 Character 计（Windows 按 UTF-16 单元，BMP 内一致）。
//

import Foundation

enum WebSearchProvider: String, CaseIterable, Identifiable {
    case off, tavily, bocha
    var id: String { rawValue }

    /// 当前服务的 Key（钥匙串）；.off 为空
    var apiKey: String {
        switch self {
        case .off: return ""
        case .tavily: return AppSettings.tavilyAPIKey
        case .bocha: return AppSettings.bochaAPIKey
        }
    }

    /// 解释弹窗标题里的联网状态
    static var currentStatusLabel: String {
        let provider = AppSettings.explainWebSearch
        if provider == .off { return L10n.text("No web search", "未联网") }
        return provider.apiKey.isEmpty ? L10n.text("Web search not set up", "联网未配置")
                                       : L10n.text("Web search on", "已联网")
    }

    /// 获取 API Key 的官网页面（设置页链接）
    var apiKeyPage: URL? {
        switch self {
        case .off: return nil
        case .tavily: return URL(string: "https://app.tavily.com/home")
        case .bocha: return URL(string: "https://open.bochaai.com/")
        }
    }

    var displayName: String {
        switch self {
        case .off: return L10n.text("Off", "关闭")
        case .tavily: return "Tavily"
        case .bocha: return L10n.text("Bocha", "博查")
        }
    }
}

struct WebSearchResult: Equatable {
    var title: String
    var url: String
    var snippet: String
    var date: String
}

enum WebSearchError: LocalizedError {
    case missingKey
    case http(Int)
    case unexpectedResponse

    var errorDescription: String? {
        switch self {
        case .missingKey: return "missing API key"
        case .http(let status): return "HTTP \(status)"
        case .unexpectedResponse: return "unexpected response"
        }
    }
}

enum WebSearch {
    static let maxResults = 5
    static let maxQueryChars = 200
    static let maxSnippetChars = 500
    static let maxContextChars = 4000
    static let timeout: TimeInterval = 8

    private static let spaces: Set<Character> = [" ", "\t", "\r", "\n", "\r\n", "\u{3000}", "\u{00A0}"]
    private static let sentenceEnders: Set<Character> = ["。", "！", "？", ".", "!", "?"]

    /// 连续空白折叠为一个空格并去首尾
    static func collapse(_ s: String) -> String {
        var out = ""
        var pendingSpace = false
        for c in s {
            if spaces.contains(c) {
                pendingSpace = !out.isEmpty
                continue
            }
            if pendingSpace { out.append(" ") }
            pendingSpace = false
            out.append(c)
        }
        return out
    }

    private static func cut(_ s: String, _ max: Int) -> String {
        s.count <= max ? s : String(s.prefix(max))
    }

    private static func trimmed(_ s: String) -> String {
        s.trimmingCharacters(in: .whitespacesAndNewlines)
    }

    /// 选中文本 → 搜索词：折叠空白；超长时在句末截断（≥ 40 字符处），否则硬截
    static func buildQuery(_ text: String) -> String {
        let s = collapse(text)
        let chars = Array(s)
        guard chars.count > maxQueryChars else { return s }
        for i in stride(from: maxQueryChars - 1, through: 0, by: -1) where sentenceEnders.contains(chars[i]) {
            if i + 1 >= 40 { return trimmed(String(chars[0...i])) }
            break
        }
        return trimmed(String(chars.prefix(maxQueryChars)))
    }

    /// 搜索结果 → 交给模型的参考资料块
    static func formatResults(_ results: [WebSearchResult]) -> String {
        var out = ""
        var total = 0  // 与 Windows 一致按 UTF-16 单元计
        for (n, r) in results.prefix(maxResults).enumerated() {
            var entry = "[\(n + 1)] \(r.title)\n\(r.url)\n"
            if !r.date.isEmpty { entry += "Published: \(r.date)\n" }
            entry += r.snippet
            let length = entry.utf16.count + (n > 0 ? 2 : 0)
            if n > 0 && total + length > maxContextChars { break }
            if n > 0 { out += "\n\n" }
            out += entry
            total += length
        }
        return out
    }

    /// URL → 域名（去协议、端口、路径与 www.）
    static func host(of url: String) -> String {
        var s = Substring(url)
        if let scheme = s.range(of: "://") { s = s[scheme.upperBound...] }
        if let end = s.firstIndex(where: { "/:?#".contains($0) }) { s = s[..<end] }
        var host = s.lowercased()
        if host.hasPrefix("www.") { host.removeFirst(4) }
        return host
    }

    /// 弹窗末尾的来源列表：\n\n<label>\n[1] 域名 · 标题
    static func sourcesFooter(_ results: [WebSearchResult], label: String) -> String {
        guard !results.isEmpty else { return "" }
        var out = "\n\n" + label
        for (n, r) in results.prefix(maxResults).enumerated() {
            out += "\n[\(n + 1)] " + host(of: r.url)
            if !r.title.isEmpty { out += " · " + cut(r.title, 80) }
        }
        return out
    }

    static func requestBody(_ provider: WebSearchProvider, query: String) -> [String: Any] {
        switch provider {
        case .tavily:
            return ["query": query, "max_results": maxResults, "search_depth": "basic", "include_published_date": true]
        case .bocha, .off:
            return ["query": query, "count": maxResults, "summary": true]
        }
    }

    private static func makeResult(title: Any?, url: Any?, snippet: Any?, date: Any?) -> WebSearchResult {
        WebSearchResult(title: cut(collapse(title as? String ?? ""), 200),
                        url: trimmed(url as? String ?? ""),
                        snippet: cut(collapse(snippet as? String ?? ""), maxSnippetChars),
                        date: trimmed(date as? String ?? ""))
    }

    /// nil = 无法识别的响应
    static func parseTavily(_ data: Data) -> [WebSearchResult]? {
        guard let root = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
              let items = root["results"] as? [[String: Any]] else { return nil }
        return items.map { makeResult(title: $0["title"], url: $0["url"], snippet: $0["content"], date: $0["published_date"]) }
            .filter { !$0.url.isEmpty }
    }

    /// 官方示例无外层；实际响应常包一层 {"code":200,"data":{...}}，两种都认；外层 code 非 200 为业务错误
    static func parseBocha(_ data: Data) -> [WebSearchResult]? {
        guard let root = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else { return nil }
        if let code = root["code"] as? Int, code != 200 { return nil }
        let payload = root["data"] as? [String: Any] ?? root
        guard let items = (payload["webPages"] as? [String: Any])?["value"] as? [[String: Any]] else {
            return payload["_type"] is String ? [] : nil  // 合法响应但无结果
        }
        return items.map { item -> WebSearchResult in
            let summary = item["summary"] as? String ?? ""
            let snippet: Any? = trimmed(summary).isEmpty ? item["snippet"] : summary
            return makeResult(title: item["name"], url: item["url"], snippet: snippet, date: item["datePublished"])
        }
        .filter { !$0.url.isEmpty }
    }

    /// 发起搜索（取消时抛 CancellationError）
    static func search(provider: WebSearchProvider, apiKey: String, query: String) async throws -> [WebSearchResult] {
        guard !apiKey.isEmpty else { throw WebSearchError.missingKey }
        let endpoint = provider == .tavily ? "https://api.tavily.com/search" : "https://api.bochaai.com/v1/web-search"
        var request = URLRequest(url: URL(string: endpoint)!, timeoutInterval: timeout)
        request.httpMethod = "POST"
        request.setValue("application/json", forHTTPHeaderField: "Content-Type")
        request.setValue("Bearer \(apiKey)", forHTTPHeaderField: "Authorization")
        request.httpBody = try JSONSerialization.data(withJSONObject: requestBody(provider, query: query))
        let (data, response) = try await URLSession.shared.data(for: request)
        let status = (response as? HTTPURLResponse)?.statusCode ?? 0
        guard (200..<300).contains(status) else { throw WebSearchError.http(status) }
        let parsed = provider == .tavily ? parseTavily(data) : parseBocha(data)
        guard let results = parsed else { throw WebSearchError.unexpectedResponse }
        return results
    }
}
