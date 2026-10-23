import XCTest
@testable import TypeTide

private struct RecordingProvider: TranslationProvider {
    let id = "recording-test-provider"
    let onRequest: (TranslationRequest) -> Void

    func stream(_ request: TranslationRequest) -> AsyncThrowingStream<String, Error> {
        onRequest(request)
        return AsyncThrowingStream { continuation in
            continuation.yield("definition")
            continuation.finish()
        }
    }
}

@MainActor
final class ExplainTests: XCTestCase {
    override func tearDown() {
        TranslationService.shared.providerOverride = nil
        super.tearDown()
    }

    func testExplainSendsExplainTaskInRequestedLanguage() async throws {
        var captured: TranslationRequest?
        TranslationService.shared.providerOverride = RecordingProvider { captured = $0 }

        var output = ""
        // 唯一文本，避免命中缓存而不调用 provider
        for try await delta in TranslationService.shared.explain(text: "idempotent-\(UUID())", in: .chinese, detail: .detailed) {
            output += delta
        }

        XCTAssertEqual(output, "definition")
        XCTAssertEqual(captured?.task, .explain(.detailed))
        XCTAssertEqual(captured?.target, .chinese)
        XCTAssertNil(captured?.source)
    }

    func testExplainAndTranslationDoNotShareCacheEntries() async throws {
        var requests: [TranslationRequest] = []
        TranslationService.shared.providerOverride = RecordingProvider { requests.append($0) }
        let text = "cache-\(UUID())"

        for try await _ in TranslationService.shared.stream(text: text, from: nil, to: .chinese) {}
        for try await _ in TranslationService.shared.explain(text: text, in: .chinese, detail: .concise) {}
        for try await _ in TranslationService.shared.explain(text: text, in: .chinese, detail: .detailed) {}

        XCTAssertEqual(requests.map { $0.task }, [.translate, .explain(.concise), .explain(.detailed)])
    }

    func testPromptForRequestSwitchesOnTask() {
        let translate = TranslationRequest(text: "hi", source: .english, target: .chinese)
        let explain = TranslationRequest(text: "hi", source: nil, target: .chinese, task: .explain(.concise))

        XCTAssertTrue(TranslationPrompt.system(for: translate).contains("Output ONLY the translation"))
        XCTAssertTrue(TranslationPrompt.system(for: explain).contains("Explain the user's text in Chinese."))
        XCTAssertTrue(TranslationPrompt.plain(for: explain).hasSuffix("Text:\nhi"))
    }

    func testBuiltInPromptRejectsExplainTask() {
        let request = TranslationRequest(text: "idempotent", source: .english, target: .chinese, task: .explain(.concise))
        XCTAssertThrowsError(try LocalTranslationPrompt.make(request))
    }
}
