import Foundation
import XCTest
@testable import TypeTide

/// 联网搜索纯函数：共享 contracts（与 Windows WebSearchSelfTests 同一份数据）。
/// parseCases 的 response 是任意 JSON，所以整体用 JSONSerialization 读取。
final class WebSearchTests: XCTestCase {
    private func cases() throws -> [String: Any] {
        let root = URL(fileURLWithPath: #filePath)
            .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        let data = try Data(contentsOf: root.appendingPathComponent("contracts/translation-contracts.json"))
        let json = try XCTUnwrap(JSONSerialization.jsonObject(with: data) as? [String: Any])
        return try XCTUnwrap(json["webSearchCases"] as? [String: Any])
    }

    private func items(_ key: String, in cases: [String: Any]) throws -> [[String: Any]] {
        try XCTUnwrap(cases[key] as? [[String: Any]], key)
    }

    private func results(_ value: Any?) -> [WebSearchResult] {
        (value as? [[String: Any]] ?? []).map {
            WebSearchResult(title: $0["title"] as? String ?? "", url: $0["url"] as? String ?? "",
                            snippet: $0["snippet"] as? String ?? "", date: $0["date"] as? String ?? "")
        }
    }

    func testQueryFormatFooterAndHostMatchContracts() throws {
        let c = try cases()
        for item in try items("queryCases", in: c) {
            XCTAssertEqual(WebSearch.buildQuery(item["text"] as? String ?? ""), item["expected"] as? String)
        }
        for item in try items("formatCases", in: c) {
            XCTAssertEqual(WebSearch.formatResults(results(item["results"])), item["expected"] as? String)
        }
        for item in try items("footerCases", in: c) {
            XCTAssertEqual(WebSearch.sourcesFooter(results(item["results"]), label: item["label"] as? String ?? ""),
                           item["expected"] as? String)
        }
        for item in try items("hostCases", in: c) {
            XCTAssertEqual(WebSearch.host(of: item["url"] as? String ?? ""), item["expected"] as? String)
        }
        for item in try items("userContentCases", in: c) {
            XCTAssertEqual(ExplainPrompt.userContent(item["text"] as? String ?? "",
                                                     webContext: item["webContext"] as? String ?? ""),
                           item["expected"] as? String)
        }
    }

    func testParsersMatchContracts() throws {
        for item in try items("parseCases", in: try cases()) {
            let name = item["name"] as? String ?? "?"
            let body = try JSONSerialization.data(withJSONObject: try XCTUnwrap(item["response"]))
            let parsed = item["provider"] as? String == "tavily" ? WebSearch.parseTavily(body) : WebSearch.parseBocha(body)
            XCTAssertEqual(parsed != nil, item["ok"] as? Bool, "\(name) ok flag")
            XCTAssertEqual(parsed ?? [], results(item["expected"]), "\(name) results")
        }
    }

    func testSearchWithoutKeyFailsBeforeAnyRequest() async {
        do {
            _ = try await WebSearch.search(provider: .tavily, apiKey: "", query: "q")
            XCTFail("expected missingKey")
        } catch WebSearchError.missingKey {
        } catch {
            XCTFail("unexpected \(error)")
        }
    }
}
