import XCTest
@testable import TypeTide

final class OptionalShortcutTests: XCTestCase {
    private let read = KeyboardShortcutPreference(keyCode: 2, modifiers: [.option])
    private let rewrite = KeyboardShortcutPreference(keyCode: 15, modifiers: [.option])

    func testNullableStorageRoundTripsClearedShortcut() throws {
        let data = try JSONEncoder().encode(StoredShortcutPreference(shortcut: nil))
        XCTAssertNil(StoredShortcutPreference.decode(data, defaultValue: read))
    }

    func testStorageMigratesLegacyDirectEncoding() throws {
        let legacy = try JSONEncoder().encode(read)
        XCTAssertEqual(StoredShortcutPreference.decode(legacy, defaultValue: rewrite), read)
    }

    func testOneRegisteredShortcutIsReady() {
        XCTAssertTrue(ShortcutConfiguration.isReady(
            read: read, readStatus: .registered,
            rewrite: nil, rewriteStatus: .notConfigured
        ))
        XCTAssertFalse(ShortcutConfiguration.isReady(
            read: nil, readStatus: .notConfigured,
            rewrite: nil, rewriteStatus: .notConfigured
        ))
    }

    func testOnlyTwoConfiguredEqualShortcutsAreDuplicates() {
        XCTAssertTrue(ShortcutConfiguration.isDuplicate(read, read))
        XCTAssertFalse(ShortcutConfiguration.isDuplicate(read, nil))
        XCTAssertFalse(ShortcutConfiguration.isDuplicate(nil, nil))
    }

    func testDuplicatesAcrossAllThreeShortcuts() {
        let speak = KeyboardShortcutPreference(keyCode: 1, modifiers: [.option])
        XCTAssertFalse(ShortcutConfiguration.hasDuplicates([read, rewrite, speak]))
        XCTAssertTrue(ShortcutConfiguration.hasDuplicates([read, rewrite, read]))
        XCTAssertFalse(ShortcutConfiguration.hasDuplicates([nil, rewrite, nil]))
    }

    func testReadinessRequiresEveryConfiguredShortcutRegistered() {
        let speak = KeyboardShortcutPreference(keyCode: 1, modifiers: [.option])
        XCTAssertTrue(ShortcutConfiguration.isReady([(read, .registered), (nil, .notConfigured), (speak, .registered)]))
        XCTAssertFalse(ShortcutConfiguration.isReady([(read, .registered), (speak, .unavailable(-9878))]))
        XCTAssertFalse(ShortcutConfiguration.isReady([(nil, .notConfigured), (nil, .notConfigured)]))
    }

    func testShortcutEventDebouncerCoalescesOnlyRapidRepeatsOfSameShortcut() {
        var debouncer = ShortcutEventDebouncer(minimumIntervalNanoseconds: 300)

        XCTAssertTrue(debouncer.shouldHandle(id: 2, nowNanoseconds: 1_000))
        XCTAssertFalse(debouncer.shouldHandle(id: 2, nowNanoseconds: 1_200))
        XCTAssertTrue(debouncer.shouldHandle(id: 1, nowNanoseconds: 1_200))
        XCTAssertTrue(debouncer.shouldHandle(id: 2, nowNanoseconds: 1_500))
    }
}
