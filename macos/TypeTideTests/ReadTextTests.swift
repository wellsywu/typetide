import Foundation
import XCTest
@testable import TypeTide

/// 阅读文本处理与音标：共享 contracts（与 Windows ReadTextSelfTests 同一份数据）。
final class ReadTextTests: XCTestCase {
    private struct Contracts: Decodable {
        struct Normalize: Decodable { let name: String; let input: String; let expected: String }
        struct Paragraph: Decodable { let name: String; let input: String; let streaming: Bool; let expected: String }
        struct SingleWord: Decodable { let text: String; let expected: Bool }
        struct PhoneticLine: Decodable {
            let raw: String
            let finished: Bool
            let phonetic: String
            let body: String
            let pending: Bool
        }
        struct Lookup: Decodable { let word: String; let expected: String? }
        let normalizeCases: [Normalize]
        let paragraphCases: [Paragraph]
        let singleWordCases: [SingleWord]
        let phoneticLineCases: [PhoneticLine]
        let phoneticLookupCases: [Lookup]
    }

    private func contracts() throws -> Contracts {
        let root = URL(fileURLWithPath: #filePath)
            .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        let data = try Data(contentsOf: root.appendingPathComponent("contracts/translation-contracts.json"))
        return try JSONDecoder().decode(Contracts.self, from: data)
    }

    func testNormalizeContracts() throws {
        for item in try contracts().normalizeCases {
            XCTAssertEqual(ReadText.normalize(item.input), item.expected, item.name)
        }
    }

    func testParagraphizeContracts() throws {
        for item in try contracts().paragraphCases {
            XCTAssertEqual(ReadText.paragraphize(item.input, streaming: item.streaming), item.expected, item.name)
        }
    }

    func testSingleWordContracts() throws {
        for item in try contracts().singleWordCases {
            XCTAssertEqual(ReadText.isSingleWord(item.text), item.expected, item.text)
        }
    }

    func testPhoneticLineContracts() throws {
        for item in try contracts().phoneticLineCases {
            let split = ReadText.splitPhoneticLine(item.raw, finished: item.finished)
            XCTAssertEqual(split, ReadText.PhoneticSplit(phonetic: item.phonetic, body: item.body, pending: item.pending),
                           "\(item.raw) finished=\(item.finished)")
        }
    }

    func testPhoneticLookupContracts() throws {
        for item in try contracts().phoneticLookupCases {
            XCTAssertEqual(Phonetics.lookup(item.word), item.expected, item.word)
        }
    }

    func testLookupBinarySearchEdges() {
        let data = Data("able\teɪbəl\nbook\tbʊk\nzoo\tzu\n".utf8)
        XCTAssertEqual(Phonetics.lookup(in: data, key: "able"), "eɪbəl")
        XCTAssertEqual(Phonetics.lookup(in: data, key: "book"), "bʊk")
        XCTAssertEqual(Phonetics.lookup(in: data, key: "zoo"), "zu")
        XCTAssertNil(Phonetics.lookup(in: data, key: "aaa"))
        XCTAssertNil(Phonetics.lookup(in: data, key: "zzz"))
        XCTAssertNil(Phonetics.lookup(in: data, key: "boo"))
        XCTAssertNil(Phonetics.lookup(in: Data(), key: "able"))
        let crlf = Data("able\teɪbəl\r\nbook\tbʊk\r\nzoo\tzu\r\n".utf8)
        XCTAssertEqual(Phonetics.lookup(in: crlf, key: "book"), "bʊk")
        XCTAssertEqual(Phonetics.lookup(in: crlf, key: "zoo"), "zu")
    }

    func testPopupModelStripsModelPhoneticAndParagraphizes() {
        let model = TranslationPopupModel(original: "serendipity", target: .chinese)
        model.setReadingOptions(phonetic: nil, parsePhoneticLine: true, paragraphize: true)
        model.resetTranslation()
        model.appendTranslation("/ˌsɛrənˈdɪp")
        XCTAssertTrue(model.translation.isEmpty, "unfinished phonetic line is held back")
        XCTAssertNil(model.phonetic)
        model.appendTranslation("ɪti/\n意外发现")
        XCTAssertEqual(model.phonetic, "/ˌsɛrənˈdɪpɪti/")
        XCTAssertEqual(model.translation, "意外发现")
        model.finishTranslation()
        XCTAssertEqual(model.replaceText, "意外发现")
    }

    func testDictionaryPhoneticWinsAndReadableStyleIsBuiltInSafe() throws {
        let model = TranslationPopupModel(original: "apple", target: .chinese)
        model.setReadingOptions(phonetic: "/ˈæpəl/", parsePhoneticLine: false, paragraphize: true)
        model.appendTranslation("苹果")
        XCTAssertEqual(model.phonetic, "/ˈæpəl/")
        XCTAssertEqual(model.translation, "苹果")
        XCTAssertNoThrow(try LocalTranslationPrompt.make(
            .init(text: "Hello", source: .english, target: .chinese, style: .readable)))
    }
}
